#pragma once

#include <boost/asio.hpp>
#include <string>
#include <atomic>

class SerialManager {
public:
    SerialManager();
    ~SerialManager();
    bool openPort(const std::string& portName, int baudRate);
    bool writeData(const std::string& data);

    // Adjust baud rate on-the-fly
    bool setBaudRate(int baudRate);
    void closePort();
    bool isOpen() const { return isOpen_; }

private:
    std::unique_ptr<boost::asio::io_context> ioContext_;
    std::unique_ptr<boost::asio::serial_port> serialPort_;
    std::atomic<bool> isOpen_;
};
