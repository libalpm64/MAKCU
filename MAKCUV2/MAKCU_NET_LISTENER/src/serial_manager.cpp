#include "serial_manager.h"
#include <iostream>
#include <stdexcept>

SerialManager::SerialManager()
    : ioContext_(std::make_unique<boost::asio::io_context>()), isOpen_(false) {
}

SerialManager::~SerialManager() {
    closePort();
}

bool SerialManager::openPort(const std::string& portName, int baudRate) {
    if (isOpen_) {
        std::cerr << "Serial port is already open.\n";
        return true;
    }

    try {
        serialPort_ = std::make_unique<boost::asio::serial_port>(*ioContext_, portName);
        serialPort_->set_option(boost::asio::serial_port_base::baud_rate(baudRate));

        isOpen_.store(true);
        std::cout << "Serial port " << portName << " opened at " << baudRate << " baud.\n";
        return true;
    } catch (const std::exception& e) {
        std::cerr << "Error opening serial port: " << e.what() << std::endl;
        return false;
    }
}

bool SerialManager::writeData(const std::string& data) {
    if (!isOpen_ || !serialPort_) {
        std::cerr << "Serial port not open.\n";
        return false;
    }

    try {
        boost::asio::write(*serialPort_, boost::asio::buffer(data));
        return true;
    } catch (const std::exception& e) {
        std::cerr << "Error writing to serial port: " << e.what() << std::endl;
        return false;
    }
}

bool SerialManager::setBaudRate(int baudRate) {
    if (!isOpen_ || !serialPort_) {
        return false;
    }

    try {
        serialPort_->set_option(boost::asio::serial_port_base::baud_rate(baudRate));
        return true;
    } catch (const std::exception& e) {
        std::cerr << "Error setting baud rate: " << e.what() << std::endl;
        return false;
    }
}

void SerialManager::closePort() {
    if (isOpen_ && serialPort_) {
        try {
            serialPort_->close();
            serialPort_.reset();
            isOpen_.store(false);
            std::cout << "Serial port closed.\n";
        } catch (const std::exception& e) {
            std::cerr << "Error closing serial port: " << e.what() << std::endl;
        }
    }
}
