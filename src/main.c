/**
 * @file main.c
 * @brief Application entry point.
 */

#include <stdlib.h>
#include <time.h>

#include "lvgl.h"

#include "lvglport/lvglport.h"
#include "sysdisp/display.h"
#include "sysdisp/log.h"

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
 * @brief Create a minimal LVGL screen used to verify the display port.
 *
 * Sets a yellow background and places a centered label so a successful bring-up
 * is visible without input devices.
 */
static void create_test_screen(void)
{
  lv_obj_t *screen;
  lv_obj_t *label;

  screen = lv_screen_active();
  lv_obj_set_style_bg_color(screen, lv_color_hex(0xFFEB3B), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);

  label = lv_label_create(screen);
  lv_label_set_text(label, "LVGL OK");
  lv_obj_set_style_text_color(label, lv_color_hex(0x202020), LV_PART_MAIN);
  lv_obj_center(label);
}

/**
 * @brief Start the display application.
 *
 * Initializes the board display, brings up the LVGL port, shows a basic yellow
 * test screen, and runs the LVGL timer loop.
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

  create_test_screen();
  SD_LOGI("lvgl test screen ready");

  while (1) {
    lv_timer_handler();
    sleep_ms(5);
  }
}
