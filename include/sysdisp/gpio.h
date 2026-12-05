/**
 * @file gpio.h
 * @brief Minimal GPIO access for BCM283x and BCM271x Raspberry Pi boards.
 */

#ifndef SYSDISP_GPIO_H
#define SYSDISP_GPIO_H

#include <stdbool.h>
#include <stddef.h>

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

#endif
