/**
 * @file display.c
 * @brief Board-level display facade built on the ST7789 driver.
 *
 * Backlight brightness uses hardware PWM (PWM1 channel on GPIO 13 /
 * board pin 33) via gpio_pwm_set(). Zero CPU load for dimming.
 */

#include "sysdisp/display.h"

#include "sysdisp/board.h"
#include "sysdisp/gpio.h"
#include "sysdisp/log.h"
#include "sysdisp/st7789.h"

/**
 * @brief Panel configuration derived from the board defaults.
 */
static const st7789_config_t display_config = {
  .spi_device = BOARD_SPI_DEVICE,
  .spi_speed_hz = BOARD_SPI_SPEED_HZ,
  .spi_mode = BOARD_SPI_MODE,
  .pin_dc = BOARD_PIN_DC,
  .pin_rst = BOARD_PIN_RST,
  .width = BOARD_DISPLAY_WIDTH,
  .height = BOARD_DISPLAY_HEIGHT,
  .x_offset = BOARD_DISPLAY_X_OFFSET,
  .y_offset = BOARD_DISPLAY_Y_OFFSET,
  .rotation = BOARD_DISPLAY_ROTATION,
  .invert = BOARD_DISPLAY_INVERT,
};

/**
 * @brief Initialize the display described by board.h.
 *
 * @return 0 on success, -1 on failure.
 */
int display_init(void)
{
  SD_LOGI("initializing ST7789 %ux%u on %s",
          (unsigned int) BOARD_DISPLAY_WIDTH,
          (unsigned int) BOARD_DISPLAY_HEIGHT, BOARD_SPI_DEVICE);

  if (st7789_init(&display_config) != 0) {
    SD_LOGE("display initialization failed");
    return -1;
  }

  /* Configure the backlight GPIO for hardware PWM and turn it on by default. */
  if (BOARD_PIN_BACKLIGHT != 0u) {
    if (gpio_pwm_init(BOARD_PIN_BACKLIGHT) != 0) {
      SD_LOGE("cannot initialize backlight PWM on GPIO %u",
              BOARD_PIN_BACKLIGHT);
      st7789_deinit();
      return -1;
    }
    if (display_backlight_set(true) != 0) {
      SD_LOGW("cannot set backlight brightness on GPIO %u",
              BOARD_PIN_BACKLIGHT);
    } else {
      SD_LOGI("backlight hardware PWM on GPIO %u (active %s)",
              BOARD_PIN_BACKLIGHT,
              BOARD_BACKLIGHT_ACTIVE_HIGH ? "high" : "low");
    }
  }

  return 0;
}

/**
 * @brief Release display resources.
 */
void display_shutdown(void)
{
  /* Turn the backlight off via hardware PWM. */
  if (BOARD_PIN_BACKLIGHT != 0u) {
    (void) gpio_pwm_set(BOARD_PIN_BACKLIGHT, 0u);
  }

  st7789_deinit();
}

/**
 * @brief Get the display width in pixels.
 *
 * @return Width configured in board.h.
 */
uint16_t display_width(void)
{
  return BOARD_DISPLAY_WIDTH;
}

/**
 * @brief Get the display height in pixels.
 *
 * @return Height configured in board.h.
 */
uint16_t display_height(void)
{
  return BOARD_DISPLAY_HEIGHT;
}

/**
 * @brief Clear the whole display to one RGB565 color.
 *
 * @param rgb565 Color value.
 * @return 0 on success, -1 on failure.
 */
int display_clear(uint16_t rgb565)
{
  return st7789_fill(rgb565);
}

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
                      uint16_t height, uint16_t rgb565)
{
  return st7789_fill_rect(x, y, width, height, rgb565);
}

/**
 * @brief Present a native-endian RGB565 bitmap at the given position.
 *
 * @param x Left edge.
 * @param y Top edge.
 * @param width Bitmap width in pixels.
 * @param height Bitmap height in pixels.
 * @param rgb565 Source bitmap, row-major, native-endian RGB565.
 * @return 0 on success, -1 on failure.
 */
int display_present(uint16_t x, uint16_t y, uint16_t width,
                    uint16_t height, const uint16_t *rgb565)
{
  return st7789_draw_bitmap(x, y, width, height, rgb565);
}

/**
 * @brief Put the display to sleep (SLPIN).
 *
 * @return 0 on success, -1 on failure.
 */
int display_sleep(void)
{
  return st7789_sleep_in();
}

/**
 * @brief Wake the display from sleep (SLPOUT + DISPON).
 *
 * @return 0 on success, -1 on failure.
 */
int display_wake(void)
{
  int result;

  result = st7789_sleep_out();
  if (result != 0) {
    return result;
  }
  return st7789_display_on();
}

/**
 * @brief Blank or un-blank the display without sleeping.
 *
 * @param on true to show, false to blank.
 * @return 0 on success, -1 on failure.
 */
int display_set_power(bool on)
{
  return st7789_display_set_power(on);
}

/**
 * @brief Set the backlight on or off.
 *
 * Requires BOARD_PIN_BACKLIGHT wired to the panel BLK pin. If no backlight
 * GPIO is configured, this function succeeds but does nothing.
 *
 * @param on true to enable backlight, false to disable.
 * @return 0 on success, -1 on failure.
 */
int display_backlight_set(bool on)
{
  return display_backlight_set_brightness(on ? 100u : 0u);
}

/**
 * @brief Set the backlight brightness (0 = off, 100 = full).
 *
 * Uses hardware PWM on BOARD_PIN_BACKLIGHT via gpio_pwm_set(). Zero CPU
 * load for dimming. Requires BOARD_PIN_BACKLIGHT wired to the panel BLK pin.
 * If no backlight GPIO is configured, this function succeeds but does nothing.
 *
 * @param percent Brightness in percent, 0 to 100.
 * @return 0 on success, -1 on failure.
 */
int display_backlight_set_brightness(uint8_t percent)
{
  if (BOARD_PIN_BACKLIGHT == 0u) {
    /* No backlight GPIO configured; nothing to do. */
    return 0;
  }

  return gpio_pwm_set(BOARD_PIN_BACKLIGHT, percent);
}
