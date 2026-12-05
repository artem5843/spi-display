/**
 * @file gpio.c
 * @brief Register-level GPIO access for BCM283x and BCM271x Raspberry Pi boards.
 */

#include "sysdisp/gpio.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "sysdisp/log.h"

/**
 * @brief Index of the GPFSEL register that controls a pin.
 *
 * Each GPFSEL register holds ten pins, three bits each.
 */
#define GPIO_FSEL_REGISTER(pin) ((pin) / 10u)

/**
 * @brief Index of the GPSET register for a pin.
 *
 * GPSET0 starts at register index 7 and GPSET1 follows it.
 */
#define GPIO_SET_REGISTER(pin) (7u + (pin) / 32u)

/**
 * @brief Index of the GPCLR register for a pin.
 *
 * GPCLR0 starts at register index 10 and GPCLR1 follows it.
 */
#define GPIO_CLEAR_REGISTER(pin) (10u + (pin) / 32u)

/**
 * @brief Bit mask of a pin inside its 32-bit set or clear register.
 */
#define GPIO_PIN_BIT(pin) (1u << ((pin) % 32u))

/**
 * @brief Base address of the mapped GPIO register block.
 */
static volatile uint32_t *gpio_base;

/**
 * @brief Map the GPIO peripheral into the process address space.
 *
 * @return 0 on success, -1 on failure with errno set.
 */
int gpio_init(void)
{
  void *mapping;
  int descriptor;
  int saved_errno;

  if (gpio_base != NULL) {
    return 0;
  }

  descriptor = open("/dev/gpiomem", O_RDWR | O_SYNC);
  if (descriptor < 0) {
    SD_LOGE("cannot open /dev/gpiomem: %s", strerror(errno));
    SD_LOGE("hint: run as root or grant access to /dev/gpiomem");
    return -1;
  }

  mapping =
      mmap(NULL, GPIO_REGISTER_BLOCK_SIZE, PROT_READ | PROT_WRITE,
           MAP_SHARED, descriptor, 0);
  saved_errno = errno;
  close(descriptor);

  if (mapping == MAP_FAILED) {
    errno = saved_errno;
    SD_LOGE("mmap(/dev/gpiomem) failed: %s", strerror(errno));
    return -1;
  }

  gpio_base = mapping;
  return 0;
}

/**
 * @brief Unmap the GPIO peripheral.
 */
void gpio_deinit(void)
{
  if (gpio_base != NULL) {
    munmap((void *) gpio_base, GPIO_REGISTER_BLOCK_SIZE);
    gpio_base = NULL;
  }
}

/**
 * @brief Configure one GPIO pin as a push-pull output.
 *
 * Only the three function-select bits of the requested pin are changed.
 *
 * @param pin GPIO number, 0 to GPIO_MAX_PIN.
 * @return 0 on success, -1 on failure with errno set.
 */
int gpio_set_output(unsigned int pin)
{
  size_t register_index;
  unsigned int shift;
  uint32_t value;

  if (gpio_base == NULL) {
    errno = ENODEV;
    return -1;
  }
  if (pin > GPIO_MAX_PIN) {
    errno = EINVAL;
    return -1;
  }

  register_index = GPIO_FSEL_REGISTER(pin);
  shift = (pin % 10u) * 3u;
  value = gpio_base[register_index];
  value &= ~(7u << shift);
  value |= 1u << shift;
  gpio_base[register_index] = value;
  return 0;
}

/**
 * @brief Drive a GPIO pin high or low.
 *
 * @param pin GPIO number, 0 to GPIO_MAX_PIN.
 * @param level true for high, false for low.
 * @return 0 on success, -1 on failure with errno set.
 */
int gpio_write(unsigned int pin, bool level)
{
  if (gpio_base == NULL) {
    errno = ENODEV;
    return -1;
  }
  if (pin > GPIO_MAX_PIN) {
    errno = EINVAL;
    return -1;
  }

  if (level) {
    gpio_base[GPIO_SET_REGISTER(pin)] = GPIO_PIN_BIT(pin);
  } else {
    gpio_base[GPIO_CLEAR_REGISTER(pin)] = GPIO_PIN_BIT(pin);
  }
  return 0;
}
