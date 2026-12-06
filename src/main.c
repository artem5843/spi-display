/**
 * @file main.c
 * @brief Application entry point.
 *
 * Thin entry point: initializes the display, LVGL port, and app manager,
 * shows the default app, then runs the LVGL timer loop. All screen logic
 * lives in app modules under src/apps/.
 */

#include <stdlib.h>
#include <time.h>

#include "lvgl.h"

#include "lvglport/lvglport.h"
#include "sysdisp/app/app_mgr.h"
#include "sysdisp/display.h"
#include "sysdisp/log.h"

/** @brief Default app id shown on startup. */
#define DEFAULT_APP_ID "sysmon"

/**
 * @brief Automatic app switching interval in milliseconds (0 = disabled).
 *
 * Define at build time, e.g.
 *   make EXTRA_CPPFLAGS="-DSYSDISP_AUTOSWITCH_INTERVAL_MS=60000"
 * to cycle through all registered apps every 60 seconds.
 */
#ifndef SYSDISP_AUTOSWITCH_INTERVAL_MS
#define SYSDISP_AUTOSWITCH_INTERVAL_MS 60000u
#endif

/**
 * @brief Sleep for the given number of milliseconds.
 *
 * Used to pace the LVGL timer handler loop.
 *
 * @param milliseconds Delay duration in milliseconds.
 */
static void sleep_ms(unsigned int milliseconds)
{
  struct timespec req;

  req.tv_sec = (time_t) (milliseconds / 1000u);
  req.tv_nsec = (long) (milliseconds % 1000u) * 1000000L;
  nanosleep(&req, NULL);
}

/**
 * @brief Start the display application.
 *
 * Initializes the board display, brings up the LVGL port, registers and
 * shows the default app, and runs the LVGL timer loop.
 *
 * @return EXIT_SUCCESS on normal process exit, EXIT_FAILURE on init failure.
 */
int main(void)
{
  SD_LOGI("spi display starting");

  if (display_init() != 0) {
    return EXIT_FAILURE;
  }
  if (lvgl_port_init() != 0) {
    SD_LOGE("lvgl port init failed");
    display_shutdown();
    return EXIT_FAILURE;
  }

  if (app_mgr_init() != 0) {
    SD_LOGE("app manager init failed");
    display_shutdown();
    return EXIT_FAILURE;
  }

  if (app_mgr_show(DEFAULT_APP_ID) != 0) {
    SD_LOGE("cannot show default app '%s'", DEFAULT_APP_ID);
    app_mgr_shutdown();
    display_shutdown();
    return EXIT_FAILURE;
  }
  SD_LOGI("default app '%s' ready", DEFAULT_APP_ID);

#if SYSDISP_AUTOSWITCH_INTERVAL_MS > 0u
  if (app_mgr_autoswitch_set(true, SYSDISP_AUTOSWITCH_INTERVAL_MS) != 0) {
    SD_LOGE("cannot enable automatic app switching");
    app_mgr_shutdown();
    display_shutdown();
    return EXIT_FAILURE;
  }
#endif

  while (1) {
    lv_timer_handler();
    /* Sleep up to LV_DEF_REFR_PERIOD (33 ms) instead of polling every
     * 5 ms. LVGL's default refresh period is 33 ms, so waking faster
     * wastes CPU on the single-core Pi B+. Screen switches via
     * lv_async_call() are still handled within one sleep interval. */
    sleep_ms(33);
  }
}
