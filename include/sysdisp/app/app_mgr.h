/**
 * @file app_mgr.h
 * @brief Application manager: screen lifecycle and switching.
 *
 * Owns the static registry of native apps and the active-screen lifecycle.
 * Switching destroys the active app's UI and creates the new app's UI
 * (create-on-switch), keeping RAM usage low on the Pi B+.
 */

#ifndef SYSDISP_APP_APP_MGR_H
#define SYSDISP_APP_APP_MGR_H

#include "sysdisp/app/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * @brief Register the built-in apps and prepare the app manager.
 *
 * No screen is created here; call app_mgr_show() to show the default app.
 *
 * @return 0 on success, -1 on failure.
 */
int app_mgr_init(void);

/**
 * @brief Switch to the app with the given id.
 *
 * Destroys the active app (if any) and creates the target app's UI on the
 * active LVGL screen.
 *
 * @param app_id Stable id of the app to show.
 * @return 0 on success, -1 if the app id is unknown.
 */
int app_mgr_show(const char *app_id);

/**
 * @brief Get the currently active app, or NULL if none is active.
 */
const sd_app_t *app_mgr_get_active(void);

/**
 * @brief Route a DATA payload to the active app's on_data handler.
 *
 * The target app id must match the active app; otherwise the payload is
 * rejected. Not used in Phase 1; reserved for Phase 3 (data channel).
 *
 * @param app_id Target app id (must match the active app).
 * @param payload Payload bytes.
 * @param len Payload length in bytes.
 * @return 0 on success, -1 if no active app or ids don't match.
 */
int app_mgr_dispatch_data(const char *app_id, const uint8_t *payload, size_t len);

/**
 * @brief Destroy the active app and release app manager resources.
 *
 * Safe to call when no app is active.
 */
void app_mgr_shutdown(void);

/**
 * @brief Enable or disable automatic cycling through registered apps.
 *
 * When enabled, the app manager switches to the next registered app every
 * `interval_ms` milliseconds, wrapping around to the first app after the
 * last. The timer runs on the LVGL thread, so all LVGL calls happen there.
 *
 * Switching to an app manually (via app_mgr_show) does not disable
 * auto-switching; the timer continues from whatever app is active when it
 * next fires.
 *
 * @param enable true to start automatic switching, false to stop.
 * @param interval_ms Interval between switches in milliseconds.
 * @return 0 on success, -1 on failure (e.g. interval is 0 while enabling).
 */
int app_mgr_autoswitch_set(bool enable, uint32_t interval_ms);

/**
 * @brief Get whether automatic app switching is currently enabled.
 */
bool app_mgr_autoswitch_enabled(void);

#endif /* SYSDISP_APP_APP_MGR_H */
