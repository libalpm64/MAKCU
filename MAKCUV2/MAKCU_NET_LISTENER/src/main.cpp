#include "config_json.h"
#include "logger.h"
#include "serial_manager.h"
#include "command_handler.h"
#include "udp_listener.h"

#include <boost/asio.hpp>
#include <iostream>
#include <csignal>
#include <memory>

static bool g_running = true;

static void signalHandler(const boost::system::error_code& /*ec*/, int /*signo*/) {
    std::cout << "Signal received. Stopping...\n";
    g_running = false;
}

int main() {

    ConfigJSON config;
    std::string configUrl = "https://yourdomain.com/config.json";
    if (!config.fetch(configUrl)) {
        std::cerr << "Failed to fetch config from " << configUrl << ". Exiting.\n";
        return 1;
    }

    ConsoleLogger logger;

    SerialManager serial;
    if (!serial.openPort("/dev/ttyUSB0", 115200)) {
        std::cerr << "Could not open /dev/ttyUSB0 at 115200.\n";
        return 1;
    }

    // Create CommandHandler
    CommandHandler cmdHandler(serial, config, logger);

    // Start Boost.Asio loop
    boost::asio::io_context ioContext;

    // Setup signal handling
    boost::asio::signal_set signals(ioContext, SIGINT, SIGTERM);
    signals.async_wait(&signalHandler);

    // Create UDP listener on port 5005
    UDPListener listener(ioContext, 5005, cmdHandler);

    // Run
    std::cout << "Starting IO context. Press Ctrl+C to exit.\n";
    while (g_running) {
        ioContext.run_for(std::chrono::milliseconds(100));
        // Maybe check for json updates
        ioContext.restart();
    }

    std::cout << "Shutting down...\n";

    // Close serial
    serial.closePort();

    return 0;
}
