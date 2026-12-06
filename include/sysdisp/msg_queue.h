/**
 * @file msg_queue.h
 * @brief Bounded ring buffer for net -> LVGL control messages.
 *
 * The network thread pushes control requests (SHOW, RELEASE, ...) into this
 * queue; the LVGL/main thread pops and applies them. The control queue is
 * non-dropping: a full queue blocks the producer until the consumer makes
 * room, so control messages are never silently lost.
 *
 * All LVGL-affecting work happens on the LVGL thread; the network thread
 * never calls LVGL.
 */

#ifndef SYSDISP_MSG_QUEUE_H
#define SYSDISP_MSG_QUEUE_H

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Maximum number of pending control messages. */
#define MSG_QUEUE_CAPACITY 32u

/**
 * @brief Kind of control message carried across the net -> LVGL boundary.
 */
typedef enum {
    MSG_CTRL_SHOW,   /**< Switch to the native app named in app_id. */
    MSG_CTRL_RELEASE, /**< Give up control; show the default native app. */
} msg_ctrl_type_t;

/**
 * @brief One control message.
 *
 * `seq` is echoed back so the network thread can correlate the reply with the
 * original request. `result` and `err_msg` are filled by the LVGL thread when
 * the message is applied and read back by the network thread to build the
 * ACK/ERR reply.
 */
typedef struct {
    msg_ctrl_type_t type;
    char app_id[64];     /**< NUL-terminated app id (for MSG_CTRL_SHOW). */
    uint16_t seq;        /**< Client-chosen request id, echoed in the reply. */
    int client_fd;       /**< Socket the request arrived on. */
    /** Filled by consumer: 0 = applied OK, -1 = error. */
    int result;
    /** Human-readable error text when result is -1. */
    char err_msg[128];
} msg_queue_item_t;

/**
 * @brief The queue itself. Opaque enough: fields are internal, use the API.
 */
typedef struct {
    msg_queue_item_t items[MSG_QUEUE_CAPACITY];
    size_t head;      /**< Index to push into. */
    size_t tail;      /**< Index to pop from. */
    size_t count;     /**< Number of items currently stored. */
    pthread_mutex_t lock;
    pthread_cond_t not_empty;
    pthread_cond_t not_full;
    bool shutdown;    /**< Set to wake all waiters at teardown. */
} msg_queue_t;

/**
 * @brief Initialize a queue. Must be called before any other operation.
 * @return 0 on success, -1 on failure (e.g. condvar/mutex init).
 */
int msg_queue_init(msg_queue_t *q);

/**
 * @brief Release queue resources.
 */
void msg_queue_deinit(msg_queue_t *q);

/**
 * @brief Push a control message. Blocks if the queue is full (non-dropping).
 * @return 0 on success, -1 if the queue has been shut down.
 */
int msg_queue_push(msg_queue_t *q, const msg_queue_item_t *item);

/**
 * @brief Pop a control message. Blocks if empty until an item arrives or the
 *        queue is shut down.
 * @return 0 on success, -1 if the queue was shut down with no item.
 */
int msg_queue_pop(msg_queue_t *q, msg_queue_item_t *item);

/**
 * @brief Try to pop one message without blocking.
 * @return 0 on success, -1 if the queue is empty (or shut down).
 */
int msg_queue_try_pop(msg_queue_t *q, msg_queue_item_t *item);

/**
 * @brief Wake all blocked waiters and mark the queue shut down.
 * After this, push() and pop() return -1.
 */
void msg_queue_shutdown(msg_queue_t *q);

/**
 * @brief Current number of items in the queue (locks internally).
 */
size_t msg_queue_count(const msg_queue_t *q);

#endif /* SYSDISP_MSG_QUEUE_H */
