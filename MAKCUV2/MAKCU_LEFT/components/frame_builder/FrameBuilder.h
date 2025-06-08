// FrameBuilder.h
#ifndef FRAME_BUILDER_H
#define FRAME_BUILDER_H

#include "Commands_Mouse.h"

// Initialize the Frame Builder
void FrameBuilder_Init(void);

extern SemaphoreHandle_t frame_mutex;
// Submit a frame commit request
bool FrameBuilder_SubmitCommit(uint8_t busid, uint8_t ep_num, EndpointDescriptor *ep_desc,
                                const uint8_t *input_data, uint16_t input_length);

// Get the singleton instance (if needed)
typedef struct FrameBuilder FrameBuilder;

#endif // FRAME_BUILDER_H
