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

project(MS_02_Team_25_Code C CXX ASM)

# Initialise the Raspberry Pi Pico SDK
pico_sdk_init()

# Which test in tests/main_test.cpp to build (see the list at the top of that file).
# Change here or with: cmake -DTEST_MODE=2 ..
set(TEST_MODE 6 CACHE STRING "MS2 test mode to build")

add_executable(MS_02_Team_25_Code
        tests/main_test.cpp
        drivers/rgb_led.cpp
        drivers/buzzer.cpp
        drivers/button.cpp
        drivers/limit_switch.cpp
        drivers/servo.cpp
        drivers/motor_l298n.cpp
)

target_compile_definitions(MS_02_Team_25_Code PRIVATE TEST_MODE=${TEST_MODE})

pico_set_program_name(MS_02_Team_25_Code "MS_02_Team_25_Code")
pico_set_program_version(MS_02_Team_25_Code "0.1")

# Debug output over USB serial
pico_enable_stdio_uart(MS_02_Team_25_Code 0)
pico_enable_stdio_usb(MS_02_Team_25_Code 1)

target_include_directories(MS_02_Team_25_Code PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/include
        ${CMAKE_CURRENT_LIST_DIR}/drivers
)

target_link_libraries(MS_02_Team_25_Code
        pico_stdlib
        hardware_pwm
        hardware_gpio
        hardware_timer
        hardware_clocks
        hardware_irq
        hardware_sync
)

pico_add_extra_outputs(MS_02_Team_25_Code)
