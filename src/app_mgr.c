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
extern const sd_app_t app_space;

/** @brief Maximum number of registered apps. */
#define APP_MGR_MAX_APPS 8u

/** @brief Registered app table. */
static const sd_app_t *g_apps[APP_MGR_MAX_APPS];
/** @brief Number of registered apps. */
static size_t g_app_count = 0u;
/** @brief Currently active app, or NULL if none. */
static const sd_app_t *g_active = NULL;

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
  if (g_app_count < APP_MGR_MAX_APPS) {
    g_apps[g_app_count++] = &app_space;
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
  if (g_active != NULL && g_active->destroy != NULL) {
    g_active->destroy();
    g_active = NULL;
  }
  g_app_count = 0u;
}
