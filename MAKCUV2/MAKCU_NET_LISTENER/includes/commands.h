#pragma once
#include <cstdint>

enum class Command : uint8_t {
    AIO_CONNECTED       = 0x01,
    SET_BAUD_RATE       = 0x02,
    REQUEST_DEVICE_MAKE = 0x03,
    REQUEST_DEVICE_MODEL= 0x04,
    REQUEST_DEVICE_FW_VERSION   = 0x05,
    REQUEST_DEVICE_HW_REVISION  = 0x06,
    REQUEST_DEVICE_SERIAL_NUMBER= 0x07,
    
};
