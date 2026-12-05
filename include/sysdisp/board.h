/**
 * @file board.h
 * @brief Board-specific defaults for the display wiring.
 *
 * Every value can be overridden at build time with -D, for example:
 * make EXTRA_CPPFLAGS="-DBOARD_PIN_DC=22 -DBOARD_PIN_RST=27"
 */

#ifndef SYSDISP_BOARD_H
#define SYSDISP_BOARD_H

#include <stdbool.h>

/** @brief SPI device connected to the panel. */
#ifndef BOARD_SPI_DEVICE
#define BOARD_SPI_DEVICE "/dev/spidev0.0"
#endif

/** @brief SPI clock in hertz. Lower this if long wires cause corruption. */
#ifndef BOARD_SPI_SPEED_HZ
#define BOARD_SPI_SPEED_HZ 40000000u
#endif

/** @brief SPI mode. ST7789 panels commonly use mode 3. */
#ifndef BOARD_SPI_MODE
#define BOARD_SPI_MODE 3u
#endif

/** @brief GPIO connected to the panel data/command pin. */
#ifndef BOARD_PIN_DC
#define BOARD_PIN_DC 25u
#endif

/** @brief GPIO connected to the panel reset pin. */
#ifndef BOARD_PIN_RST
#define BOARD_PIN_RST 24u
#endif

/** @brief Visible panel width in pixels. */
#ifndef BOARD_DISPLAY_WIDTH
#define BOARD_DISPLAY_WIDTH 240u
#endif

/** @brief Visible panel height in pixels. */
#ifndef BOARD_DISPLAY_HEIGHT
#define BOARD_DISPLAY_HEIGHT 240u
#endif

/** @brief Horizontal offset inside controller RAM. */
#ifndef BOARD_DISPLAY_X_OFFSET
#define BOARD_DISPLAY_X_OFFSET 0u
#endif

/** @brief Vertical offset inside controller RAM. */
#ifndef BOARD_DISPLAY_Y_OFFSET
#define BOARD_DISPLAY_Y_OFFSET 0u
#endif

/** @brief Display rotation from 0 to 3. */
#ifndef BOARD_DISPLAY_ROTATION
#define BOARD_DISPLAY_ROTATION 0u
#endif

/** @brief Send INVON during panel initialization. */
#ifndef BOARD_DISPLAY_INVERT
#define BOARD_DISPLAY_INVERT true
#endif

/** @brief GPIO connected to the panel backlight.
 *
 * Wire the panel BLK pin to this GPIO instead of 3.3 V to control the
 * backlight from software. Default is GPIO 13 (board pin 33), which is PWM1-
 * capable on the Pi B+ and uses hardware PWM (zero CPU load for dimming).
 * Leave the default and wire BLK to 3.3 V if you do not want software
 * backlight control.
 */
#ifndef BOARD_PIN_BACKLIGHT
#define BOARD_PIN_BACKLIGHT 13u
#endif

/** @brief Backlight active level.
 *
 * true: backlight on when GPIO is high. false: backlight on when GPIO is low.
 */
#ifndef BOARD_BACKLIGHT_ACTIVE_HIGH
#define BOARD_BACKLIGHT_ACTIVE_HIGH true
#endif

#endif
