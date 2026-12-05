/**
 * @file spi.c
 * @brief Linux spidev wrapper used by the ST7789 driver.
 */

#include "sysdisp/spi.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <linux/spi/spidev.h>

#include "sysdisp/log.h"

/**
 * @brief Open SPI device descriptor, or -1 when the bus is not open.
 */
static int spi_descriptor = -1;

/**
 * @brief Clock rate in hertz used for every transfer.
 */
static uint32_t spi_clock_hz;

/**
 * @brief Open and configure an SPI device.
 *
 * @param device Path to the spidev node.
 * @param speed_hz Requested SPI clock in hertz.
 * @param mode SPI mode from 0 to 3.
 * @return 0 on success, -1 on failure with errno set.
 */
int spi_open(const char *device, uint32_t speed_hz, uint8_t mode)
{
  uint32_t actual_speed = 0;
  uint8_t actual_mode = 0;
  int descriptor;

  if (device == NULL) {
    errno = EINVAL;
    return -1;
  }
  if (spi_descriptor >= 0) {
    errno = EBUSY;
    return -1;
  }

  descriptor = open(device, O_RDWR);
  if (descriptor < 0) {
    SD_LOGE("cannot open %s: %s", device, strerror(errno));
    SD_LOGE("hint: enable SPI with dtparam=spi=on and check /dev/spidev*");
    return -1;
  }

  if (ioctl(descriptor, SPI_IOC_WR_MODE, &mode) < 0) {
    SD_LOGW("cannot set SPI mode %u: %s", (unsigned int) mode,
            strerror(errno));
  }
  if (ioctl(descriptor, SPI_IOC_WR_MAX_SPEED_HZ, &speed_hz) < 0) {
    SD_LOGW("cannot set SPI speed %u Hz: %s", (unsigned int) speed_hz,
            strerror(errno));
  }

  if (ioctl(descriptor, SPI_IOC_RD_MODE, &actual_mode) == 0 &&
      ioctl(descriptor, SPI_IOC_RD_MAX_SPEED_HZ, &actual_speed) == 0) {
    SD_LOGI("SPI %s: mode %u, speed %u Hz", device,
            (unsigned int) actual_mode, (unsigned int) actual_speed);
  }

  spi_descriptor = descriptor;
  spi_clock_hz = actual_speed != 0 ? actual_speed : speed_hz;
  return 0;
}

/**
 * @brief Close the SPI device.
 */
void spi_close(void)
{
  if (spi_descriptor >= 0) {
    close(spi_descriptor);
    spi_descriptor = -1;
  }
}

/**
 * @brief Write a buffer to the SPI bus.
 *
 * @param data Buffer to transmit.
 * @param length Number of bytes to transmit.
 * @return 0 on success, -1 on failure with errno set.
 */
int spi_write(const uint8_t *data, size_t length)
{
  struct spi_ioc_transfer transfer;
  int result;

  if (spi_descriptor < 0) {
    errno = EBADF;
    return -1;
  }
  if (data == NULL && length > 0) {
    errno = EINVAL;
    return -1;
  }
  if (length == 0) {
    return 0;
  }
  if (length > UINT32_MAX) {
    errno = EINVAL;
    return -1;
  }

  memset(&transfer, 0, sizeof(transfer));
  transfer.tx_buf = (uintptr_t) data;
  transfer.len = (uint32_t) length;
  transfer.speed_hz = spi_clock_hz;
  transfer.bits_per_word = 8;
  transfer.cs_change = 0;
  transfer.delay_usecs = 0;

  result = ioctl(spi_descriptor, SPI_IOC_MESSAGE(1), &transfer);
  if (result < 0) {
    SD_LOGE("SPI write failed: %s", strerror(errno));
    return -1;
  }
  return 0;
}
