#ifndef RING_H
#define RING_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#define RX_BUFFER_SIZE 2048

typedef struct {
    uint8_t *buffer;
    size_t size;
    size_t head;
    size_t tail;
} ring_buffer_t;

size_t ring_buffer_available(const ring_buffer_t *rb);
uint8_t ring_buffer_get(const ring_buffer_t *rb, size_t offset);
void ring_buffer_advance(ring_buffer_t *rb, size_t count);
bool ring_buffer_write(ring_buffer_t *rb, const uint8_t *data, size_t len);
int ring_buffer_memcmp(const ring_buffer_t *rb, size_t offset, const uint8_t *pattern, size_t len);
void ring_buffer_copy_from(const ring_buffer_t *rb, size_t offset, uint8_t *dest, size_t len);

extern ring_buffer_t uart0_ring;
extern ring_buffer_t uart1_ring;

#endif