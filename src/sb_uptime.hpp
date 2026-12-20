#pragma once

/**
 * @brief Start a background task that pushes heartbeats to Uptime Kuma.
 *
 * Runs independently from the Svitlobot pings: if Uptime Kuma is slow or
 * unreachable, Svitlobot pings are neither delayed nor skipped.
 *
 * Does nothing if the push key is not configured.
 */
void sb_uptime_start(void);
