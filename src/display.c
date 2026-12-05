/**
 * @file display.c
 * @brief Board-level display facade built on the ST7789 driver.
 */

#define _DEFAULT_SOURCE

#include "sysdisp/display.h"

#include "sysdisp/board.h"
#include "sysdisp/gpio.h"
#include "sysdisp/log.h"
#include "sysdisp/st7789.h"

#include <pthread.h>
#include <unistd.h>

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

/** @brief Backlight brightness in percent (0 = off, 100 = full). */
static volatile uint8_t g_backlight_brightness = 100u;

/** @brief True when the backlight PWM thread is running. */
static volatile bool g_pwm_running = false;

/** @brief Handle of the backlight PWM thread. */
static pthread_t g_pwm_thread;

/** @brief PWM period in microseconds (100 Hz = 10 ms). */
#define BACKLIGHT_PWM_PERIOD_US 10000u

/**
 * @brief Backlight software PWM thread.
 *
 * Toggles the backlight GPIO at 100 Hz with a duty cycle matching
 * g_backlight_brightness. Runs until g_pwm_running becomes false.
 *
 * @param arg Unused.
 * @return NULL.
 */
static void *backlight_pwm_thread(void *arg)
{
  (void) arg;

  while (g_pwm_running) {
    uint8_t brightness = g_backlight_brightness;

    if (brightness == 0u) {
      gpio_write(BOARD_PIN_BACKLIGHT, (bool) !BOARD_BACKLIGHT_ACTIVE_HIGH);
      usleep(BACKLIGHT_PWM_PERIOD_US);
    } else if (brightness == 100u) {
      gpio_write(BOARD_PIN_BACKLIGHT, BOARD_BACKLIGHT_ACTIVE_HIGH);
      usleep(BACKLIGHT_PWM_PERIOD_US);
    } else {
      /* On phase. */
      gpio_write(BOARD_PIN_BACKLIGHT, BOARD_BACKLIGHT_ACTIVE_HIGH);
      usleep((useconds_t)
             (BACKLIGHT_PWM_PERIOD_US * (uint32_t) brightness / 100u));

      /* Off phase. */
      gpio_write(BOARD_PIN_BACKLIGHT, (bool) !BOARD_BACKLIGHT_ACTIVE_HIGH);
      usleep((useconds_t)
             (BACKLIGHT_PWM_PERIOD_US * (uint32_t) (100u - brightness) /
              100u));
    }
  }

  /* Leave the backlight off when the thread stops. */
  if (BOARD_PIN_BACKLIGHT != 0u) {
    (void) gpio_write(BOARD_PIN_BACKLIGHT,
                      (bool) !BOARD_BACKLIGHT_ACTIVE_HIGH);
  }
  return NULL;
}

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

  /* Configure the backlight GPIO as an output and turn it on by default. */
  if (BOARD_PIN_BACKLIGHT != 0u) {
    if (gpio_set_output(BOARD_PIN_BACKLIGHT) != 0) {
      SD_LOGE("cannot configure backlight GPIO %u", BOARD_PIN_BACKLIGHT);
      st7789_deinit();
      return -1;
    }
    if (display_backlight_set(true) != 0) {
      SD_LOGW("cannot set backlight GPIO %u", BOARD_PIN_BACKLIGHT);
    } else {
      SD_LOGI("backlight GPIO %u configured (active %s)",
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
  /* Stop the backlight PWM thread first. */
  if (g_pwm_running) {
    g_pwm_running = false;
    (void) pthread_join(g_pwm_thread, NULL);
  }

  /* Turn the backlight off directly (PWM thread already left it off). */
  if (BOARD_PIN_BACKLIGHT != 0u) {
    (void) gpio_write(BOARD_PIN_BACKLIGHT,
                      (bool) !BOARD_BACKLIGHT_ACTIVE_HIGH);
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
 * Uses software PWM on BOARD_PIN_BACKLIGHT at 100 Hz. The duty cycle
 * matches the requested percent. Requires BOARD_PIN_BACKLIGHT wired to the
 * panel BLK pin. If no backlight GPIO is configured, this function succeeds
 * but does nothing.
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

  g_backlight_brightness = percent;

  /* Start the PWM thread on first use. */
  if (!g_pwm_running) {
    g_pwm_running = true;
    if (pthread_create(&g_pwm_thread, NULL, backlight_pwm_thread, NULL)
        != 0) {
      g_pwm_running = false;
      SD_LOGE("cannot start backlight PWM thread");
      return -1;
    }
  }

  return 0;
}
