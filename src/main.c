/**
 * @file main.c
 * @brief Application entry point and display smoke test.
 */

#include <stdlib.h>

#include "sysdisp/display.h"
#include "sysdisp/log.h"

/**
 * @brief Draw three vertical color bars using the display facade.
 *
 * The bars exercise full-screen clear and windowed fills, which is enough to
 * verify SPI, GPIO and panel initialization.
 *
 * @return 0 on success, -1 if any write fails.
 */
static int draw_test_pattern(void)
{
  uint16_t width = display_width();
  uint16_t height = display_height();
  uint16_t bar_width = (uint16_t) (width / 3u);
  uint16_t last_width = (uint16_t) (width - 2u * bar_width);

  if (display_clear(0x0000u) != 0) {
    return -1;
  }
  if (display_fill_rect(0, 0, bar_width, height, 0xF800u) != 0) {
    return -1;
  }
  if (display_fill_rect(bar_width, 0, bar_width, height, 0x07E0u) != 0) {
    return -1;
  }
  if (display_fill_rect
      ((uint16_t) (2u * bar_width), 0, last_width, height, 0x001Fu) != 0) {
    return -1;
  }
  return 0;
}

/**
 * @brief Initialize the display, draw the test pattern and release resources.
 *
 * @return EXIT_SUCCESS on success, EXIT_FAILURE on failure.
 */
int main(void)
{
  SD_LOGI("sysdisp starting");

  if (display_init() != 0) {
    return EXIT_FAILURE;
  }
  if (draw_test_pattern() != 0) {
    SD_LOGE("failed to draw test pattern");
    display_shutdown();
    return EXIT_FAILURE;
  }

  SD_LOGI("test pattern drawn");
  display_shutdown();
  return EXIT_SUCCESS;
}
