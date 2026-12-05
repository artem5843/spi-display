/**
 * @file main.c
 * @brief Application entry point.
 */

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "lvgl.h"

#include "lvglport/lvglport.h"
#include "sysdisp/display.h"
#include "sysdisp/log.h"

/** @brief Path to the Linux thermal zone temperature on Raspberry Pi. */
#define CPU_TEMP_PATH "/sys/class/thermal/thermal_zone0/temp"

/** @brief Temperature refresh period in milliseconds. */
#define TEMP_UPDATE_PERIOD_MS 5000u

/** @brief Delay before backlight dimming starts, in milliseconds. */
#define DIMMING_START_DELAY_MS 5000u

/** @brief Interval between dimming steps, in milliseconds. */
#define DIMMING_STEP_INTERVAL_MS 5000u

/** @brief Brightness reduction per step, in percent. */
#define DIMMING_STEP_PERCENT 10u

/** @brief Final target brightness, in percent. */
#define DIMMING_TARGET_PERCENT 10u

/** @brief Label showing the current CPU temperature value. */
static lv_obj_t *g_temp_value_label;

/** @brief Elapsed time since start, in milliseconds. */
static uint32_t g_dim_elapsed_ms = 0u;

/** @brief Current dimming brightness in percent. */
static uint8_t g_dim_brightness = 100u;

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
 * Formats the temperature as whole degrees and one decimal digit without using
 * floating-point formatting, which keeps the update lightweight on Pi B+.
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
 * @brief LVGL timer callback that gradually dims the backlight.
 *
 * Starts dimming after DIMMING_START_DELAY_MS, then reduces brightness by
 * DIMMING_STEP_PERCENT every DIMMING_STEP_INTERVAL_MS until the target is
 * reached. Deletes itself when done.
 *
 * @param timer LVGL timer (unused).
 */
static void dimming_test_timer_cb(lv_timer_t * timer)
{
  (void) timer;

  g_dim_elapsed_ms += DIMMING_STEP_INTERVAL_MS;

  if (g_dim_elapsed_ms < DIMMING_START_DELAY_MS) {
    return;
  }

  if (g_dim_brightness > DIMMING_TARGET_PERCENT) {
    g_dim_brightness = (uint8_t) (g_dim_brightness - DIMMING_STEP_PERCENT);
    if (g_dim_brightness < DIMMING_TARGET_PERCENT) {
      g_dim_brightness = DIMMING_TARGET_PERCENT;
    }

    if (display_backlight_set_brightness(g_dim_brightness) != 0) {
      SD_LOGE("dimming test: cannot set backlight brightness to %u%%",
              g_dim_brightness);
      lv_timer_del(timer);
      return;
    }

    SD_LOGI("dimming test: backlight %u%%", g_dim_brightness);

    if (g_dim_brightness == DIMMING_TARGET_PERCENT) {
      SD_LOGI("dimming test: reached target brightness %u%%, stopping",
              DIMMING_TARGET_PERCENT);
      lv_timer_del(timer);
    }
  }
}

/**
 * @brief Create the temperature display screen.
 *
 * Creates a simple dark screen with a title and a large temperature value
 * label. The value is updated immediately and then refreshed periodically.
 */
static void create_temp_screen(void)
{
  lv_obj_t *screen;
  lv_obj_t *title;
  lv_obj_t *value;

  screen = lv_screen_active();
  lv_obj_set_style_bg_color(screen, lv_color_hex(0x102030), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);

  title = lv_label_create(screen);
  lv_label_set_text(title, "CPU");
  lv_obj_set_style_text_font(title, &lv_font_montserrat_48, LV_PART_MAIN);
  lv_obj_set_style_text_color(title, lv_color_hex(0xD0D8E0), LV_PART_MAIN);
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 30);

  value = lv_label_create(screen);
  lv_label_set_text(value, "--.- C");
  lv_obj_set_style_text_font(value, &lv_font_montserrat_48, LV_PART_MAIN);
  lv_obj_set_style_text_color(value, lv_color_hex(0xFFEB3B), LV_PART_MAIN);
  lv_obj_set_width(value, LV_PCT(100));
  lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
  lv_obj_align(value, LV_ALIGN_CENTER, 0, 10);

  g_temp_value_label = value;
  update_temp_label(g_temp_value_label);
  (void) lv_timer_create(temp_timer_cb, TEMP_UPDATE_PERIOD_MS, NULL);
}

/**
 * @brief Start the display application.
 *
 * Initializes the board display, brings up the LVGL port, shows the CPU
 * temperature screen, and runs the LVGL timer loop.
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

  create_temp_screen();
  SD_LOGI("temperature screen ready");

  /* Start the backlight dimming test (full -> 10% over ~23 seconds). */
  (void) lv_timer_create(dimming_test_timer_cb, DIMMING_STEP_INTERVAL_MS,
                         NULL);

  while (1) {
    lv_timer_handler();
    /* Sleep up to LV_DEF_REFR_PERIOD (33 ms) instead of polling every
     * 5 ms. LVGL's default refresh period is 33 ms, so waking faster
     * wastes CPU on the single-core Pi B+. Screen switches via
     * lv_async_call() are still handled within one sleep interval. */
    sleep_ms(33);
  }
}
