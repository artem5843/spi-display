/**
 * @file app.h
 * @brief Native application module interface for the display server.
 *
 * An app owns a screen's LVGL layout and its timers/callbacks. The app
 * manager creates an app's UI when it becomes active and destroys it when
 * the app is switched away (create-on-switch, the low-memory default).
 */

#ifndef SYSDISP_APP_APP_H
#define SYSDISP_APP_APP_H

#include <lvgl.h>

#include <stddef.h>
#include <stdint.h>

/**
 * @brief Application module interface.
 *
 * Each native screen is a small module implementing this interface and
 * registered in a static table in the app manager.
 */
typedef struct sd_app {
    /** @brief Stable app id, e.g. "sysmon". Used for SHOW/DATA addressing. */
    const char *id;
    /** @brief Human-readable name shown in app lists. */
    const char *name;
    /**
     * @brief Build the app's UI under `parent` (the active LVGL screen).
     *
     * Called when the app becomes active. Must not touch global screen state
     * outside `parent`. Any timers created here must be deleted in destroy().
     *
     * @param parent Active screen to add objects to.
     */
    void (*create)(lv_obj_t *parent);
    /** @brief Release app-owned resources (timers, LVGL objects). */
    void (*destroy)(void);
    /**
     * @brief Handle a DATA payload routed to this app.
     *
     * Invoked on the LVGL thread, never from the network thread. Not used in
     * Phase 1; reserved for Phase 3 (data channel).
     *
     * @param payload Payload bytes (may be NULL when len is 0).
     * @param len Payload length in bytes.
     */
    void (*on_data)(const uint8_t *payload, size_t len);
} sd_app_t;

#endif /* SYSDISP_APP_APP_H */
