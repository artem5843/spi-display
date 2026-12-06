/**
 * @file app_sysclock.c
 * @brief System clock app: current time (hours:minutes) from system clock.
 *
 * Shows the local time in HH:MM format on a dark background, updated every
 * second. Renamed from nothing; this is a new Phase 1 app registered beside
 * the sysmon app in the app manager.
 */

#include "sysdisp/app/app.h"
#include "sysdisp/log.h"

#include <lvgl.h>

#include <stdio.h>
#include <time.h>

/** @brief Time refresh period in milliseconds. */
#define TIME_UPDATE_PERIOD_MS 1000u

/** @brief Foreground color: time (white). */
#define COLOR_TIME 0xFFFFFFu

/** @brief Background color (dark, same as sysmon). */
#define COLOR_BG 0x102030u

/** @brief Label object for the time. */
static lv_obj_t *g_time_label;

/** @brief Time refresh timer. */
static lv_timer_t *g_time_timer;

/**
 * @brief Format the current local time into HH:MM.
 *
 * @param buf Output buffer.
 * @param size Buffer size.
 * @return 0 on success, -1 on failure.
 */
static int format_time(char *buf, size_t size)
{
  time_t now;
  struct tm *tm;

  time(&now);
  tm = localtime(&now);
  if (tm == NULL) {
    return -1;
  }

  if (strftime(buf, size, "%H:%M", tm) == 0) {
    return -1;
  }

  return 0;
}

/**
 * @brief Update the time label with the current local time.
 *
 * @param timer LVGL timer (unused).
 */
static void update_time(lv_timer_t *timer)
{
  char buf[16];

  (void) timer;

  if (format_time(buf, sizeof(buf)) == 0) {
    lv_label_set_text(g_time_label, buf);
  } else {
    lv_label_set_text(g_time_label, "--:--");
    SD_LOGW("cannot read system time");
  }
}

/**
 * @brief Create the clock screen.
 *
 * Builds a dark screen with a single centered time label in HH:MM format,
 * then starts the per-second refresh timer.
 *
 * @param parent Active screen to add objects to.
 */
static void create_sysclock_screen(lv_obj_t *parent)
{
  lv_obj_set_style_bg_color(parent, lv_color_hex(COLOR_BG), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, LV_PART_MAIN);

  g_time_label = lv_label_create(parent);
  lv_label_set_text(g_time_label, "--:--");
  lv_obj_set_style_text_font(g_time_label, &lv_font_montserrat_48, LV_PART_MAIN);
  lv_obj_set_style_text_color(g_time_label, lv_color_hex(COLOR_TIME), LV_PART_MAIN);
  lv_obj_set_style_text_align(g_time_label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
  lv_obj_align(g_time_label, LV_ALIGN_CENTER, 0, 0);

  /* Initial update, then periodic refresh every second. */
  update_time(NULL);
  g_time_timer = lv_timer_create(update_time, TIME_UPDATE_PERIOD_MS, NULL);
}

/**
 * @brief Release the system clock app's resources.
 *
 * Deletes the time timer and clears object references so no dangling
 * callbacks remain after the app is switched away.
 */
static void destroy_sysclock(void)
{
  if (g_time_timer != NULL) {
    lv_timer_del(g_time_timer);
    g_time_timer = NULL;
  }
  g_time_label = NULL;
}

/**
 * @brief Handle a DATA payload (not used in Phase 1).
 *
 * @param payload Payload bytes (unused).
 * @param len Payload length in bytes (unused).
 */
static void on_sysclock_data(const uint8_t *payload, size_t len)
{
  (void) payload;
  (void) len;
  /* No DATA handling in Phase 1; reserved for Phase 3. */
}

const sd_app_t app_sysclock = {
  .id = "sysclock",
  .name = "System Clock",
  .create = create_sysclock_screen,
  .destroy = destroy_sysclock,
  .on_data = on_sysclock_data,
};
