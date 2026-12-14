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

# ---------------------------------------------------------------------------
# voice_car: the game firmware. FreeRTOS SMP; voice commands arrive from the
# laptop (voice_recognition/voice_bridge.py) over the phone hotspot (UDP),
# or typed over USB serial.
add_executable(voice_car
        app/main.cpp
        app/car_state_machine.cpp
        app/supervisor_task.cpp
        app/drive_task.cpp
        app/feedback_task.cpp
        app/input_task.cpp
        app/net_task.cpp
        app/console.cpp
        app/voice_cmd.cpp
        app/log.cpp
        app/rtos_objects.cpp
        drivers/rgb_led.cpp
        drivers/buzzer.cpp
        drivers/button.cpp
        drivers/limit_switch.cpp
        drivers/servo.cpp
        drivers/motor_l298n.cpp
)

# include/ holds FreeRTOSConfig.h and lwipopts.h
target_include_directories(voice_car PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/include
        ${CMAKE_CURRENT_LIST_DIR}/drivers
        ${CMAKE_CURRENT_LIST_DIR}/app
)

# the name the car shows in the phone's hotspot client list
target_compile_definitions(voice_car PRIVATE CYW43_HOST_NAME="team25-car")

target_link_libraries(voice_car
        pico_stdlib
        pico_cyw43_arch_lwip_sys_freertos   # wifi + lwIP running as FreeRTOS tasks
        FreeRTOS-Kernel-Heap4               # FreeRTOS SMP + heap_4
        hardware_pwm
        hardware_gpio
        hardware_timer
        hardware_clocks
        hardware_irq
)

pico_set_program_name(voice_car "voice_car")
pico_enable_stdio_uart(voice_car 0)
pico_enable_stdio_usb(voice_car 1)
pico_add_extra_outputs(voice_car)
