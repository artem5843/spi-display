/**
 * @file spi.h
 * @brief Thin wrapper around the Linux spidev interface.
 */

#ifndef SYSDISP_SPI_H
#define SYSDISP_SPI_H

#include <stddef.h>
#include <stdint.h>

/**
 * @brief Open and configure an SPI device.
 *
 * Opens the device, requests the given mode and clock speed, then reads the
 * settings back to log what the kernel actually applied. A failure to apply
 * mode or speed is logged as a warning, but the device is still usable.
 *
 * @param device Path to the spidev node, for example "/dev/spidev0.0".
 * @param speed_hz Requested SPI clock in hertz.
 * @param mode SPI mode, 0 to 3.
 * @return 0 on success, -1 on failure with errno set.
 */
int spi_open(const char *device, uint32_t speed_hz, uint8_t mode);

/**
 * @brief Close the SPI device.
 *
 * Safe to call when no device is open.
 */
void spi_close(void);

/**
 * @brief Write a buffer to the SPI bus.
 *
 * The transfer is synchronous and uses the speed negotiated by spi_open().
 *
 * @param data Buffer to transmit.
 * @param length Number of bytes to transmit.
 * @return 0 on success, -1 on failure with errno set.
 */
int spi_write(const uint8_t * data, size_t length);

#endif
