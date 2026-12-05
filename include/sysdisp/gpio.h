/**
 * @file gpio.h
 * @brief Minimal GPIO access for BCM283x and BCM271x Raspberry Pi boards.
 */

#ifndef SYSDISP_GPIO_H
#define SYSDISP_GPIO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Size of the GPIO register block mapped from /dev/gpiomem. */
#define GPIO_REGISTER_BLOCK_SIZE 4096u

/** @brief Highest valid GPIO number on the Raspberry Pi GPIO controller. */
#define GPIO_MAX_PIN 53u

/**
 * @brief Map the GPIO peripheral into the process address space.
 *
 * Opens /dev/gpiomem and maps one register block. This must be called before
 * any other gpio function. Calling it more than once is harmless.
 *
 * @return 0 on success, -1 on failure with errno set.
 */
int gpio_init(void);

/**
 * @brief Unmap the GPIO peripheral.
 *
 * Safe to call when the peripheral is not mapped.
 */
void gpio_deinit(void);

/**
 * @brief Configure a GPIO pin as a push-pull output.
 *
 * The function updates only the three function-select bits belonging to the
 * requested pin and leaves all other pins untouched.
 *
 * @param pin GPIO number, 0 to GPIO_MAX_PIN.
 * @return 0 on success, -1 on failure with errno set.
 */
int gpio_set_output(unsigned int pin);

/**
 * @brief Drive a GPIO pin high or low.
 *
 * The pin should already be configured as an output with gpio_set_output().
 *
 * @param pin GPIO number, 0 to GPIO_MAX_PIN.
 * @param level true for high, false for low.
 * @return 0 on success, -1 on failure with errno set.
 */
int gpio_write(unsigned int pin, bool level);

/*============================================================================
 * Hardware PWM (BCM2835 PWM1 channel 2, GPIO 13 / board pin 33)
 *============================================================================*/

/** @brief PWM peripheral base address.
 *
 * Pi 1/Zero/Zero W (BCM2835): 0x2020C000
 * Pi 2/3 (BCM2836/BCM2837):   0x3F20C000
 * Pi 4 (BCM2711):             0xFE20C000
 *
 * Check /proc/iomem on your Pi for the correct address.
 */
#ifndef BOARD_PWM_BASE
#define BOARD_PWM_BASE 0x2020C000u
#endif

/** @brief PWM peripheral base address (alias of BOARD_PWM_BASE). */
#define PWM_BASE BOARD_PWM_BASE

/** @brief PWM register block size. */
#define PWM_REGISTER_BLOCK_SIZE 4096u

/** @brief PWM control register offset. */
#define PWM_CTL 0x00u
/** @brief PWM range 1 register offset (channel 1). */
#define PWM_RNG1 0x10u
/** @brief PWM data 1 register offset (channel 1). */
#define PWM_DAT1 0x14u
/** @brief PWM range 2 register offset (channel 2, GPIO 13 / board pin 33). */
#define PWM_RNG2 0x20u
/** @brief PWM data 2 register offset (channel 2, GPIO 13 / board pin 33). */
#define PWM_DAT2 0x24u

/** @brief PWM_CTL bit 8: Channel 2 enable. */
#define PWM_PWEN2 (1u << 8)
/** @brief PWM_CTL bit 9: Channel 2 mode (0 = PWM mode, 1 = mark:space mode). */
#define PWM_MODE2 (1u << 9)
/** @brief PWM_CTL bit 11: Channel 2 silence bit. */
#define PWM_SBIT2 (1u << 11)
/** @brief PWM_CTL bit 12: Channel 2 polarity. */
#define PWM_POLA2 (1u << 12)
/** @brief PWM_CTL bit 15: Channel 2 mark:space enable. */
#define PWM_MSEN2 (1u << 15)
/** @brief PWM_CTL value to enable channel 2 in mark:space mode. */
#define PWM_CTL_CH2_ENABLE_MS (PWM_PWEN2 | PWM_MSEN2)

/** @brief PWM clock manager (CM) base address.
 *
 * The CM peripheral controls the PWM clock. Pi 1/Zero/Zero W (BCM2835):
 * 0x20101000. Check /proc/iomem on your Pi for the correct address.
 */
#define CM_BASE 0x20101000u

/** @brief CM_PWMCTL register offset. Controls the PWM clock (enable, source, busy flag). */
#define CM_PWMCTL 0xA0u
/** @brief CM_PWMDIV register offset. Sets the PWM clock divisor (integer + fractional). */
#define CM_PWMDIV 0xA4u

/** @brief CM register password for write access (bits 31:24). */
#define CM_PASSWORD (0x5Au << 24)

/**
 * @brief Initialize hardware PWM on a pin.
 *
 * Configures the pin for ALT0 (PWM1 on GPIO 13), enables the PWM clock via
 * the clock manager, and starts PWM channel 2 with a range of 100, so duty
 * cycle can be set in percent (0-100).
 *
 * Accesses PWM and clock manager registers directly via /dev/mem — no kernel
 * device tree overlay required. Requires root privileges (same as
 * /dev/spidev and /dev/gpiomem).
 *
 * @param pin GPIO number (only 13 is supported).
 * @return 0 on success, -1 on failure with errno set.
 */
int gpio_pwm_init(unsigned int pin);

/**
 * @brief Set the hardware PWM duty cycle.
 *
 * @param pin GPIO number.
 * @param percent Duty cycle in percent, 0 (off) to 100 (full).
 * @return 0 on success, -1 on failure with errno set.
 */
int gpio_pwm_set(unsigned int pin, uint8_t percent);

/**
 * @brief Release hardware PWM resources.
 */
void gpio_pwm_deinit(void);

#endif
