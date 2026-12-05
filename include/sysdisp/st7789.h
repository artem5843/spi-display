/**
 * @file st7789.h
 * @brief Driver for Sitronix ST7789 SPI display controllers.
 *
 * The driver owns the SPI bus and the two GPIO lines used for data/command
 * selection and hardware reset. It supports RGB565 output and exposes a
 * windowed bitmap write that maps directly onto an LVGL flush callback.
 */

#ifndef SYSDISP_ST7789_H
#define SYSDISP_ST7789_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Hardware and panel configuration.
 *
 * Fields use the panel's native orientation. Rotation changes the MADCTL
 * register only, so offsets must be expressed in the panel's native
 * coordinate space.
 */
typedef struct {
    /** SPI device node, for example "/dev/spidev0.0". */
  const char *spi_device;

    /** SPI clock in hertz. */
  uint32_t spi_speed_hz;

    /** SPI mode, 0 to 3. ST7789 panels commonly use mode 3. */
  uint8_t spi_mode;

    /** GPIO connected to the panel data/command pin. */
  unsigned int pin_dc;

    /** GPIO connected to the panel reset pin. */
  unsigned int pin_rst;

    /** Visible panel width in pixels. */
  uint16_t width;

    /** Visible panel height in pixels. */
  uint16_t height;

    /** Horizontal offset of the visible area inside the controller RAM. */
  uint16_t x_offset;

    /** Vertical offset of the visible area inside the controller RAM. */
  uint16_t y_offset;

    /** Display rotation from 0 to 3. */
  uint8_t rotation;

    /** Send INVON during initialization. */
  bool invert;
} st7789_config_t;

/**
 * @brief Default configuration for a Raspberry Pi and a 240x240 ST7789 panel.
 *
 * Adjust the SPI speed, GPIO numbers, dimensions and offsets to match the
 * actual wiring and module.
 */
#define ST7789_CONFIG_DEFAULT                                                                    \
    {                                                                                            \
        .spi_device = "/dev/spidev0.0",                                                          \
        .spi_speed_hz = 40000000u,                                                               \
        .spi_mode = 3u,                                                                          \
        .pin_dc = 25u,                                                                           \
        .pin_rst = 24u,                                                                          \
        .width = 240u,                                                                           \
        .height = 240u,                                                                          \
        .x_offset = 0u,                                                                          \
        .y_offset = 0u,                                                                          \
        .rotation = 0u,                                                                          \
        .invert = true,                                                                          \
    }

/**
 * @brief Open the bus, reset the panel and run the initialization sequence.
 *
 * The configuration structure is copied, so the caller does not need to keep
 * it alive after the call.
 *
 * @param config Panel and wiring configuration.
 * @return 0 on success, -1 on failure with errno set.
 */
int st7789_init(const st7789_config_t * config);

/**
 * @brief Release the SPI bus and GPIO mapping.
 *
 * The panel keeps displaying its current contents after this call.
 */
void st7789_deinit(void);

/**
 * @brief Program the controller address window.
 *
 * Coordinates are relative to the visible area and are translated by the
 * configured offsets. The window is used by the next RAM write.
 *
 * @param x0 Left edge, inclusive.
 * @param y0 Top edge, inclusive.
 * @param x1 Right edge, inclusive.
 * @param y1 Bottom edge, inclusive.
 * @return 0 on success, -1 on failure with errno set.
 */
int st7789_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);

/**
 * @brief Fill the whole visible area with one RGB565 color.
 *
 * @param color RGB565 color value.
 * @return 0 on success, -1 on failure with errno set.
 */
int st7789_fill(uint16_t color);

/**
 * @brief Fill a rectangle with one RGB565 color.
 *
 * @param x Left edge.
 * @param y Top edge.
 * @param width Rectangle width in pixels.
 * @param height Rectangle height in pixels.
 * @param color RGB565 color value.
 * @return 0 on success, -1 on failure with errno set.
 */
int st7789_fill_rect(uint16_t x, uint16_t y, uint16_t width,
                     uint16_t height, uint16_t color);

/**
 * @brief Draw an RGB565 bitmap into a rectangle.
 *
 * Pixels are streamed as raw bytes in chunks. The buffer must already be in
 * panel byte order (big-endian RGB565), which matches LVGL when configured
 * with LV_COLOR_FORMAT_RGB565_SWAPPED.
 *
 * @param x Left edge.
 * @param y Top edge.
 * @param width Bitmap width in pixels.
 * @param height Bitmap height in pixels.
 * @param pixels Source bitmap, row-major, RGB565 in panel byte order.
 * @return 0 on success, -1 on failure with errno set.
 */
int st7789_draw_bitmap(uint16_t x, uint16_t y, uint16_t width,
                       uint16_t height, const uint16_t * pixels);

/*============================================================================
 * Display power / sleep control (ST7789 commands)
 *============================================================================*/

/** @brief Turn the display off (blank). Panel RAM is retained. */
int st7789_display_off(void);

/** @brief Turn the display on. */
int st7789_display_on(void);

/** @brief Enter sleep mode (SLPIN). Oscillator off, minimal panel power. */
int st7789_sleep_in(void);

/** @brief Exit sleep mode (SLPOUT). */
int st7789_sleep_out(void);

/**
 * @brief Convenience: turn the whole display on or off.
 *
 * Uses DISPON / DISPOFF. The panel keeps its frame buffer contents.
 *
 * @param on true to turn on, false to blank.
 * @return 0 on success, -1 on failure with errno set.
 */
int st7789_display_set_power(bool on);

/**
 * @brief Convenience: put the panel to sleep or wake it.
 *
 * Uses SLPIN / SLPOUT. This is the deepest software-controlled power state
 * and requires a wake-up delay after SLPOUT.
 *
 * @param sleep true to sleep, false to wake.
 * @return 0 on success, -1 on failure with errno set.
 */
int st7789_display_set_sleep(bool sleep);

#endif
