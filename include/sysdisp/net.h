/**
 * @file net.h
 * @brief Network control protocol for the display server.
 *
 * TCP server that lets an external device select which native app is shown on
 * the panel. Protocol: binary, little-endian, request/response over one TCP
 * connection. One active controller at a time.
 *
 * Frame format (all integers little-endian):
 *
 *     +---------+---------+---------+-------------------+
 *     | len u32 | type u16| seq u16 | payload (len-8)   |
 *     +---------+---------+---------+-------------------+
 *
 * `len` counts the whole frame including the `len` field itself, so the
 * header is 8 bytes and the minimum valid frame has len == 8. `payload`
 * length is len - 8.
 *
 * `seq` is a client-chosen request id; the server copies it into every reply
 * so the client can correlate responses with requests.
 *
 * Message types implemented in Phase 2:
 *   HELLO / HELLO_OK / HELLO_ERR   connection handshake
 *   SHOW / ACK / ERR               switch active native screen
 *   PING / PONG                    keepalive
 *   RELEASE / ACK                  give up control, show default screen
 */

#ifndef SYSDISP_NET_H
#define SYSDISP_NET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Default TCP listen port. Override at runtime via config. */
#ifndef NET_DEFAULT_PORT
#define NET_DEFAULT_PORT 7310u
#endif

/** @brief Maximum payload size accepted for any frame. */
#define NET_FRAME_MAX_PAYLOAD 4096u

/** @brief Header size: len(4) + type(2) + seq(2). */
#define NET_FRAME_HEADER_SIZE 8u

/** @brief Protocol version spoken by this server. */
#define NET_PROTOCOL_VERSION 1u

/*--------------------------------------------------------------
 * Message types (u16).
 *--------------------------------------------------------------*/

#define NET_MSG_HELLO      0x0001u  /**< C -> S: handshake */
#define NET_MSG_HELLO_OK   0x0002u  /**< S -> C: accepted */
#define NET_MSG_HELLO_ERR  0x0003u  /**< S -> C: rejected */
#define NET_MSG_SHOW       0x0010u  /**< C -> S: switch to native app */
#define NET_MSG_ACK        0x0011u  /**< S -> C: request applied */
#define NET_MSG_ERR        0x0012u  /**< S -> C: request rejected */
#define NET_MSG_PING       0x0030u  /**< C -> S: keepalive */
#define NET_MSG_PONG       0x0031u  /**< S -> C: keepalive reply */
#define NET_MSG_RELEASE    0x0040u  /**< C -> S: give up control */

/*--------------------------------------------------------------
 * Incoming frame header (received over the wire, little-endian).
 *--------------------------------------------------------------*/

/**
 * @brief Parse an inbound frame header from network byte order.
 *
 * @param buf   Pointer to at least NET_FRAME_HEADER_SIZE bytes.
 * @param out_len   Receives total frame length (incl. this header).
 * @param out_type  Receives message type.
 * @param out_seq   Receives request sequence id.
 * @return 0 on success, -1 if the header is invalid (len < header size or
 *         len exceeds header + max payload).
 */
int net_frame_header_parse(const uint8_t *buf, uint32_t *out_len,
                           uint16_t *out_type, uint16_t *out_seq);

/**
 * @brief Write a frame header into a buffer in network byte order.
 *
 * @param buf   Output buffer, at least NET_FRAME_HEADER_SIZE bytes.
 * @param len   Total frame length (incl. header).
 * @param type  Message type.
 * @param seq   Request sequence id.
 */
void net_frame_header_write(uint8_t *buf, uint32_t len, uint16_t type,
                            uint16_t seq);

/*--------------------------------------------------------------
 * Server API.
 *--------------------------------------------------------------*/

/**
 * @brief Start the TCP control server on the given port.
 *
 * Creates a listening socket and spawns the accept thread. The server accepts
 * one active controller at a time; additional connections are answered with
 * ERR BUSY and closed.
 *
 * @param port TCP port to listen on (0 => NET_DEFAULT_PORT).
 * @return 0 on success, -1 on failure.
 */
int net_server_start(uint16_t port);

/**
 * @brief Stop the TCP control server and join the accept thread.
 *
 * Safe to call before start(); no-op if already stopped.
 */
void net_server_stop(void);

/**
 * @brief Return the port the server is listening on, or 0 if stopped.
 */
uint16_t net_server_port(void);

/**
 * @brief Check whether a client is currently connected and active.
 */
bool net_server_client_active(void);

/**
 * @brief Drain the control queue and apply messages on the LVGL thread.
 *
 * Called from the main loop after lv_timer_handler(). Pops all currently
 * pending control messages (SHOW, RELEASE), applies them via the app
 * manager, and signals the waiting network thread so it can send its
 * reply. All LVGL calls happen here, never in the network thread.
 */
void net_server_drain(void);

#endif /* SYSDISP_NET_H */
