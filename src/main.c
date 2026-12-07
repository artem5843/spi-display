/**
 * @file main.c
 * @brief Application entry point.
 *
 * Thin entry point: initializes the display, LVGL port, and app manager,
 * starts the TCP network control server, shows the default app, then runs
 * the LVGL timer loop while draining net -> LVGL control messages. All
 * screen logic lives in app modules under src/apps/.
 */

#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "lvgl.h"

#include "lvglport/lvglport.h"
#include "sysdisp/app/app_mgr.h"
#include "sysdisp/display.h"
#include "sysdisp/log.h"
#include "sysdisp/net.h"

/** @brief Default backlight brightness in percent (0 = off, 100 = full). */
#define DEFAULT_BACKLIGHT_BRIGHTNESS 20u

/** @brief Default app id shown on startup and after RELEASE/timeout. */
#define DEFAULT_APP_ID "space"

/** @brief Termination flag set by the SIGINT/SIGTERM handler. */
static volatile sig_atomic_t g_terminate = 0;

/** @brief Signal handler: sets the termination flag only. Never calls LVGL
 *         or queue functions. */
static void on_signal(int sig)
{
  (void) sig;
  g_terminate = 1;
}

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
 * shows the default app, starts the TCP network control server, and runs
 * the LVGL timer loop while draining net -> LVGL control messages.
 *
 * @return EXIT_SUCCESS on normal process exit, EXIT_FAILURE on init failure.
 */
int main(void)
{
  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = on_signal;
  sigaction(SIGINT, &sa, NULL);
  sigaction(SIGTERM, &sa, NULL);

  SD_LOGI("spi display starting");

  if (display_init() != 0) {
    return EXIT_FAILURE;
  }

  if (display_backlight_set_brightness(DEFAULT_BACKLIGHT_BRIGHTNESS) != 0) {
    SD_LOGW("cannot set default backlight brightness to %u%%",
            DEFAULT_BACKLIGHT_BRIGHTNESS);
  }
  SD_LOGI("birghtness set to %u %%", DEFAULT_BACKLIGHT_BRIGHTNESS);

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

  /* Start the TCP network control server (default port 7310). */
  if (net_server_start(0) != 0) {
    SD_LOGE("cannot start network control server");
    app_mgr_shutdown();
    display_shutdown();
    return EXIT_FAILURE;
  }
  SD_LOGI("network control server started on port %u",
          (unsigned int) net_server_port());

  while (!g_terminate) {
    lv_timer_handler();

    /* Drain net -> LVGL control messages (SHOW, RELEASE) and apply them on
     * the LVGL thread. All LVGL calls happen here, never in the net thread. */
    net_server_drain();

    /* Sleep up to LV_DEF_REFR_PERIOD (33 ms) instead of polling every
     * 5 ms. LVGL's default refresh period is 33 ms, so waking faster
     * wastes CPU on the single-core Pi B+. A control message wakes the
     * LVGL thread via lv_async_call() so the response latency is still
     * well within one sleep interval. */
    sleep_ms(33);
  }

  SD_LOGI("shutting down");

  net_server_stop();
  app_mgr_shutdown();
  display_shutdown();

  return EXIT_SUCCESS;
}
