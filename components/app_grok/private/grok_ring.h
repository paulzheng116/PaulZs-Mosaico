// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Byte ring for exactly one producer task and one consumer task. head and tail
 * only grow; the index is their value modulo the power-of-two size. Data is
 * dropped by the consumer, or by the producer while the consumer is known to be
 * idle. */
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    uint8_t *buf;
    size_t size;               /* Power of two. */
    atomic_size_t head;        /* Advanced by the producer. */
    atomic_size_t tail;        /* Advanced by the consumer. */
} grok_ring_t;

static inline size_t grok_ring_used(grok_ring_t *ring)
{
    return atomic_load_explicit(&ring->head, memory_order_acquire) -
           atomic_load_explicit(&ring->tail, memory_order_acquire);
}

/* Copy up to @p len bytes in; returns how many fit. */
static inline size_t grok_ring_write(grok_ring_t *ring, const void *data, size_t len)
{
    const size_t head = atomic_load_explicit(&ring->head, memory_order_relaxed);
    const size_t tail = atomic_load_explicit(&ring->tail, memory_order_acquire);
    const size_t room = ring->size - (head - tail);
    if (len > room) {
        len = room;
    }
    const size_t at = head & (ring->size - 1);
    const size_t first = len < ring->size - at ? len : ring->size - at;
    memcpy(ring->buf + at, data, first);
    memcpy(ring->buf, (const uint8_t *)data + first, len - first);
    atomic_store_explicit(&ring->head, head + len, memory_order_release);
    return len;
}

/* Copy up to @p len bytes out; returns how many were available. */
static inline size_t grok_ring_read(grok_ring_t *ring, void *out, size_t len)
{
    const size_t tail = atomic_load_explicit(&ring->tail, memory_order_relaxed);
    const size_t head = atomic_load_explicit(&ring->head, memory_order_acquire);
    if (len > head - tail) {
        len = head - tail;
    }
    const size_t at = tail & (ring->size - 1);
    const size_t first = len < ring->size - at ? len : ring->size - at;
    memcpy(out, ring->buf + at, first);
    memcpy((uint8_t *)out + first, ring->buf, len - first);
    atomic_store_explicit(&ring->tail, tail + len, memory_order_release);
    return len;
}

static inline void grok_ring_drop(grok_ring_t *ring)
{
    atomic_store_explicit(&ring->tail, atomic_load_explicit(&ring->head, memory_order_acquire),
                          memory_order_release);
}
