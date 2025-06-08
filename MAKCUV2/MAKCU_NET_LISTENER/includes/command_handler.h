#pragma once

#include "commands.h"
#include <vector>
#include <string>
#include <mutex>
#include <optional>
#include <atomic>

class SerialManager;  // Forward declaration
class ConfigJSON;     // Forward declaration
class Logger;         // Forward declaration

class CommandHandler {
public:
    CommandHandler(SerialManager& serial,
                   ConfigJSON& config,
                   Logger& logger);


    void sendCommand(Command cmd, const std::vector<uint8_t>& payload = {});

    // For ex: set device baud rate
    void setBaudRate(int baudRate);

    // Request device info
    void chainRequestDeviceInfo();
    void requestDeviceMake();
    void requestDeviceModel();

    // Called when data is received from the embedded device
    // e.g., via Serial read or UDP injection
    void handleIncomingFrame(const std::string& frameType,
                             const std::vector<uint8_t>& data);

    // For normal frames (like HID frames)
    void processNormalFrame(const std::vector<uint8_t>& data);

    void processLegacyFrame(const std::string& data);

    // Accessors for latest device info
    std::optional<std::string> getLatestDeviceMake() const { return latestDeviceMake_; }
    std::optional<std::string> getLatestDeviceModel() const { return latestDeviceModel_; }

private:
    // custom UART frame (0xDE, 0xAD, size, data)
    std::vector<uint8_t> buildUartFrame(const std::vector<uint8_t>& data);

    // Parse device response from payload
    std::string parseDeviceResponse(const std::vector<uint8_t>& payload);

    bool checkSerialOpen();

private:
    SerialManager& serial_;
    ConfigJSON& config_;
    Logger& logger_;

    std::mutex lock_;

    std::optional<std::string> latestDeviceMake_;
    std::optional<std::string> latestDeviceModel_;

    std::atomic<bool> aioConnected_{false};
};
