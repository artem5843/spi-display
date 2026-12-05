/**
 * @file st7789.c
 * @brief ST7789 SPI display driver.
 */

#include "sysdisp/st7789.h"

#include <errno.h>
#include <stddef.h>
#include <string.h>
#include <time.h>

#include "sysdisp/gpio.h"
#include "sysdisp/log.h"
#include "sysdisp/spi.h"

/**
 * @brief ST7789 software reset.
 */
#define ST7789_CMD_SWRESET 0x01u

/**
 * @brief Leave sleep mode.
 */
#define ST7789_CMD_SLPOUT 0x11u

/**
 * @brief Enable normal display mode.
 */
#define ST7789_CMD_NORON 0x13u

/**
 * @brief Enable display inversion.
 */
#define ST7789_CMD_INVON 0x21u

/**
 * @brief Turn the display on.
 */
#define ST7789_CMD_DISPON 0x29u

/**
 * @brief Turn the display off (blank). Panel RAM is retained.
 */
#define ST7789_CMD_DISPOFF 0x28u

/**
 * @brief Enter sleep mode. Oscillator off, minimal panel power.
 */
#define ST7789_CMD_SLPIN 0x10u

/**
 * @brief Exit sleep mode.
 */
#define ST7789_CMD_SLPOUT 0x11u

/**
 * @brief Set the column address window.
 */
#define ST7789_CMD_CASET 0x2Au

/**
 * @brief Set the row address window.
 */
#define ST7789_CMD_RASET 0x2Bu

/**
 * @brief Start a write to display RAM.
 */
#define ST7789_CMD_RAMWR 0x2Cu

/**
 * @brief Set memory data access control, including rotation.
 */
#define ST7789_CMD_MADCTL 0x36u

/**
 * @brief Set the interface pixel format.
 */
#define ST7789_CMD_COLMOD 0x3Au

/**
 * @brief Interface pixel format value for 16-bit RGB565.
 *
 * This is the value required by ST7789 datasheets. Some ST7735-based or
 * clone panels expect 0x05 instead; change this define if colors are wrong.
 */
#define ST7789_COLMOD_RGB565 0x55u

/**
 * @brief Number of pixels converted per SPI transfer.
 *
 * 256 pixels occupy 512 bytes, well below the default spidev buffer size.
 */
#define ST7789_CHUNK_PIXELS 256u

/**
 * @brief Cached panel configuration.
 */
static st7789_config_t panel_config;

/**
 * @brief True once the panel has been initialized successfully.
 */
static bool panel_ready;

/**
 * @brief Sleep for a number of milliseconds.
 *
 * Retries when the sleep is interrupted by a signal.
 *
 * @param milliseconds Delay length.
 */
static void st7789_delay_ms(unsigned int milliseconds)
{
  struct timespec remaining;
  struct timespec request;

  request.tv_sec = (time_t) (milliseconds / 1000u);
  request.tv_nsec = (long) (milliseconds % 1000u) * 1000000L;
  remaining = request;

  while (nanosleep(&remaining, &remaining) == -1 && errno == EINTR) {
  }
}

/**
 * @brief Send one command byte to the controller.
 *
 * Drives the data/command line low before the transfer.
 *
 * @param command Command opcode.
 * @return 0 on success, -1 on failure.
 */
static int st7789_send_command(uint8_t command)
{
  if (gpio_write(panel_config.pin_dc, false) != 0) {
    return -1;
  }
  return spi_write(&command, 1);
}

/**
 * @brief Send a data buffer to the controller.
 *
 * Drives the data/command line high before the transfer.
 *
 * @param data Buffer to send.
 * @param length Number of bytes.
 * @return 0 on success, -1 on failure.
 */
static int st7789_send_data(const uint8_t *data, size_t length)
{
  if (gpio_write(panel_config.pin_dc, true) != 0) {
    return -1;
  }
  return spi_write(data, length);
}

/**
 * @brief Send a single data byte to the controller.
 *
 * @param value Byte to send.
 * @return 0 on success, -1 on failure.
 */
static int st7789_send_u8(uint8_t value)
{
  return st7789_send_data(&value, 1);
}

/**
 * @brief Run the panel hardware reset sequence through the reset GPIO.
 *
 * @return 0 on success, -1 on failure.
 */
static int st7789_hardware_reset(void)
{
  if (gpio_write(panel_config.pin_rst, true) != 0) {
    return -1;
  }
  st7789_delay_ms(50);

  if (gpio_write(panel_config.pin_rst, false) != 0) {
    return -1;
  }
  st7789_delay_ms(50);

  if (gpio_write(panel_config.pin_rst, true) != 0) {
    return -1;
  }
  st7789_delay_ms(120);
  return 0;
}

/**
 * @brief Check whether a rectangle lies entirely inside the panel.
 *
 * Uses unsigned int arithmetic so the edge sums cannot wrap.
 *
 * @param x Left edge.
 * @param y Top edge.
 * @param width Rectangle width.
 * @param height Rectangle height.
 * @return true when the rectangle is valid.
 */
static bool st7789_rect_is_valid(uint16_t x, uint16_t y, uint16_t width,
                                 uint16_t height)
{
  if (panel_config.width == 0 || panel_config.height == 0) {
    return false;
  }
  if ((unsigned int) x + width > panel_config.width) {
    return false;
  }
  if ((unsigned int) y + height > panel_config.height) {
    return false;
  }
  return true;
}

/**
 * @brief Open a RAM write for a rectangle.
 *
 * Programs the address window, issues RAMWR and leaves the data/command line
 * high so the caller can stream pixels directly.
 *
 * @param x Left edge.
 * @param y Top edge.
 * @param width Rectangle width.
 * @param height Rectangle height.
 * @return 0 on success, -1 on failure.
 */
static int st7789_begin_write(uint16_t x, uint16_t y, uint16_t width,
                              uint16_t height)
{
  uint16_t x1 = (uint16_t) (x + width - 1u);
  uint16_t y1 = (uint16_t) (y + height - 1u);

  if (st7789_set_window(x, y, x1, y1) != 0) {
    return -1;
  }
  if (st7789_send_command(ST7789_CMD_RAMWR) != 0) {
    return -1;
  }
  return gpio_write(panel_config.pin_dc, true);
}

/**
 * @brief Run the full panel initialization sequence.
 *
 * Sets rotation, RGB565 color format and the full-screen address window,
 * optionally enables inversion, then turns the display on.
 *
 * @return 0 on success, -1 on failure.
 */
static int st7789_run_init_sequence(void)
{
  static const uint8_t madctl_by_rotation[4] =
      { 0x00u, 0x60u, 0xC0u, 0xA0u };
  uint8_t madctl = madctl_by_rotation[panel_config.rotation];

  if (st7789_hardware_reset() != 0) {
    return -1;
  }

  if (st7789_send_command(ST7789_CMD_SWRESET) != 0) {
    return -1;
  }
  st7789_delay_ms(150);

  if (st7789_send_command(ST7789_CMD_SLPOUT) != 0) {
    return -1;
  }
  st7789_delay_ms(120);

  if (st7789_send_command(ST7789_CMD_MADCTL) != 0
      || st7789_send_u8(madctl) != 0) {
    return -1;
  }
  if (st7789_send_command(ST7789_CMD_COLMOD) != 0 ||
      st7789_send_u8(ST7789_COLMOD_RGB565) != 0) {
    return -1;
  }
  if (st7789_set_window(0, 0, (uint16_t) (panel_config.width - 1u),
                        (uint16_t) (panel_config.height - 1u)) != 0) {
    return -1;
  }
  if (panel_config.invert && st7789_send_command(ST7789_CMD_INVON) != 0) {
    return -1;
  }
  if (st7789_send_command(ST7789_CMD_NORON) != 0) {
    return -1;
  }
  st7789_delay_ms(10);

  if (st7789_send_command(ST7789_CMD_DISPON) != 0) {
    return -1;
  }
  st7789_delay_ms(100);
  return 0;
}

/**
 * @brief Open the bus, reset the panel and run the initialization sequence.
 *
 * @param config Panel and wiring configuration.
 * @return 0 on success, -1 on failure with errno set.
 */
int st7789_init(const st7789_config_t *config)
{
  if (config == NULL || config->spi_device == NULL || config->width == 0 ||
      config->height == 0 || config->rotation > 3u) {
    errno = EINVAL;
    return -1;
  }
  if (panel_ready) {
    errno = EBUSY;
    return -1;
  }

  panel_config = *config;

  if (spi_open
      (panel_config.spi_device, panel_config.spi_speed_hz,
       panel_config.spi_mode) != 0) {
    return -1;
  }
  if (gpio_init() != 0) {
    st7789_deinit();
    return -1;
  }
  if (gpio_set_output(panel_config.pin_dc) != 0 ||
      gpio_set_output(panel_config.pin_rst) != 0) {
    st7789_deinit();
    return -1;
  }
  if (st7789_run_init_sequence() != 0) {
    st7789_deinit();
    return -1;
  }

  panel_ready = true;
  return 0;
}

/**
 * @brief Release the SPI bus and GPIO mapping.
 */
void st7789_deinit(void)
{
  spi_close();
  gpio_deinit();
  memset(&panel_config, 0, sizeof(panel_config));
  panel_ready = false;
}

/**
 * @brief Program the controller address window.
 *
 * @param x0 Left edge, inclusive.
 * @param y0 Top edge, inclusive.
 * @param x1 Right edge, inclusive.
 * @param y1 Bottom edge, inclusive.
 * @return 0 on success, -1 on failure with errno set.
 */
int st7789_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
  uint8_t columns[4];
  uint8_t rows[4];
  unsigned int xs;
  unsigned int xe;
  unsigned int ys;
  unsigned int ye;

  if (panel_config.width == 0 || panel_config.height == 0) {
    errno = ENODEV;
    return -1;
  }
  if (x0 > x1 || y0 > y1 || x1 >= panel_config.width
      || y1 >= panel_config.height) {
    errno = EINVAL;
    return -1;
  }

  xs = (unsigned int) panel_config.x_offset + x0;
  xe = (unsigned int) panel_config.x_offset + x1;
  ys = (unsigned int) panel_config.y_offset + y0;
  ye = (unsigned int) panel_config.y_offset + y1;
  if (xs > UINT16_MAX || xe > UINT16_MAX || ys > UINT16_MAX
      || ye > UINT16_MAX) {
    errno = EOVERFLOW;
    return -1;
  }

  columns[0] = (uint8_t) (xs >> 8);
  columns[1] = (uint8_t) (xs & 0xFFu);
  columns[2] = (uint8_t) (xe >> 8);
  columns[3] = (uint8_t) (xe & 0xFFu);

  rows[0] = (uint8_t) (ys >> 8);
  rows[1] = (uint8_t) (ys & 0xFFu);
  rows[2] = (uint8_t) (ye >> 8);
  rows[3] = (uint8_t) (ye & 0xFFu);

  if (st7789_send_command(ST7789_CMD_CASET) != 0 ||
      st7789_send_data(columns, sizeof(columns)) != 0) {
    return -1;
  }
  if (st7789_send_command(ST7789_CMD_RASET) != 0
      || st7789_send_data(rows, sizeof(rows)) != 0) {
    return -1;
  }
  return 0;
}

/**
 * @brief Fill the whole visible area with one RGB565 color.
 *
 * @param color RGB565 color value.
 * @return 0 on success, -1 on failure with errno set.
 */
int st7789_fill(uint16_t color)
{
  if (panel_config.width == 0 || panel_config.height == 0) {
    errno = ENODEV;
    return -1;
  }
  return st7789_fill_rect(0, 0, panel_config.width, panel_config.height,
                          color);
}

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
                     uint16_t height, uint16_t color)
{
  uint8_t chunk[ST7789_CHUNK_PIXELS * 2u];
  size_t remaining;
  size_t pixels;
  uint8_t high;
  uint8_t low;

  if (width == 0 || height == 0) {
    return 0;
  }
  if (!st7789_rect_is_valid(x, y, width, height)) {
    errno = EINVAL;
    return -1;
  }
  if (st7789_begin_write(x, y, width, height) != 0) {
    return -1;
  }

  high = (uint8_t) (color >> 8);
  low = (uint8_t) (color & 0xFFu);
  remaining = (size_t) width *height;

  while (remaining > 0) {
    pixels =
        remaining > ST7789_CHUNK_PIXELS ? ST7789_CHUNK_PIXELS : remaining;
    for (size_t index = 0; index < pixels; index++) {
      chunk[2u * index] = high;
      chunk[2u * index + 1u] = low;
    }
    if (spi_write(chunk, pixels * 2u) != 0) {
      return -1;
    }
    remaining -= pixels;
  }
  return 0;
}

/**
 * @brief Draw an RGB565 bitmap into a rectangle.
 *
 * Pixels are streamed as raw bytes in chunks. The buffer must already be in
 * panel byte order (big-endian RGB565), which matches LVGL's
 * LV_COLOR_FORMAT_RGB565_SWAPPED format.
 *
 * @param x Left edge.
 * @param y Top edge.
 * @param width Bitmap width in pixels.
 * @param height Bitmap height in pixels.
 * @param pixels Source bitmap, row-major, RGB565 in panel byte order.
 * @return 0 on success, -1 on failure with errno set.
 */
int st7789_draw_bitmap(uint16_t x, uint16_t y, uint16_t width,
                       uint16_t height, const uint16_t *pixels)
{
  const uint8_t *bytes = (const uint8_t *)pixels;
  size_t remaining;

  if (pixels == NULL || width == 0 || height == 0) {
    errno = EINVAL;
    return -1;
  }
  if (!st7789_rect_is_valid(x, y, width, height)) {
    errno = EINVAL;
    return -1;
  }
  if (st7789_begin_write(x, y, width, height) != 0) {
    return -1;
  }

  remaining = (size_t)width * (size_t)height * 2u;
  while (remaining > 0) {
    size_t count = remaining > (ST7789_CHUNK_PIXELS * 2u)
                       ? (ST7789_CHUNK_PIXELS * 2u)
                       : remaining;

    if (spi_write(bytes, count) != 0) {
      return -1;
    }
    bytes += count;
    remaining -= count;
  }
  return 0;
}

/**
 * @brief Send a single display control command with no data.
 *
 * @param command Command opcode.
 * @return 0 on success, -1 on failure.
 */
static int st7789_send_control(uint8_t command)
{
  if (gpio_write(panel_config.pin_dc, false) != 0) {
    return -1;
  }
  return spi_write(&command, 1);
}

/**
 * @brief Turn the display off (blank). Panel RAM is retained.
 *
 * Uses the DISPOFF command. Requires the panel to be initialized.
 *
 * @return 0 on success, -1 on failure with errno set.
 */
int st7789_display_off(void)
{
  if (!panel_ready) {
    errno = ENODEV;
    return -1;
  }
  return st7789_send_control(ST7789_CMD_DISPOFF);
}

/**
 * @brief Turn the display on.
 *
 * Uses the DISPON command. Requires the panel to be initialized.
 *
 * @return 0 on success, -1 on failure with errno set.
 */
int st7789_display_on(void)
{
  if (!panel_ready) {
    errno = ENODEV;
    return -1;
  }
  return st7789_send_control(ST7789_CMD_DISPON);
}

/**
 * @brief Enter sleep mode (SLPIN).
 *
 * The display controller oscillator stops and panel power drops to a minimum.
 * Requires the panel to be initialized. A subsequent wake-up must use
 * st7789_display_on() or st7789_sleep_out().
 *
 * @return 0 on success, -1 on failure with errno set.
 */
int st7789_sleep_in(void)
{
  if (!panel_ready) {
    errno = ENODEV;
    return -1;
  }
  if (st7789_send_control(ST7789_CMD_SLPIN) != 0) {
    return -1;
  }
  st7789_delay_ms(10);
  return 0;
}

/**
 * @brief Exit sleep mode (SLPOUT).
 *
 * Requires the panel to be initialized. Waits for the oscillator to stabilize
 * before returning.
 *
 * @return 0 on success, -1 on failure with errno set.
 */
int st7789_sleep_out(void)
{
  if (!panel_ready) {
    errno = ENODEV;
    return -1;
  }
  if (st7789_send_control(ST7789_CMD_SLPOUT) != 0) {
    return -1;
  }
  st7789_delay_ms(120);
  return 0;
}

/**
 * @brief Convenience: turn the whole display on or off.
 *
 * Uses DISPON / DISPOFF. The panel keeps its frame buffer contents, so this
 * is suitable for short idle blanking.
 *
 * @param on true to turn on, false to blank.
 * @return 0 on success, -1 on failure with errno set.
 */
int st7789_display_set_power(bool on)
{
  if (on) {
    return st7789_display_on();
  }
  return st7789_display_off();
}

/**
 * @brief Convenience: put the panel to sleep or wake it.
 *
 * Uses SLPIN / SLPOUT. This is the deepest software-controlled power state
 * and requires a wake-up delay after SLPOUT.
 *
 * @param sleep true to sleep, false to wake.
 * @return 0 on success, -1 on failure with errno set.
 */
int st7789_display_set_sleep(bool sleep)
{
  if (sleep) {
    return st7789_sleep_in();
  }
  return st7789_sleep_out();
}
