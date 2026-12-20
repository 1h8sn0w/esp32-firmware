#include <string.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_log.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <nvs.h>

#include "defconfig.hpp"
#include "sb_config.hpp"
#include "sb_pinger.hpp"
#include "sb_uptime.hpp"
#include "sb_wireless.hpp"

static const char *TAG = "sb_uptime";

static const uint32_t PUSH_INTERVAL_MS = 50 * 1000; // Uptime Kuma expects a heartbeat every 60 seconds by default
static const uint32_t START_DELAY_MS = 10 * 1000;   // keeps TLS handshakes apart from the Svitlobot ones

static char push_key[65]; // Uptime Kuma tokens are up to 32 characters long
static char url[256];

static bool load_push_key(void)
{
#ifdef SB_UPTIME_KEY
    strlcpy(push_key, SB_UPTIME_KEY, sizeof(push_key));
#else
    size_t size = sizeof(push_key);
    esp_err_t err = sb_config_get(sb_config::UPTIME_KEY, push_key, &size);
    if (err != ESP_OK)
    {
        push_key[0] = 0;
        if (err != ESP_ERR_NVS_NOT_FOUND)
        {
            ESP_LOGE(TAG, "Unable to read the push key: %s", esp_err_to_name(err));
        }
    }
#endif
    return push_key[0] != 0;
}

static esp_err_t send_push(void)
{
    esp_http_client_config_t config = {
        .url = url,
        .user_agent = PROJECT_NAME "/" PROJECT_VER,
        .method = HTTP_METHOD_GET,
        .timeout_ms = 10000,
        // A redirect (e.g. to a login page) must not be treated as a delivered push
        .disable_auto_redirect = true,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL)
    {
        return ESP_FAIL;
    }

    esp_err_t err = esp_http_client_perform(client);
    if (err == ESP_OK)
    {
        int status_code = esp_http_client_get_status_code(client);
        if (status_code != 200)
        {
            // 404 means that the key is wrong or the monitor is paused
            ESP_LOGE(TAG, "Unexpected HTTP status: %d", status_code);
            err = ESP_ERR_INVALID_RESPONSE;
        }
    }
    esp_http_client_cleanup(client);
    return err;
}

static void uptime_task(void *param)
{
    vTaskDelay(pdMS_TO_TICKS(START_DELAY_MS));
    TickType_t last_wake = xTaskGetTickCount();
    while (1)
    {
        sb_wireless_ensure_connected();
        bool should_push = true;
#ifdef SB_PING_TARGET
        // Same rule as for Svitlobot: no local target means no power
        should_push = sb_pinger_check(SB_PING_TARGET);
#endif
        if (should_push)
        {
            esp_err_t err = send_push();
            if (err == ESP_OK)
            {
                ESP_LOGI(TAG, "Push sent successfully.");
            }
            else
            {
                ESP_LOGE(TAG, "Error sending push: %s", esp_err_to_name(err));
            }
        }
        if (xTaskDelayUntil(&last_wake, pdMS_TO_TICKS(PUSH_INTERVAL_MS)) == pdFALSE)
        {
            // We are late (e.g. WiFi was down). Don't try to catch up with a burst of pushes.
            last_wake = xTaskGetTickCount();
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
}

void sb_uptime_start(void)
{
    if (!load_push_key())
    {
        ESP_LOGI(TAG, "Push key is not set. Uptime Kuma pushes are disabled.");
        return;
    }
    snprintf(url, sizeof(url), SB_UPTIME_API "%s?status=up&msg=OK&ping=", push_key);
    if (xTaskCreate(uptime_task, "uptime_task", 8192, NULL, 3, NULL) != pdPASS)
    {
        ESP_LOGE(TAG, "Unable to start the task.");
        return;
    }
    ESP_LOGI(TAG, "Uptime Kuma pushes are enabled.");
}
