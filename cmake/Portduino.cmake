# Include Portduino native framework
message(STATUS "Fetching Portduino ...")
FetchContent_Declare(
    Portduino
    GIT_REPOSITORY "https://github.com/mverch67/framework-portduino"
    # renovate: datasource=git-refs depName=mverch67/framework-portduino packageName=https://github.com/mverch67/framework-portduino gitBranch=master
    GIT_TAG  "ce0ed7e9c62f3082b30ee9a5c369f30c1e55194a"
)
FetchContent_MakeAvailable(Portduino)
target_sources(Portduino PRIVATE
    ${portduino_SOURCE_DIR}/cores/portduino/PortduinoGPIO.cpp
    ${portduino_SOURCE_DIR}/cores/portduino/logging.cpp
    ${portduino_SOURCE_DIR}/cores/portduino/FS/FS.cpp
    ${portduino_SOURCE_DIR}/cores/portduino/FS/PortduinoFS.cpp
    ${portduino_SOURCE_DIR}/cores/portduino/FS/vfs_api.cpp
    # EthClient uses Portduino's WiFiClient based socket, so its implementation
    # has to be part of the native build (the headers were included already)
    ${portduino_SOURCE_DIR}/libraries/WiFi/src/WiFi.cpp
    ${portduino_SOURCE_DIR}/libraries/WiFi/src/WiFiClient.cpp
    ${portduino_SOURCE_DIR}/libraries/WiFi/src/WiFiServer.cpp
    ${portduino_SOURCE_DIR}/libraries/WiFi/src/WiFiUdp.cpp
)
# the WiFi sources include "utility/*.h" relative to their own src dir, which is
# only on the include path for the parent project
target_include_directories(Portduino PRIVATE ${portduino_SOURCE_DIR}/libraries/WiFi/src)
include_directories(${portduino_SOURCE_DIR}/cores/portduino)
include_directories(${portduino_SOURCE_DIR}/cores/portduino/FS)
include_directories(${portduino_SOURCE_DIR}/cores/arduino)
include_directories(${portduino_SOURCE_DIR}/libraries/SPI/src)
include_directories(${portduino_SOURCE_DIR}/libraries/Wire/src)
include_directories(${portduino_SOURCE_DIR}/libraries/WiFi/src)
include_directories(${portduino_SOURCE_DIR}/ArduinoCore-API/api)

# Specify source files for Portduino
file(GLOB_RECURSE PORTDUINO_SOURCES
    ${portduino_SOURCE_DIR}/cores/portduino/*.c*
    ${portduino_SOURCE_DIR}/cores/portduino/linux/*.c*
    ${portduino_SOURCE_DIR}/cores/portduino/linux/gpio/*.c*
    ${portduino_SOURCE_DIR}/cores/portduino/FS/*.c*
    ${portduino_SOURCE_DIR}/cores/portduino/simulated/*.c*
    ${portduino_SOURCE_DIR}/cores/arduino/*.c*
    ${portduino_SOURCE_DIR}/ArduinoCore-API/api/*.c*
)
