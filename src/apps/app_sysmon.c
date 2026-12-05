/**
 * @file app_sysmon.c
 * @brief System monitor app: CPU temperature screen with fixed backlight brightness.
 *
 * Previously lived in main.c as the temperature screen. Renamed to app_sysmon
 * because it will later show more than just CPU temperature (for example,
 * additional system stats).
 */

#include "sysdisp/app/app.h"
#include "sysdisp/display.h"
#include "sysdisp/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** @brief Path to the Linux thermal zone temperature on Raspberry Pi. */
#define CPU_TEMP_PATH "/sys/class/thermal/thermal_zone0/temp"

/** @brief Temperature refresh period in milliseconds. */
#define TEMP_UPDATE_PERIOD_MS 5000u

/** @brief Default backlight brightness in percent (0 = off, 100 = full). */
#define DEFAULT_BACKLIGHT_BRIGHTNESS 30u

/** @brief Label showing the current CPU temperature value. */
static lv_obj_t *g_temp_value_label;

/** @brief Temperature refresh timer. */
static lv_timer_t *g_temp_timer;

/**
 * @brief Read the CPU temperature in millidegrees Celsius.
 *
 * Reads the Linux thermal-zone sysfs file used on Raspberry Pi.
 *
 * @param out_millic Output temperature in millidegrees Celsius.
 * @return 0 on success, -1 on failure.
 */
static int read_cpu_temp_millic(int *out_millic)
{
  FILE *file;
  char buf[32];
  char *end;
  long value;

  file = fopen(CPU_TEMP_PATH, "r");
  if (file == NULL) {
    return -1;
  }
  if (fgets(buf, sizeof(buf), file) == NULL) {
    fclose(file);
    return -1;
  }
  fclose(file);

  value = strtol(buf, &end, 10);
  if (end == buf) {
    return -1;
  }

  *out_millic = (int) value;
  return 0;
}

/**
 * @brief Update a label with the current CPU temperature.
 *
 * Formats the temperature as whole degrees and one decimal digit without
 * using floating-point formatting, which keeps the update lightweight on Pi
 * B+.
 *
 * @param label LVGL label object to update.
 */
static void update_temp_label(lv_obj_t * label)
{
  char text[32];
  int millic;

  if (read_cpu_temp_millic(&millic) == 0) {
    int negative = (millic < 0);
    unsigned int value = (unsigned int) (negative ? -millic : millic);

    (void) snprintf(text, sizeof(text), "%s%u.%03u",
                    negative ? "-" : "", value / 1000u, value % 1000u);
  } else {
    (void) snprintf(text, sizeof(text), "N/A");
  }

  lv_label_set_text(label, text);
}

/**
 * @brief LVGL timer callback that refreshes the temperature label.
 *
 * @param timer LVGL timer (unused).
 */
static void temp_timer_cb(lv_timer_t * timer)
{
  (void) timer;
  if (g_temp_value_label != NULL) {
    update_temp_label(g_temp_value_label);
  }
}

/**
 * @brief Create the system monitor screen.
 *
 * Builds a dark screen with a "CPU" title and a large temperature value
 * label. Sets the backlight to the default brightness and starts the
 * temperature refresh timer.
 *
 * @param parent Active screen to add objects to.
 */
static void create_sysmon_screen(lv_obj_t *parent)
{
  lv_obj_t *title;
  lv_obj_t *value;

  lv_obj_set_style_bg_color(parent, lv_color_hex(0x102030), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, LV_PART_MAIN);

  title = lv_label_create(parent);
  lv_label_set_text(title, "CPU");
  lv_obj_set_style_text_font(title, &lv_font_montserrat_48, LV_PART_MAIN);
  lv_obj_set_style_text_color(title, lv_color_hex(0xD0D8E0), LV_PART_MAIN);
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 30);

  value = lv_label_create(parent);
  lv_label_set_text(value, "--.- C");
  lv_obj_set_style_text_font(value, &lv_font_montserrat_48, LV_PART_MAIN);
  lv_obj_set_style_text_color(value, lv_color_hex(0xFFEB3B), LV_PART_MAIN);
  lv_obj_set_width(value, LV_PCT(100));
  lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
  lv_obj_align(value, LV_ALIGN_CENTER, 0, 10);

  g_temp_value_label = value;
  update_temp_label(g_temp_value_label);

  /* Fixed backlight brightness (net control will override this later). */
  if (display_backlight_set_brightness(DEFAULT_BACKLIGHT_BRIGHTNESS) != 0) {
    SD_LOGW("cannot set default backlight brightness to %u%%",
            DEFAULT_BACKLIGHT_BRIGHTNESS);
  }

  g_temp_timer = lv_timer_create(temp_timer_cb, TEMP_UPDATE_PERIOD_MS, NULL);
}

/**
 * @brief Release the system monitor app's resources.
 *
 * Deletes LVGL timers and clears object references so no dangling callbacks
 * remain after the app is switched away.
 */
static void destroy_sysmon(void)
{
  if (g_temp_timer != NULL) {
    lv_timer_del(g_temp_timer);
    g_temp_timer = NULL;
  }
  g_temp_value_label = NULL;
}

/**
 * @brief Handle a DATA payload (not used in Phase 1).
 *
 * @param payload Payload bytes (unused).
 * @param len Payload length in bytes (unused).
 */
static void on_sysmon_data(const uint8_t *payload, size_t len)
{
  (void) payload;
  (void) len;
  /* No DATA handling in Phase 1; reserved for Phase 3. */
}

const sd_app_t app_sysmon = {
  .id = "sysmon",
  .name = "System Monitor",
  .create = create_sysmon_screen,
  .destroy = destroy_sysmon,
  .on_data = on_sysmon_data,
};
