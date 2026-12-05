/**
 * @file display.h
 * @brief Board-level display facade.
 *
 * This is the interface the application and future graphics stack use. The
 * ST7789 driver stays generic, while this layer owns the board wiring from
 * board.h. An LVGL port only needs display_present() to push pixels.
 */

#ifndef SYSDISP_DISPLAY_H
#define SYSDISP_DISPLAY_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Initialize the display described by board.h.
 *
 * Opens SPI, maps GPIO and runs the panel initialization sequence.
 *
 * @return 0 on success, -1 on failure.
 */
int display_init(void);

/**
 * @brief Release display resources.
 *
 * Safe to call when the display was never initialized.
 */
void display_shutdown(void);

/**
 * @brief Get the display width in pixels.
 */
uint16_t display_width(void);

/**
 * @brief Get the display height in pixels.
 */
uint16_t display_height(void);

/**
 * @brief Clear the whole display to one RGB565 color.
 *
 * @param rgb565 Color value.
 * @return 0 on success, -1 on failure.
 */
int display_clear(uint16_t rgb565);

/**
 * @brief Fill a rectangle with one RGB565 color.
 *
 * @param x Left edge.
 * @param y Top edge.
 * @param width Rectangle width in pixels.
 * @param height Rectangle height in pixels.
 * @param rgb565 Color value.
 * @return 0 on success, -1 on failure.
 */
int display_fill_rect(uint16_t x, uint16_t y, uint16_t width,
                      uint16_t height, uint16_t rgb565);

/**
 * @brief Present an RGB565 bitmap at the given position.
 *
 * This is the single entry point a rendering backend, including LVGL, needs
 * in order to put pixels on the panel. The bitmap is written as raw bytes, so
 * it must already use panel byte order (big-endian RGB565). This matches
 * LVGL when configured with LV_COLOR_FORMAT_RGB565_SWAPPED.
 *
 * @param x Left edge.
 * @param y Top edge.
 * @param width Bitmap width in pixels.
 * @param height Bitmap height in pixels.
 * @param rgb565 Source bitmap, row-major, RGB565 in panel byte order.
 * @return 0 on success, -1 on failure.
 */
int display_present(uint16_t x, uint16_t y, uint16_t width,
                    uint16_t height, const uint16_t * rgb565);

/**
 * @brief Put the display to sleep (SLPIN).
 *
 * The panel controller oscillator stops and power drops to a minimum. The
 * frame buffer contents are retained. Use display_wake() to restore.
 *
 * @return 0 on success, -1 on failure.
 */
int display_sleep(void);

/**
 * @brief Wake the display from sleep (SLPOUT + DISPON).
 *
 * @return 0 on success, -1 on failure.
 */
int display_wake(void);

/**
 * @brief Blank or un-blank the display without sleeping.
 *
 * Uses DISPOFF / DISPON. Panel RAM is retained, so this is suitable for
 * short idle blanking.
 *
 * @param on true to show, false to blank.
 * @return 0 on success, -1 on failure.
 */
int display_set_power(bool on);

/**
 * @brief Set the backlight on or off.
 *
 * Requires BOARD_PIN_BACKLIGHT to be wired to the panel BLK pin. If no
 * backlight GPIO is configured, this function succeeds but does nothing.
 *
 * @param on true to enable backlight, false to disable.
 * @return 0 on success, -1 on failure.
 */
int display_backlight_set(bool on);

/**
 * @brief Set the backlight brightness (0 = off, 100 = full).
 *
 * Requires BOARD_PIN_BACKLIGHT wired to a PWM-capable GPIO. Currently only
 * on/off is implemented; pass 0 for off and any non-zero value for full.
 *
 * @param percent Brightness in percent, 0 to 100.
 * @return 0 on success, -1 on failure.
 */
int display_backlight_set_brightness(uint8_t percent);

#endif
