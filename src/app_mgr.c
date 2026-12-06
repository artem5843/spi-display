/**
 * @file app_mgr.c
 * @brief Application manager: registry, screen lifecycle, switching.
 */

#include "sysdisp/app/app_mgr.h"
#include "sysdisp/log.h"

#include <string.h>

/*----------------------------------------------------------------------------
 * Built-in app modules (declared extern, defined in src/apps/).
 *--------------------------------------------------------------------------*/

extern const sd_app_t app_sysmon;
extern const sd_app_t app_calendar;

/** @brief Maximum number of registered apps. */
#define APP_MGR_MAX_APPS 8u

/** @brief Registered app table. */
static const sd_app_t *g_apps[APP_MGR_MAX_APPS];
/** @brief Number of registered apps. */
static size_t g_app_count = 0u;
/** @brief Currently active app, or NULL if none. */
static const sd_app_t *g_active = NULL;

/** @brief Automatic app switching timer. */
static lv_timer_t *g_autoswitch_timer = NULL;
/** @brief Whether automatic switching is enabled. */
static bool g_autoswitch_enabled = false;
/** @brief Interval between automatic switches in milliseconds. */
static uint32_t g_autoswitch_interval_ms = 0u;

/**
 * @brief Look up a registered app by id.
 *
 * @param app_id Stable app id to find.
 * @return Matching app descriptor, or NULL if not found.
 */
static const sd_app_t *find_app(const char *app_id)
{
  for (size_t i = 0u; i < g_app_count; i++) {
    if (strcmp(g_apps[i]->id, app_id) == 0) {
      return g_apps[i];
    }
  }
  return NULL;
}

int app_mgr_init(void)
{
  g_app_count = 0u;
  g_active = NULL;

  /* Register built-in apps. Order defines the default/fallback preference. */
  if (g_app_count < APP_MGR_MAX_APPS) {
    g_apps[g_app_count++] = &app_sysmon;
  }
  if (g_app_count < APP_MGR_MAX_APPS) {
    g_apps[g_app_count++] = &app_calendar;
  }

  SD_LOGI("app manager initialized with %u app(s)",
          (unsigned int) g_app_count);
  return 0;
}

int app_mgr_show(const char *app_id)
{
  if (app_id == NULL) {
    return -1;
  }

  const sd_app_t *app = find_app(app_id);
  if (app == NULL) {
    SD_LOGE("unknown app id: %s", app_id);
    return -1;
  }

  if (g_active == app) {
    /* Already active; nothing to do. */
    return 0;
  }

  /* Lifecycle (create-on-switch): tear down the active app before switching. */
  if (g_active != NULL && g_active->destroy != NULL) {
    g_active->destroy();
  }

  g_active = app;

  /* Clear the screen so the new app starts from a blank slate. The previous
   * app's LVGL objects are removed here rather than in destroy(), so each app
   * only needs to render its own UI fresh in create(). */
  lv_obj_clean(lv_screen_active());

  if (g_active->create != NULL) {
    g_active->create(lv_screen_active());
  }

  SD_LOGI("showing app: %s (%s)", app->id, app->name);
  return 0;
}

const sd_app_t *app_mgr_get_active(void)
{
  return g_active;
}

int app_mgr_dispatch_data(const char *app_id, const uint8_t *payload,
                          size_t len)
{
  if (g_active == NULL || app_id == NULL) {
    return -1;
  }
  if (strcmp(g_active->id, app_id) != 0) {
    SD_LOGW("DATA for inactive app '%s', active app is '%s'", app_id,
            g_active->id);
    return -1;
  }
  if (g_active->on_data != NULL) {
    g_active->on_data(payload, len);
  }
  return 0;
}

void app_mgr_shutdown(void)
{
  if (g_autoswitch_timer != NULL) {
    lv_timer_del(g_autoswitch_timer);
    g_autoswitch_timer = NULL;
  }
  g_autoswitch_enabled = false;
  g_autoswitch_interval_ms = 0u;

  if (g_active != NULL && g_active->destroy != NULL) {
    g_active->destroy();
    g_active = NULL;
  }
  g_app_count = 0u;
}

/**
 * @brief Timer callback: switch to the next registered app.
 *
 * Advances from the currently active app to the next one in the registry,
 * wrapping around to the first app after the last. Runs on the LVGL thread.
 *
 * @param timer LVGL timer (unused).
 */
static void autoswitch_timer_cb(lv_timer_t *timer)
{
  (void) timer;

  if (g_app_count == 0u || g_active == NULL) {
    return;
  }

  /* Find the index of the currently active app. */
  size_t current = 0u;
  bool found = false;
  for (size_t i = 0u; i < g_app_count; i++) {
    if (g_apps[i] == g_active) {
      current = i;
      found = true;
      break;
    }
  }
  if (!found) {
    return;
  }

  /* Advance to the next app, wrapping around. */
  size_t next = (current + 1u) % g_app_count;
  app_mgr_show(g_apps[next]->id);
}

int app_mgr_autoswitch_set(bool enable, uint32_t interval_ms)
{
  if (enable && interval_ms == 0u) {
    return -1;
  }

  /* Stop any existing timer. */
  if (g_autoswitch_timer != NULL) {
    lv_timer_del(g_autoswitch_timer);
    g_autoswitch_timer = NULL;
  }

  g_autoswitch_enabled = enable;
  g_autoswitch_interval_ms = interval_ms;

  if (enable) {
    g_autoswitch_timer = lv_timer_create(autoswitch_timer_cb,
                                         interval_ms, NULL);
    if (g_autoswitch_timer == NULL) {
      g_autoswitch_enabled = false;
      SD_LOGE("cannot create automatic app switching timer");
      return -1;
    }
  }

  SD_LOGI("automatic app switching %s (interval %u ms)",
          enable ? "enabled" : "disabled",
          (unsigned int) interval_ms);
  return 0;
}

bool app_mgr_autoswitch_enabled(void)
{
  return g_autoswitch_enabled;
}
