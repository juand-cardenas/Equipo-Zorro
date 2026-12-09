# Generated Cmake Pico project file

cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Initialise pico_sdk from installed location
# (note this can come from environment, CMake cache etc)

# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
set(PICO_BOARD pico_w CACHE STRING "Board type")

# Pull in Raspberry Pi Pico SDK (must be before project)
include(pico_sdk_import.cmake)

project(Prueba_de_sensores C CXX ASM)

# Initialise the Raspberry Pi Pico SDK
pico_sdk_init()

# Add executable. Default name is the project name, version 0.1

add_executable(Prueba_de_sensores
    src/Prueba_de_sensores.c
    drivers/I2C_driver.c
    drivers/i2c_sync.c
    drivers/SPI_driver.c
    devices/GUVA-S12SD.c
    devices/modulo_MH_RD.c
    devices/CA_BME280_temp_hume.c
    devices/DS3231_Reloj.c
    devices/anemometro.c
    devices/veleta.c
    storage/microSD.c
    storage/logger_sd.c
    storage/wifi_nodered.c
    terceros/ff.c
    terceros/diskio.c
    terceros/dhcpserver.c
)

pico_set_program_name(Prueba_de_sensores "Prueba_de_sensores")
pico_set_program_version(Prueba_de_sensores "0.1")

# Modify the below lines to enable/disable output over UART/USB
pico_enable_stdio_uart(Prueba_de_sensores 0)
pico_enable_stdio_usb(Prueba_de_sensores 1)

# Add the standard library to the build
target_link_libraries(Prueba_de_sensores
    pico_stdlib
    pico_flash
    hardware_adc
    hardware_i2c
    hardware_sync
    hardware_spi
    hardware_irq
    hardware_timer
    hardware_flash
    hardware_watchdog
    pico_cyw43_arch_lwip_threadsafe_background
)

# Add the standard include files to the build
target_include_directories(Prueba_de_sensores PRIVATE
	${CMAKE_CURRENT_LIST_DIR}/src
	${CMAKE_CURRENT_LIST_DIR}/drivers
    	${CMAKE_CURRENT_LIST_DIR}/devices
    	${CMAKE_CURRENT_LIST_DIR}/storage
    	${CMAKE_CURRENT_LIST_DIR}/terceros
)

pico_add_extra_outputs(Prueba_de_sensores)

