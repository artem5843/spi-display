/**
 * @file msg_queue.c
 * @brief Bounded ring buffer for net -> LVGL control messages.
 *
 * Implements a thread-safe, fixed-capacity ring buffer. Push blocks when full
 * (control messages must never be dropped); pop blocks when empty. A shutdown
 * flag wakes all waiters at teardown so neither thread can deadlock on a
 * full/empty queue.
 */

#include "sysdisp/msg_queue.h"

#include <errno.h>
#include <string.h>

#include "sysdisp/log.h"

int msg_queue_init(msg_queue_t *q)
{
  if (q == NULL) {
    return -1;
  }

  memset(q, 0, sizeof(*q));

  if (pthread_mutex_init(&q->lock, NULL) != 0) {
    return -1;
  }
  if (pthread_cond_init(&q->not_empty, NULL) != 0) {
    pthread_mutex_destroy(&q->lock);
    return -1;
  }
  if (pthread_cond_init(&q->not_full, NULL) != 0) {
    pthread_cond_destroy(&q->not_empty);
    pthread_mutex_destroy(&q->lock);
    return -1;
  }

  q->head = 0u;
  q->tail = 0u;
  q->count = 0u;
  q->shutdown = false;

  return 0;
}

void msg_queue_deinit(msg_queue_t *q)
{
  if (q == NULL) {
    return;
  }

  pthread_cond_destroy(&q->not_full);
  pthread_cond_destroy(&q->not_empty);
  pthread_mutex_destroy(&q->lock);

  memset(q, 0, sizeof(*q));
}

int msg_queue_push(msg_queue_t *q, const msg_queue_item_t *item)
{
  if (q == NULL || item == NULL) {
    return -1;
  }

  pthread_mutex_lock(&q->lock);

  while (q->count == MSG_QUEUE_CAPACITY && !q->shutdown) {
    if (pthread_cond_wait(&q->not_full, &q->lock) != 0) {
      pthread_mutex_unlock(&q->lock);
      return -1;
    }
  }

  if (q->shutdown) {
    pthread_mutex_unlock(&q->lock);
    return -1;
  }

  q->items[q->head] = *item;
  q->head = (q->head + 1u) % MSG_QUEUE_CAPACITY;
  q->count += 1u;

  pthread_cond_signal(&q->not_empty);
  pthread_mutex_unlock(&q->lock);

  return 0;
}

int msg_queue_pop(msg_queue_t *q, msg_queue_item_t *item)
{
  if (q == NULL || item == NULL) {
    return -1;
  }

  pthread_mutex_lock(&q->lock);

  while (q->count == 0u && !q->shutdown) {
    if (pthread_cond_wait(&q->not_empty, &q->lock) != 0) {
      pthread_mutex_unlock(&q->lock);
      return -1;
    }
  }

  if (q->count == 0u) {
    /* Shut down and empty. */
    pthread_mutex_unlock(&q->lock);
    return -1;
  }

  *item = q->items[q->tail];
  q->tail = (q->tail + 1u) % MSG_QUEUE_CAPACITY;
  q->count -= 1u;

  pthread_cond_signal(&q->not_full);
  pthread_mutex_unlock(&q->lock);

  return 0;
}

int msg_queue_try_pop(msg_queue_t *q, msg_queue_item_t *item)
{
  if (q == NULL || item == NULL) {
    return -1;
  }

  pthread_mutex_lock(&q->lock);

  if (q->count == 0u) {
    pthread_mutex_unlock(&q->lock);
    return -1;
  }

  *item = q->items[q->tail];
  q->tail = (q->tail + 1u) % MSG_QUEUE_CAPACITY;
  q->count -= 1u;

  pthread_cond_signal(&q->not_full);
  pthread_mutex_unlock(&q->lock);

  return 0;
}

void msg_queue_shutdown(msg_queue_t *q)
{
  if (q == NULL) {
    return;
  }

  pthread_mutex_lock(&q->lock);
  q->shutdown = true;
  pthread_cond_broadcast(&q->not_empty);
  pthread_cond_broadcast(&q->not_full);
  pthread_mutex_unlock(&q->lock);
}

size_t msg_queue_count(const msg_queue_t *q)
{
  if (q == NULL) {
    return 0u;
  }

  pthread_mutex_lock((pthread_mutex_t *) &q->lock);
  size_t count = q->count;
  pthread_mutex_unlock((pthread_mutex_t *) &q->lock);

  return count;
}
