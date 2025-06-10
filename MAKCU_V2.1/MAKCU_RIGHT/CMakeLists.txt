# For more information about the ESP-IDF build system, visit:
# https://docs.espressif.com/projects/esp-idf/en/latest/api-guides/build-system.html

# The following lines are required for ESP-IDF's build system
cmake_minimum_required(VERSION 3.16)

# Include the project CMake from ESP-IDF
include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# Define the project name
project(cherryusb_oct)

# Specify the extra component directories (like cherryusb and others)
set(EXTRA_COMPONENT_DIRS "components")

# Force CMake to include the CherryUSB component
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/components/cherryusb")

# Ensure that custom components like Xbox and CherryUSB are linked
add_compile_definitions(CONFIG_CHERRYUSB_HOST_HID CONFIG_CHERRYUSB_HOST)


# Get the root folder name and use it for the merged binary filename
get_filename_component(ROOT_FOLDER_NAME ${CMAKE_SOURCE_DIR} NAME)

