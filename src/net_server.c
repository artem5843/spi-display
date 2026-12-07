/**
 * @file net_server.c
 * @brief TCP network control server (Phase 2).
 *
 * One pthread owns all socket I/O: bind/listen/accept, frame read/write,
 * protocol dispatch. It never calls LVGL. Control messages (SHOW, RELEASE)
 * are enqueued to a shared message queue and the LVGL/main thread is woken
 * with lv_async_call(); the main loop drains the queue and applies them.
 *
 * Request/response: the server replies on the same connection. One active
 * controller at a time; a second connection gets ERR BUSY and is closed.
 */

#include "sysdisp/app/app_mgr.h"
#include "sysdisp/log.h"
#include "sysdisp/msg_queue.h"
#include "sysdisp/net.h"

#include <lvgl.h>

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

/** @brief Default app shown on startup and after RELEASE/timeout. */
#define NET_DEFAULT_APP_ID "sysmon"

/** @brief Client socket read timeout, milliseconds. */
#define NET_CLIENT_READ_TIMEOUT_MS 5000u

/** @brief Maximum NUL-terminated app id length in SHOW payload. */
#define NET_MAX_APP_ID_LEN 63u

/** @brief Reply wait timeout for LVGL-thread processing, milliseconds. */
#define NET_REPLY_WAIT_MS 5000u

/*--------------------------------------------------------------
 * Process-wide state (single display server process).
 *--------------------------------------------------------------*/

static int g_listen_fd = -1;
static pthread_t g_accept_thread;
static volatile bool g_running = false;
static uint16_t g_port = 0u;

/** @brief Active client socket, or -1 when no controller is connected. */
static int g_client_fd = -1;
static pthread_mutex_t g_client_lock = PTHREAD_MUTEX_INITIALIZER;

/** @brief Control message queue: network thread -> LVGL thread. */
static msg_queue_t g_ctrl_queue;

/** @brief Request/response rendezvous: network thread waits, LVGL signals. */
static pthread_mutex_t g_reply_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_reply_cond = PTHREAD_COND_INITIALIZER;
static volatile bool g_reply_pending = false;
static int g_reply_result = 0;
static char g_reply_err_msg[128] = {0};

/*--------------------------------------------------------------
 * Byte-order helpers (wire format is little-endian).
 *--------------------------------------------------------------*/

static uint16_t rd_u16(const uint8_t *p)
{
  return (uint16_t) ((uint16_t) p[0] | ((uint16_t) p[1] << 8));
}

static uint32_t rd_u32(const uint8_t *p)
{
  return (uint32_t) p[0] | ((uint32_t) p[1] << 8) |
         ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24);
}

static void wr_u16(uint8_t *p, uint16_t v)
{
  p[0] = (uint8_t) (v & 0xffu);
  p[1] = (uint8_t) ((v >> 8) & 0xffu);
}

static void wr_u32(uint8_t *p, uint32_t v)
{
  p[0] = (uint8_t) (v & 0xffu);
  p[1] = (uint8_t) ((v >> 8) & 0xffu);
  p[2] = (uint8_t) ((v >> 16) & 0xffu);
  p[3] = (uint8_t) ((v >> 24) & 0xffu);
}

/*--------------------------------------------------------------
 * Frame header parse/write (public, declared in net.h).
 *--------------------------------------------------------------*/

int net_frame_header_parse(const uint8_t *buf, uint32_t *out_len,
                           uint16_t *out_type, uint16_t *out_seq)
{
  if (buf == NULL || out_len == NULL || out_type == NULL || out_seq == NULL) {
    return -1;
  }

  uint32_t len = rd_u32(buf);
  if (len < NET_FRAME_HEADER_SIZE) {
    return -1;
  }
  if (len > NET_FRAME_HEADER_SIZE + NET_FRAME_MAX_PAYLOAD) {
    return -1;
  }

  *out_len = len;
  *out_type = rd_u16(buf + 4);
  *out_seq = rd_u16(buf + 6);
  return 0;
}

void net_frame_header_write(uint8_t *buf, uint32_t len, uint16_t type,
                            uint16_t seq)
{
  wr_u32(buf, len);
  wr_u16(buf + 4, type);
  wr_u16(buf + 6, seq);
}

/*--------------------------------------------------------------
 * Socket helpers.
 *--------------------------------------------------------------*/

/** @brief Read exactly n bytes; returns -1 on EOF or error. */
static int sock_read_all(int fd, uint8_t *buf, size_t n)
{
  size_t got = 0;
  while (got < n) {
    ssize_t r = recv(fd, buf + got, n - got, 0);
    if (r < 0) {
      if (errno == EINTR) {
        continue;
      }
      return -1;
    }
    if (r == 0) {
      return -1; /* peer closed */
    }
    got += (size_t) r;
  }
  return 0;
}

/** @brief Write exactly n bytes (MSG_NOSIGNAL to avoid SIGPIPE). */
static int sock_write_all(int fd, const uint8_t *buf, size_t n)
{
  size_t sent = 0;
  while (sent < n) {
    ssize_t w = send(fd, buf + sent, n - sent, MSG_NOSIGNAL);
    if (w < 0) {
      if (errno == EINTR) {
        continue;
      }
      return -1;
    }
    sent += (size_t) w;
  }
  return 0;
}

/**
 * @brief Send a fixed-format reply frame.
 *
 * @param fd    Client socket.
 * @param type  Reply type (NET_MSG_ACK, NET_MSG_ERR, ...).
 * @param seq   Echoed request sequence id.
 * @param payload Payload bytes (may be NULL when payload_len is 0).
 * @param payload_len Number of payload bytes.
 * @return 0 on success, -1 on write failure.
 */
static int net_send_reply(int fd, uint16_t type, uint16_t seq,
                          const uint8_t *payload, size_t payload_len)
{
  if (payload_len > NET_FRAME_MAX_PAYLOAD) {
    return -1;
  }

  uint32_t len = NET_FRAME_HEADER_SIZE + (uint32_t) payload_len;
  uint8_t hdr[NET_FRAME_HEADER_SIZE];
  net_frame_header_write(hdr, len, type, seq);

  if (sock_write_all(fd, hdr, sizeof(hdr)) != 0) {
    return -1;
  }
  if (payload_len > 0u && payload != NULL) {
    if (sock_write_all(fd, payload, payload_len) != 0) {
      return -1;
    }
  }
  return 0;
}

/** @brief Send an ACK reply (empty payload). */
static int net_send_ack(int fd, uint16_t seq)
{
  return net_send_reply(fd, NET_MSG_ACK, seq, NULL, 0u);
}

/** @brief Send an ERR reply with a NUL-terminated message. */
static int net_send_err(int fd, uint16_t seq, const char *msg)
{
  size_t len = (msg == NULL) ? 0u : strlen(msg);
  if (len > NET_FRAME_MAX_PAYLOAD) {
    len = NET_FRAME_MAX_PAYLOAD;
  }
  return net_send_reply(fd, NET_MSG_ERR, seq, (const uint8_t *) msg, len);
}

/** @brief Send a PONG reply (empty payload). */
static int net_send_pong(int fd, uint16_t seq)
{
  return net_send_reply(fd, NET_MSG_PONG, seq, NULL, 0u);
}

/*--------------------------------------------------------------
 * Control-message -> LVGL thread coordination.
 *--------------------------------------------------------------*/

/**
 * @brief lv_async_call callback: no-op. Its only purpose is to wake the
 *        LVGL thread so the main loop drains the control queue promptly
 *        instead of waiting up to the full sleep interval.
 */
static void net_async_wake(void *user_data)
{
  (void) user_data;
}

/**
 * @brief Push a control message and wait for the LVGL thread to apply it.
 *
 * Called by the network thread. Blocks (with timeout) until the consumer has
 * processed the message and filled in the reply result.
 *
 * @param item  Control message to enqueue (type, app_id, seq, client_fd).
 * @return 0 if the message was processed by the LVGL thread (the actual
 *         application result is in g_reply_result/g_reply_err_msg), -1 only
 *         if it could not be processed at all (queue full or timeout).
 */
static int net_ctrl_apply(const msg_queue_item_t *item)
{
  /* Mark a reply as pending before enqueuing, so the LVGL thread cannot
   * clear the flag and miss our signal before we start waiting. */
  pthread_mutex_lock(&g_reply_lock);
  g_reply_pending = true;
  g_reply_result = 0;
  g_reply_err_msg[0] = '\0';
  pthread_mutex_unlock(&g_reply_lock);

  if (msg_queue_push(&g_ctrl_queue, item) != 0) {
    pthread_mutex_lock(&g_reply_lock);
    g_reply_pending = false;
    pthread_mutex_unlock(&g_reply_lock);
    SD_LOGE("control queue full; dropping request seq %u",
            (unsigned int) item->seq);
    return -1;
  }

  lv_async_call(net_async_wake, NULL);

  struct timespec deadline;
  clock_gettime(CLOCK_REALTIME, &deadline);
  deadline.tv_sec += NET_REPLY_WAIT_MS / 1000;
  deadline.tv_nsec += (NET_REPLY_WAIT_MS % 1000) * 1000000L;
  if (deadline.tv_nsec >= 1000000000L) {
    deadline.tv_sec += 1;
    deadline.tv_nsec -= 1000000000L;
  }

  pthread_mutex_lock(&g_reply_lock);
  while (g_reply_pending) {
    if (pthread_cond_timedwait(&g_reply_cond, &g_reply_lock, &deadline) != 0) {
      /* Timed out: the LVGL thread did not apply the message in time. */
      g_reply_pending = false;
      pthread_mutex_unlock(&g_reply_lock);
      SD_LOGE("timed out waiting for LVGL thread (seq %u)",
              (unsigned int) item->seq);
      return -1;
    }
  }
  pthread_mutex_unlock(&g_reply_lock);

  return 0;
}

/*--------------------------------------------------------------
 * Client session handling (runs on the accept thread).
 *--------------------------------------------------------------*/

/** @brief Mark the given fd as the active client (caller holds g_client_lock). */
static void net_client_set(int fd)
{
  g_client_fd = fd;
}

/** @brief Clear the active client (caller holds g_client_lock). */
static void net_client_clear(void)
{
  g_client_fd = -1;
}

/**
 * @brief Handle the HELLO handshake. Reads the HELLO frame, validates the
 *        protocol version, and replies HELLO_OK with display dimensions or
 *        HELLO_ERR on mismatch.
 *
 * @return 0 on successful handshake, -1 on failure (close connection).
 */
static int net_handle_hello(int fd)
{
  uint8_t hdr[NET_FRAME_HEADER_SIZE];
  if (sock_read_all(fd, hdr, sizeof(hdr)) != 0) {
    return -1;
  }

  uint32_t len = 0;
  uint16_t type = 0;
  uint16_t seq = 0;
  if (net_frame_header_parse(hdr, &len, &type, &seq) != 0) {
    net_send_err(fd, seq, "invalid HELLO frame");
    return -1;
  }
  if (type != NET_MSG_HELLO) {
    net_send_err(fd, seq, "expected HELLO");
    return -1;
  }

  size_t payload_len = (size_t) (len - NET_FRAME_HEADER_SIZE);
  uint8_t *payload = NULL;
  if (payload_len > 0u) {
    payload = (uint8_t *) malloc(payload_len);
    if (payload == NULL) {
      net_send_err(fd, seq, "out of memory");
      return -1;
    }
    if (sock_read_all(fd, payload, payload_len) != 0) {
      free(payload);
      return -1;
    }
  }

  /* Payload: version u16, then NUL-terminated client name. */
  uint16_t client_version = NET_PROTOCOL_VERSION;
  if (payload_len >= 2u) {
    client_version = rd_u16(payload);
  }
  if (client_version != NET_PROTOCOL_VERSION) {
    free(payload);
    net_send_err(fd, seq, "unsupported protocol version");
    return -1;
  }

  uint8_t reply_payload[6];
  wr_u16(reply_payload, NET_PROTOCOL_VERSION);
  wr_u16(reply_payload + 2, (uint16_t) 240u); /* width */
  wr_u16(reply_payload + 4, (uint16_t) 240u); /* height */
  free(payload);

  if (net_send_reply(fd, NET_MSG_HELLO_OK, seq, reply_payload,
                     sizeof(reply_payload)) != 0) {
    return -1;
  }
  SD_LOGI("client HELLO_OK v%u seq %u", NET_PROTOCOL_VERSION,
          (unsigned int) seq);
  return 0;
}

/**
 * @brief Handle a SHOW request: enqueue MSG_CTRL_SHOW, wait for LVGL thread,
 *        then send ACK or ERR.
 */
static int net_handle_show(int fd, uint16_t seq, const uint8_t *payload,
                           size_t payload_len)
{
  if (payload_len == 0u || payload_len > NET_MAX_APP_ID_LEN + 1u) {
    net_send_err(fd, seq, "SHOW: bad app id length");
    return 0;
  }

  char app_id[NET_MAX_APP_ID_LEN + 1];
  /* Copy at most NET_MAX_APP_ID_LEN bytes and always NUL-terminate. */
  size_t copy = payload_len;
  if (copy > NET_MAX_APP_ID_LEN) {
    copy = NET_MAX_APP_ID_LEN;
  }
  memcpy(app_id, payload, copy);
  app_id[copy] = '\0';
  app_id[NET_MAX_APP_ID_LEN] = '\0';

  msg_queue_item_t item;
  memset(&item, 0, sizeof(item));
  item.type = MSG_CTRL_SHOW;
  item.seq = seq;
  item.client_fd = fd;
  snprintf(item.app_id, sizeof(item.app_id), "%s", app_id);

  if (net_ctrl_apply(&item) != 0) {
    net_send_err(fd, seq, "SHOW: server busy or timeout");
    return 0;
  }

  /* Check the actual application result from the LVGL thread. */
  pthread_mutex_lock(&g_reply_lock);
  int show_result = g_reply_result;
  const char *show_err = g_reply_err_msg[0] != '\0'
                             ? g_reply_err_msg
                             : "SHOW failed";
  pthread_mutex_unlock(&g_reply_lock);

  if (show_result != 0) {
    net_send_err(fd, seq, show_err);
    return 0;
  }

  if (net_send_ack(fd, seq) != 0) {
    SD_LOGW("failed to send SHOW ACK seq %u", (unsigned int) seq);
  }
  SD_LOGI("SHOW app='%s' seq=%u applied", app_id, (unsigned int) seq);
  return 0;
}

/**
 * @brief Handle a RELEASE request: enqueue MSG_CTRL_RELEASE, wait, send ACK.
 */
static int net_handle_release(int fd, uint16_t seq)
{
  msg_queue_item_t item;
  memset(&item, 0, sizeof(item));
  item.type = MSG_CTRL_RELEASE;
  item.seq = seq;
  item.client_fd = fd;
  snprintf(item.app_id, sizeof(item.app_id), "%s", NET_DEFAULT_APP_ID);

  if (net_ctrl_apply(&item) != 0) {
    net_send_err(fd, seq, "RELEASE: server busy or timeout");
    return 0;
  }

  if (net_send_ack(fd, seq) != 0) {
    SD_LOGW("failed to send RELEASE ACK seq %u", (unsigned int) seq);
  }
  SD_LOGI("RELEASE seq=%u applied, showing default app '%s'",
          (unsigned int) seq, NET_DEFAULT_APP_ID);
  return 0;
}

/**
 * @brief Handle a PING: reply PONG immediately (no LVGL involvement).
 */
static int net_handle_ping(int fd, uint16_t seq)
{
  return net_send_pong(fd, seq);
}

/**
 * @brief Dispatch one inbound frame. Returns 0 to keep the session open,
 *        -1 to close it.
 */
static int net_dispatch_frame(int fd)
{
  uint8_t hdr[NET_FRAME_HEADER_SIZE];
  if (sock_read_all(fd, hdr, sizeof(hdr)) != 0) {
    return -1; /* connection closed or read error */
  }

  uint32_t len = 0;
  uint16_t type = 0;
  uint16_t seq = 0;
  if (net_frame_header_parse(hdr, &len, &type, &seq) != 0) {
    net_send_err(fd, 0, "invalid frame header");
    return -1;
  }

  size_t payload_len = (size_t) (len - NET_FRAME_HEADER_SIZE);
  uint8_t *payload = NULL;
  if (payload_len > 0u) {
    payload = (uint8_t *) malloc(payload_len);
    if (payload == NULL) {
      net_send_err(fd, seq, "out of memory");
      return -1;
    }
    if (sock_read_all(fd, payload, payload_len) != 0) {
      free(payload);
      return -1;
    }
  }

  int rc = 0;
  switch (type) {
  case NET_MSG_HELLO:
    /* HELLO is only valid at session start; treat a second HELLO as a
     * protocol error but keep the connection alive. */
    rc = net_handle_hello(fd);
    break;
  case NET_MSG_SHOW:
    rc = net_handle_show(fd, seq, payload, payload_len);
    break;
  case NET_MSG_RELEASE:
    rc = net_handle_release(fd, seq);
    break;
  case NET_MSG_PING:
    rc = net_handle_ping(fd, seq);
    break;
  default:
    net_send_err(fd, seq, "unknown message type");
    rc = 0; /* keep connection alive, client can retry */
    break;
  }

  free(payload);
  return rc;
}

/**
 * @brief Run one client session: HELLO handshake, then request/response
 *        loop until disconnect, timeout, or error. On exit, closes the socket
 *        without returning to the default app — the last activated app keeps
 *        running. An explicit client RELEASE still returns to the default app.
 */
static void net_session(int fd)
{
  /* Set TCP_NODELAY for low-latency PING/PONG and a read timeout so a
   * stalled client cannot block the accept loop forever. */
  int one = 1;
  (void) setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
  struct timeval tv;
  tv.tv_sec = (long) (NET_CLIENT_READ_TIMEOUT_MS / 1000u);
  tv.tv_usec = (long) ((NET_CLIENT_READ_TIMEOUT_MS % 1000u) * 1000L);
  (void) setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

  if (net_handle_hello(fd) != 0) {
    SD_LOGW("client HELLO failed; closing connection");
    goto done;
  }

  SD_LOGI("client connected, waiting for requests");
  while (g_running) {
    if (net_dispatch_frame(fd) != 0) {
      SD_LOGI("client disconnected");
      break;
    }
  }

done:
  /*
   * Do NOT return to the default app on disconnect. The last app the client
   * activated keeps running, so the panel is not switched away just because a
   * controller went away. A client that wants to relinquish control explicitly
   * can still send RELEASE (MSG_CTRL_RELEASE), which shows the default app.
   */
  close(fd);

  pthread_mutex_lock(&g_client_lock);
  if (g_client_fd == fd) {
    net_client_clear();
  }
  pthread_mutex_unlock(&g_client_lock);

  SD_LOGI("client session ended");
}

/*--------------------------------------------------------------
 * Accept thread.
 *--------------------------------------------------------------*/

/** @brief Main accept loop: bind/listen/accept, handle one client at a time. */
static void *net_accept_thread_fn(void *arg)
{
  (void) arg;

  uint16_t port = (g_port != 0u) ? g_port : NET_DEFAULT_PORT;

  g_listen_fd = socket(AF_INET, SOCK_STREAM, 0);
  if (g_listen_fd < 0) {
    SD_LOGE("cannot create listen socket");
    g_running = false;
    return NULL;
  }

  int one = 1;
  (void) setsockopt(g_listen_fd, SOL_SOCKET, SO_REUSEADDR, &one,
                    sizeof(one));

  struct sockaddr_in addr;
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons(port);

  if (bind(g_listen_fd, (struct sockaddr *) &addr, sizeof(addr)) < 0) {
    SD_LOGE("cannot bind port %u", (unsigned int) port);
    close(g_listen_fd);
    g_listen_fd = -1;
    g_running = false;
    return NULL;
  }

  if (listen(g_listen_fd, 4) < 0) {
    SD_LOGE("cannot listen on port %u", (unsigned int) port);
    close(g_listen_fd);
    g_listen_fd = -1;
    g_running = false;
    return NULL;
  }

  g_port = port;
  SD_LOGI("network control server listening on port %u", (unsigned int) port);

  /* Accept with a 1-second timeout so we can check g_running regularly. */
  struct timeval tv;
  tv.tv_sec = 1;
  tv.tv_usec = 0;
  (void) setsockopt(g_listen_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

  while (g_running) {
    struct sockaddr_in caddr;
    socklen_t clen = sizeof(caddr);
    int fd = accept(g_listen_fd, (struct sockaddr *) &caddr, &clen);
    if (fd < 0) {
      if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
        continue; /* timeout or signal: check g_running */
      }
      if (g_running) {
        SD_LOGW("accept error: %s", strerror(errno));
      }
      continue;
    }

    pthread_mutex_lock(&g_client_lock);
    if (g_client_fd >= 0) {
      /* One active controller at a time. */
      pthread_mutex_unlock(&g_client_lock);
      net_send_err(fd, 0, "BUSY: another controller is active");
      close(fd);
      SD_LOGW("rejected second connection (BUSY)");
      continue;
    }
    net_client_set(fd);
    pthread_mutex_unlock(&g_client_lock);

    net_session(fd);
  }

  close(g_listen_fd);
  g_listen_fd = -1;
  g_port = 0u;
  SD_LOGI("network control server stopped");
  return NULL;
}

/*--------------------------------------------------------------
 * Public API (declared in net.h).
 *--------------------------------------------------------------*/

int net_server_start(uint16_t port)
{
  if (g_running) {
    return 0;
  }

  if (msg_queue_init(&g_ctrl_queue) != 0) {
    SD_LOGE("cannot initialize control queue");
    return -1;
  }

  g_running = true;
  g_port = port;
  if (pthread_create(&g_accept_thread, NULL, net_accept_thread_fn, NULL) != 0) {
    SD_LOGE("cannot create accept thread");
    g_running = false;
    msg_queue_deinit(&g_ctrl_queue);
    return -1;
  }
  return 0;
}

void net_server_stop(void)
{
  if (!g_running) {
    return;
  }

  g_running = false;

  /* Wake the accept thread if it is blocked in accept(). */
  if (g_listen_fd >= 0) {
    /* Closeing the socket from another thread will cause accept to fail.
     * Shutdown the read side first. */
    (void) shutdown(g_listen_fd, SHUT_RDWR);
  }

  pthread_join(g_accept_thread, NULL);

  if (g_listen_fd >= 0) {
    close(g_listen_fd);
    g_listen_fd = -1;
  }

  msg_queue_shutdown(&g_ctrl_queue);
  msg_queue_deinit(&g_ctrl_queue);

  g_port = 0u;
}

uint16_t net_server_port(void)
{
  return g_port;
}

bool net_server_client_active(void)
{
  pthread_mutex_lock(&g_client_lock);
  bool active = (g_client_fd >= 0);
  pthread_mutex_unlock(&g_client_lock);
  return active;
}

/**
 * @brief Drain the control queue and apply messages on the LVGL thread.
 *
 * Called from the main loop after lv_timer_handler(). Pops all currently
 * pending messages, applies them via the app manager, and signals the
 * waiting network thread so it can send its reply.
 */
void net_server_drain(void)
{
  msg_queue_item_t item;
  while (msg_queue_try_pop(&g_ctrl_queue, &item) == 0) {
    int result = 0;

    switch (item.type) {
    case MSG_CTRL_SHOW: {
      const char *app_id = item.app_id[0] != '\0' ? item.app_id
                                                  : NET_DEFAULT_APP_ID;
      if (app_mgr_show(app_id) != 0) {
        result = -1;
        snprintf(g_reply_err_msg, sizeof(g_reply_err_msg),
                 "unknown app: %s", app_id);
      }
      break;
    }
    case MSG_CTRL_RELEASE: {
      if (app_mgr_show(NET_DEFAULT_APP_ID) != 0) {
        result = -1;
        snprintf(g_reply_err_msg, sizeof(g_reply_err_msg),
                 "cannot show default app '%s'", NET_DEFAULT_APP_ID);
      }
      break;
    }
    }

    /* Signal the network thread that this request has been applied. */
    pthread_mutex_lock(&g_reply_lock);
    g_reply_result = result;
    g_reply_pending = false;
    pthread_cond_signal(&g_reply_cond);
    pthread_mutex_unlock(&g_reply_lock);
  }
}
