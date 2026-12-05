/**
 * @file lvgl_port.c
 * @brief LVGL display port for the board display facade.
 *
 * This file connects LVGL to the project's display_present() function. It
 * provides a monotonic tick source, a flush callback, and a default display
 * configured for full-screen RGB565 buffers.
 */

#include "lvglport/lvglport.h"

#include <stdint.h>
#include <time.h>

#include "lvgl.h"

#include "sysdisp/board.h"
#include "sysdisp/display.h"

/*
 * Direct render mode needs a buffer that can cover the whole screen. Two
 * buffers are used so LVGL can prepare one frame while the other is being
 * flushed.
 */
static uint16_t draw_buffer_1[BOARD_DISPLAY_WIDTH * BOARD_DISPLAY_HEIGHT];
static uint16_t draw_buffer_2[BOARD_DISPLAY_WIDTH * BOARD_DISPLAY_HEIGHT];

/**
 * @brief Return a monotonic millisecond tick for LVGL.
 *
 * LVGL uses this callback for animations and timer handling.
 *
 * @return Milliseconds from a monotonic clock.
 */
static uint32_t lvgl_tick_ms(void)
{
  struct timespec now;

  clock_gettime(CLOCK_MONOTONIC, &now);
  return (uint32_t) ((uint64_t) now.tv_sec * 1000u +
                     (uint64_t) now.tv_nsec / 1000000u);
}

/**
 * @brief Flush an LVGL render area to the physical display.
 *
 * In direct render mode LVGL provides a full-screen draw buffer and asks the
 * driver to flush only the changed area. The source pointer must therefore be
 * offset into that buffer, and each row must be sent using the full buffer
 * stride.
 *
 * With LV_COLOR_FORMAT_RGB565_SWAPPED configured in lv_conf.h, RGB565 bytes
 * are already in the panel's big-endian byte order.
 *
 * @param display LVGL display being flushed.
 * @param area Screen area described by the pixel buffer.
 * @param pixels Pointer to the first pixel of the full draw buffer.
 */
static void lvgl_flush_cb(lv_display_t * display, const lv_area_t * area,
                          uint8_t * pixels)
{
  uint16_t x = (uint16_t) area->x1;
  uint16_t y = (uint16_t) area->y1;
  uint16_t width = (uint16_t) (area->x2 - area->x1 + 1);
  uint16_t height = (uint16_t) (area->y2 - area->y1 + 1);
  uint32_t stride_px = (uint32_t) lv_display_get_horizontal_resolution(display);
  const uint16_t *buf = (const uint16_t *) pixels;

  /*
   * Fast path: contiguous rows (full-width flush). Otherwise send row by row,
   * because the source area is a window inside the full-screen buffer.
   */
  if (x == 0 && width == (uint16_t) stride_px) {
    (void) display_present(x, y, width, height, buf + ((uint32_t) y * stride_px));
  } else {
    for (uint16_t row = 0; row < height; row++) {
      const uint16_t *row_pixels = buf + (((uint32_t) y + row) * stride_px + x);

      if (display_present(x, (uint16_t) (y + row), width, 1, row_pixels) != 0) {
        break;
      }
    }
  }

  lv_display_flush_ready(display);
}

/**
 * @brief Initialize LVGL and register the board display.
 *
 * Configures a default LVGL display using direct render mode with two
 * full-screen RGB565 buffers. The display facade must be initialized before
 * calling this function.
 *
 * @return 0 on success, -1 on failure.
 */
int lvgl_port_init(void)
{
  lv_display_t *display;

  lv_init();
  lv_tick_set_cb(lvgl_tick_ms);

  display = lv_display_create((int32_t) display_width(),
                              (int32_t) display_height());
  if (display == NULL) {
    return -1;
  }

  /*
   * RGB565_SWAPPED means LVGL keeps 16-bit color bytes in big-endian order,
   * which matches the SPI panel's expected byte order and avoids per-pixel
   * swapping in the flush path.
   */
  lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565_SWAPPED);
  lv_display_set_buffers(display, draw_buffer_1, draw_buffer_2,
                         sizeof(draw_buffer_1), LV_DISPLAY_RENDER_MODE_DIRECT);
  lv_display_set_flush_cb(display, lvgl_flush_cb);

  return 0;
}
