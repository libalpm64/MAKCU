#include "udp_listener.h"
#include "json_config.h"
#include "serial_manager.h"
#include "hid_handler.h"
#include <boost/asio.hpp>
#include <iostream>

using boost::asio::ip::udp;

void startUDPListener() {
    boost::asio::io_service io_service;
    udp::socket socket(io_service, udp::endpoint(udp::v4(), 5005));

    char recv_buf[128];
    udp::endpoint remote_endpoint;

    while (true) {
        boost::system::error_code error;
        size_t len = socket.receive_from(boost::asio::buffer(recv_buf), remote_endpoint, 0, error);

        if (!error) {
            std::string message(recv_buf, len);
            std::cout << "Received: " << message << std::endl;
            processUDPCommand(message);
        }
    }
}

void processUDPCommand(const std::string& command) {
    if (command.rfind("SPI:", 0) == 0) {
        std::cout << "Processing SPI command: " << command.substr(4) << std::endl;
    } else if (command.rfind("COM:", 0) == 0) {
        sendToCOM(command.substr(4));
    } else if (command.rfind("HID:", 0) == 0) {
        processHIDCommand(command.substr(4));
    } else if (command.rfind("USB:", 0) == 0) {
        processUSBCommand(command.substr(4));
    } else {
        std::cout << "Unknown command: " << command << std::endl;
    }
}
