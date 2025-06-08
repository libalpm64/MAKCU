#include "command_handler.h"
#include "serial_manager.h"
#include "config_json.h"
#include "logger.h"

#include <sstream>
#include <thread>
#include <chrono>
#include <stdexcept>
#include <iomanip>

// Example: 0xDE, 0xAD for your custom frame
static constexpr uint8_t HEADER_1 = 0xDE;
static constexpr uint8_t HEADER_2 = 0xAD;

// -------------------------------------------------------
// New Hardware Request Methods
// -------------------------------------------------------
void CommandHandler::requestFirmwareVersion() {
    if (!checkSerialOpen()) return;
    {
        std::lock_guard<std::mutex> guard(lock_);
        logger_.log("Requesting device firmware version...");
    }
    sendCommand(Command::REQUEST_DEVICE_FW_VERSION);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
}

void CommandHandler::requestHardwareRevision() {
    if (!checkSerialOpen()) return;
    {
        std::lock_guard<std::mutex> guard(lock_);
        logger_.log("Requesting device hardware revision...");
    }
    sendCommand(Command::REQUEST_DEVICE_HW_REVISION);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
}

void CommandHandler::requestSerialNumber() {
    if (!checkSerialOpen()) return;
    {
        std::lock_guard<std::mutex> guard(lock_);
        logger_.log("Requesting device serial number...");
    }
    sendCommand(Command::REQUEST_DEVICE_SERIAL_NUMBER);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
}

// “one call” to get everything
void CommandHandler::requestAllHardwareValues() {
    // Could call your existing chainRequestDeviceInfo()
    chainRequestDeviceInfo(); // => requestDeviceMake & requestDeviceModel

    // Then request the rest
    requestFirmwareVersion();
    requestHardwareRevision();
    requestSerialNumber();
}

// -------------------------------------------------------
// Process NORMAL Frame (Extended)
// -------------------------------------------------------
void CommandHandler::processNormalFrame(const std::vector<uint8_t>& data) {
    if (data.empty()) {
        std::lock_guard<std::mutex> guard(lock_);
        logger_.log("Received empty NORMAL frame.");
        return;
    }

    uint8_t cmdByte = data[0];
    std::vector<uint8_t> payload(data.begin() + 1, data.end());

    Command cmd = static_cast<Command>(cmdByte); 
    // TODO: validity of cmdByte

    {
        std::lock_guard<std::mutex> guard(lock_);
        std::stringstream ss;
        ss << "Processing Command: 0x"
           << std::hex << static_cast<int>(cmdByte) << std::dec
           << ", Size=" << data.size()
           << ", Payload=";
        for (auto b : payload) {
            ss << std::hex << static_cast<int>(b) << " ";
        }
        logger_.log(ss.str());
    }

    switch (cmd) {
    case Command::AIO_CONNECTED: {
        std::lock_guard<std::mutex> guard(lock_);
        logger_.log("Received AIO_CONNECTED response.");
        aioConnected_.store(true);
        break;
    }
    case Command::REQUEST_DEVICE_MAKE: {
        auto makeStr = parseDeviceResponse(payload);
        std::lock_guard<std::mutex> guard(lock_);
        if (!makeStr.empty()) {
            logger_.log("Device Make: " + makeStr);
            latestDeviceMake_ = makeStr;
            // e.g. config_.add_mouse_make(makeStr, {});
        } else {
            logger_.log("Device Make: <empty>");
        }
        break;
    }
    case Command::REQUEST_DEVICE_MODEL: {
        auto modelStr = parseDeviceResponse(payload);
        std::lock_guard<std::mutex> guard(lock_);
        if (!modelStr.empty()) {
            logger_.log("Device Model: " + modelStr);
            latestDeviceModel_ = modelStr;
        } else {
            logger_.log("Device Model: <empty>");
        }
        break;
    }
    // ---------------- NEW CASES ----------------
    case Command::REQUEST_DEVICE_FW_VERSION: {
        auto fwStr = parseDeviceResponse(payload);
        std::lock_guard<std::mutex> guard(lock_);
        if (!fwStr.empty()) {
            logger_.log("Firmware Version: " + fwStr);
            latestFirmwareVersion_ = fwStr;
        } else {
            logger_.log("Firmware Version: <empty>");
        }
        break;
    }
    case Command::REQUEST_DEVICE_HW_REVISION: {
        auto hwStr = parseDeviceResponse(payload);
        std::lock_guard<std::mutex> guard(lock_);
        if (!hwStr.empty()) {
            logger_.log("Hardware Revision: " + hwStr);
            latestHardwareRevision_ = hwStr;
        } else {
            logger_.log("Hardware Revision: <empty>");
        }
        break;
    }
    case Command::REQUEST_DEVICE_SERIAL_NUMBER: {
        auto snStr = parseDeviceResponse(payload);
        std::lock_guard<std::mutex> guard(lock_);
        if (!snStr.empty()) {
            logger_.log("Serial Number: " + snStr);
            latestSerialNumber_ = snStr;
        } else {
            logger_.log("Serial Number: <empty>");
        }
        break;
    }
    default:
        {
            std::lock_guard<std::mutex> guard(lock_);
            logger_.log("Unrecognized or unsupported command byte.");
        }
        break;
    }
}
