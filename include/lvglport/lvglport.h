/**
 * @file lvglport.h
 * @brief LVGL integration for the board display.
 *
 * The port is intentionally small: it wires LVGL's display flush callback to
 * display_present() and provides a monotonic tick source. It does not create UI.
 */

#ifndef LVGLPORT_LVGLPORT_H
#define LVGLPORT_LVGLPORT_H

/**
 * @brief Initialize LVGL and register the board display driver.
 *
 * The display facade (display_init()) must be initialized before calling this
 * function. The port configures LVGL for RGB565_SWAPPED output and uses two
 * full-screen buffers in direct render mode.
 *
 * @return 0 on success, -1 on failure.
 */
int lvgl_port_init(void);

#endif /* LVGLPORT_LVGLPORT_H */
