/**
 * @file app_calendar.c
 * @brief Calendar app: full-screen LVGL calendar showing the current month.
 *
 * Displays the current month using the LVGL calendar widget, sized to fill
 * the screen. No time display; purely a calendar view.
 */

#include "sysdisp/app/app.h"
#include "sysdisp/log.h"

#include <lvgl.h>

#include <time.h>

/** @brief Background color (dark, same as other apps). */
#define COLOR_BG 0x102030u

/** @brief Calendar widget object. */
static lv_obj_t *g_calendar;

/**
 * @brief Create the calendar screen.
 *
 * Builds a dark screen with an LVGL calendar widget sized to fill the
 * screen, set to the current local date.
 *
 * @param parent Active screen to add objects to.
 */
static void create_calendar_screen(lv_obj_t *parent)
{
  lv_obj_set_style_bg_color(parent, lv_color_hex(COLOR_BG), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, LV_PART_MAIN);

  g_calendar = lv_calendar_create(parent);

  /* Style */
  lv_obj_set_style_bg_color(g_calendar, lv_color_hex(0x1E1E1E), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(g_calendar, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(g_calendar, LV_OPA_TRANSP, LV_PART_ITEMS);
  lv_obj_set_style_border_width(g_calendar, 1, LV_PART_ITEMS);
  lv_obj_set_style_border_color(g_calendar, lv_color_hex(0x444444), LV_PART_ITEMS);
  lv_obj_t * btnm = lv_calendar_get_btnmatrix(g_calendar);
  lv_obj_set_style_text_color(btnm, lv_color_white(), LV_PART_ITEMS);
  lv_obj_set_style_text_color(btnm, lv_color_hex(0xAAAAAA), LV_PART_ITEMS | LV_STATE_DISABLED);
  lv_obj_set_style_text_color(btnm, lv_color_white(), LV_PART_ITEMS | LV_STATE_CHECKED);

  lv_obj_set_size(g_calendar, lv_obj_get_width(parent),
                  lv_obj_get_height(parent));
  lv_obj_center(g_calendar);

  /* Set the calendar to the current local date. */
  time_t now;
  struct tm *tm;
  time(&now);
  tm = localtime(&now);
  if (tm != NULL) {
    lv_calendar_set_today_date(g_calendar,
                               (uint32_t) tm->tm_year + 1900,
                               (uint32_t) tm->tm_mon + 1,
                               (uint32_t) tm->tm_mday);
    lv_calendar_set_month_shown(g_calendar,
                                (uint32_t) tm->tm_year + 1900,
                                (uint32_t) tm->tm_mon + 1);
  }
}

/**
 * @brief Release the calendar app's resources.
 *
 * Clears object references so no dangling callbacks remain after the app is
 * switched away. The screen is cleaned by the app manager before the next
 * app is created.
 */
static void destroy_calendar(void)
{
  g_calendar = NULL;
}

/**
 * @brief Handle a DATA payload (not used in Phase 1).
 *
 * @param payload Payload bytes (unused).
 * @param len Payload length in bytes (unused).
 */
static void on_calendar_data(const uint8_t *payload, size_t len)
{
  (void) payload;
  (void) len;
  /* No DATA handling in Phase 1; reserved for Phase 3. */
}

const sd_app_t app_calendar = {
  .id = "syscalendar",
  .name = "Calendar",
  .create = create_calendar_screen,
  .destroy = destroy_calendar,
  .on_data = on_calendar_data,
};
