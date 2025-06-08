#pragma once

#include <boost/asio.hpp>
#include <string>

// Forward declaration
class CommandHandler;

class UDPListener {
public:
    UDPListener(boost::asio::io_context& ioContext,
                unsigned short port,
                CommandHandler& cmdHandler);

private:
    void doReceive();
    void handleReceive(const boost::system::error_code& error, std::size_t bytesTransferred);

    boost::asio::ip::udp::socket socket_;
    boost::asio::ip::udp::endpoint remoteEndpoint_;

    static constexpr std::size_t BUFFER_SIZE = 1024;
    char recvBuffer_[BUFFER_SIZE];

    CommandHandler& cmdHandler_;
};
