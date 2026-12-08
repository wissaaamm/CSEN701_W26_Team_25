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

project(MS_03_Team_25_Code C CXX ASM)

# Initialise the Raspberry Pi Pico SDK
pico_sdk_init()

# FreeRTOS kernel (Raspberry Pi fork, trimmed copy in third_party so the code builds anywhere)
set(FREERTOS_KERNEL_PATH ${CMAKE_CURRENT_LIST_DIR}/third_party/FreeRTOS-Kernel)
include(FreeRTOS_Kernel_import.cmake)

# test to build, see top of tests/main_test.cpp
set(TEST_MODE 6 CACHE STRING "driver test mode to build")

add_executable(MS_03_Team_25_Code
        tests/main_test.cpp
        drivers/rgb_led.cpp
        drivers/buzzer.cpp
        drivers/button.cpp
        drivers/limit_switch.cpp
        drivers/servo.cpp
        drivers/motor_l298n.cpp
)

target_compile_definitions(MS_03_Team_25_Code PRIVATE TEST_MODE=${TEST_MODE})

pico_set_program_name(MS_03_Team_25_Code "MS_03_Team_25_Code")
pico_set_program_version(MS_03_Team_25_Code "0.1")

# Debug output over USB serial
pico_enable_stdio_uart(MS_03_Team_25_Code 0)
pico_enable_stdio_usb(MS_03_Team_25_Code 1)

target_include_directories(MS_03_Team_25_Code PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/include
        ${CMAKE_CURRENT_LIST_DIR}/drivers
)

target_link_libraries(MS_03_Team_25_Code
        pico_stdlib
        hardware_pwm
        hardware_gpio
        hardware_timer
        hardware_clocks
        hardware_irq
        hardware_sync
)

pico_add_extra_outputs(MS_03_Team_25_Code)

# ---------------------------------------------------------------------------
# voice_car: the game firmware. FreeRTOS SMP; voice commands arrive from the
# laptop (voice_recognition/voice_bridge.py) over the Pico W's own wifi (UDP),
# or typed over USB serial.
add_executable(voice_car
        app/main.cpp
        app/car_state_machine.cpp
        app/voice_cmd.cpp
        app/net_task.cpp
        app/console.cpp
        app/log.cpp
        app/rtos_objects.cpp
        drivers/rgb_led.cpp
        drivers/buzzer.cpp
        drivers/button.cpp
        drivers/limit_switch.cpp
        drivers/servo.cpp
        drivers/motor_l298n.cpp
        third_party/dhcpserver/dhcpserver.c
)

# include/ holds FreeRTOSConfig.h and lwipopts.h
target_include_directories(voice_car PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/include
        ${CMAKE_CURRENT_LIST_DIR}/drivers
        ${CMAKE_CURRENT_LIST_DIR}/app
        ${CMAKE_CURRENT_LIST_DIR}/third_party/dhcpserver
)

target_link_libraries(voice_car
        pico_stdlib
        pico_cyw43_arch_lwip_sys_freertos   # wifi + lwIP running as FreeRTOS tasks
        FreeRTOS-Kernel-Heap4               # FreeRTOS SMP + heap_4
        hardware_pwm
        hardware_gpio
        hardware_timer
        hardware_clocks
        hardware_irq
        hardware_sync
)

pico_set_program_name(voice_car "voice_car")
pico_enable_stdio_uart(voice_car 0)
pico_enable_stdio_usb(voice_car 1)
pico_add_extra_outputs(voice_car)
