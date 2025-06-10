#include "Ring.h"

#define UART0_RING_BUFFER_SIZE  (RX_BUFFER_SIZE * 2)

uint8_t uart0_storage[UART0_RING_BUFFER_SIZE];

ring_buffer_t uart0_ring = {
    .buffer = uart0_storage,
    .size   = UART0_RING_BUFFER_SIZE,
    .head   = 0,
    .tail   = 0
};

size_t ring_buffer_available(const ring_buffer_t *rb) {
    if (rb->head >= rb->tail) {
        return rb->head - rb->tail;
    } else {
        return rb->size - rb->tail + rb->head;
    }
}

uint8_t ring_buffer_get(const ring_buffer_t *rb, size_t offset) {
    return rb->buffer[(rb->tail + offset) % rb->size];
}

void ring_buffer_advance(ring_buffer_t *rb, size_t count) {
    rb->tail = (rb->tail + count) % rb->size;
}

bool ring_buffer_write(ring_buffer_t *rb, const uint8_t *data, size_t len) {
    size_t available_space = rb->size - ring_buffer_available(rb);
    if (len > available_space) {
        return false;
    }
    size_t space_to_end = rb->size - rb->head;
    if (len <= space_to_end) {
        memcpy(&rb->buffer[rb->head], data, len);
        rb->head = (rb->head + len) % rb->size;
    } else {
        memcpy(&rb->buffer[rb->head], data, space_to_end);
        memcpy(rb->buffer, data + space_to_end, len - space_to_end);
        rb->head = len - space_to_end;
    }
    return true;
}

int ring_buffer_memcmp(const ring_buffer_t *rb, size_t offset, const uint8_t *pattern, size_t len) {
    size_t start = (rb->tail + offset) % rb->size;
    size_t contiguous = rb->size - start;
    if (len <= contiguous) {
        return memcmp(&rb->buffer[start], pattern, len);
    } else {
        int cmp = memcmp(&rb->buffer[start], pattern, contiguous);
        if (cmp == 0) {
            cmp = memcmp(rb->buffer, pattern + contiguous, len - contiguous);
        }
        return cmp;
    }
}

void ring_buffer_copy_from(const ring_buffer_t *rb, size_t offset, uint8_t *dest, size_t len) {
    size_t start = (rb->tail + offset) % rb->size;
    size_t contiguous = rb->size - start;
    contiguous = (contiguous > len) ? len : contiguous;
    memcpy(dest, &rb->buffer[start], contiguous);
    if (len > contiguous) {
        memcpy(dest + contiguous, rb->buffer, len - contiguous);
    }
}
