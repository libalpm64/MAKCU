cmake_minimum_required(VERSION 3.10)
project(udp-listener)

# Set the project root directory
set(PROJECT_ROOT ${CMAKE_SOURCE_DIR}/MAKCU_NET_LISTENER)

# Enable policy CMP0167 to avoid Boost warning in CMake 3.31+
if (POLICY CMP0167)
    cmake_policy(SET CMP0167 NEW)
endif()

# Use vcpkg for dependencies if available
if (DEFINED ENV{VCPKG_ROOT})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE STRING "Vcpkg toolchain file")
endif()

# Find Boost System and Asio (for serial communication)
find_package(Boost REQUIRED COMPONENTS system)

# Fetch nlohmann_json (single-header library)
include(FetchContent)
FetchContent_Declare(
    nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.11.2/json.hpp
    DOWNLOAD_NO_EXTRACT TRUE  
)
FetchContent_Populate(nlohmann_json)  # Ensure it is actually downloaded
set(nlohmann_json_INCLUDE_DIRS ${nlohmann_json_SOURCE_DIR})

# Find other dependencies
find_package(CURL REQUIRED)

# Define executable and source files
add_executable(udp-listener
    ${PROJECT_ROOT}/src/main.cpp
    ${PROJECT_ROOT}/src/udp_listener.cpp
    ${PROJECT_ROOT}/src/serial_com.cpp  # Ensure this file uses boost::asio for serial
    ${PROJECT_ROOT}/src/hid_handler.cpp
    ${PROJECT_ROOT}/src/json_config.cpp
    ${PROJECT_ROOT}/src/utils.cpp
)

# Include directories for dependencies
target_include_directories(udp-listener PRIVATE
    ${PROJECT_ROOT}/include
    ${Boost_INCLUDE_DIRS}
    ${nlohmann_json_INCLUDE_DIRS}
)

# Link necessary libraries
target_link_libraries(udp-listener
    Boost::asio
    CURL::libcurl
)
