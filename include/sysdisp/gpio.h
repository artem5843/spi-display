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
 * Hardware PWM (BCM2835 PWM1 channel, GPIO 13 / board pin 33)
 *============================================================================*/

/** @brief PWM peripheral base address on BCM2835 (Raspberry Pi B+). */
#define PWM_BASE 0x2020C000u

/** @brief Size of the PWM register block. */
#define PWM_REGISTER_BLOCK_SIZE 4096u

/** @brief PWM control register offset. */
#define PWM_CTL 0x00u
/** @brief PWM range 2 register offset (channel 1). */
#define PWM_RNG2 0x1Cu
/** @brief PWM data 2 register offset (channel 1). */
#define PWM_DAT2 0x20u

/** @brief PWM_CTL: Channel 1 enable. */
#define PWM_CH1_ENABLE 0x01u
/** @brief PWM_CTL: Channel 1 mark:space mode (bit 5). */
#define PWM_CH1_MODE_MS 0x20u

/**
 * @brief Initialize hardware PWM on a pin.
 *
 * Configures the pin for ALT5 (PWM1 on GPIO 13) and starts the PWM channel
 * with a range of 100, so duty cycle can be set in percent (0-100).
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
