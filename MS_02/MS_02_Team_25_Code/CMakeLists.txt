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

# test to build, see top of tests/main_test.cpp
set(TEST_MODE 6 CACHE STRING "MS2 test mode to build")

add_executable(MS_02_Team_25_Code
        tests/main_test.cpp
        drivers/rgb_led.cpp
        drivers/buzzer.cpp
        drivers/button.cpp
        drivers/limit_switch.cpp
        drivers/servo.cpp
        drivers/motor_l298n.cpp
        drivers/mic_max9814.cpp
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
        hardware_adc
        hardware_dma
)

pico_add_extra_outputs(MS_02_Team_25_Code)

# ---------------------------------------------------------------------------
# voice_car: AI twist firmware (keyword spotting + game).
# Only built once the Edge Impulse C++ export is unzipped into EI_DIR.
set(EI_DIR ${CMAKE_CURRENT_LIST_DIR}/third_party/edge-impulse CACHE PATH "Edge Impulse export folder")
option(KWS_DEMO "voice_car: only show heard words on the LED (no game, no motors)" OFF)

if(EXISTS ${EI_DIR}/edge-impulse-sdk)
    add_executable(voice_car
            app/main.cpp
            app/car_state_machine.cpp
            ai/kws.cpp
            drivers/rgb_led.cpp
            drivers/buzzer.cpp
            drivers/button.cpp
            drivers/limit_switch.cpp
            drivers/servo.cpp
            drivers/motor_l298n.cpp
            drivers/mic_max9814.cpp
    )

    # same set of sources as Edge Impulse's own Pico example
    file(GLOB_RECURSE EI_SOURCES
            ${EI_DIR}/edge-impulse-sdk/*.cpp
            ${EI_DIR}/edge-impulse-sdk/*.cc
            ${EI_DIR}/edge-impulse-sdk/*.c
            ${EI_DIR}/tflite-model/*.cpp
    )
    target_sources(voice_car PRIVATE ${EI_SOURCES})

    target_compile_definitions(voice_car PRIVATE
            KWS_DEMO=$<BOOL:${KWS_DEMO}>
            EIDSP_QUANTIZE_FILTERBANK=0
            EI_CLASSIFIER_TFLITE_ENABLE_CMSIS_NN=0
            ARM_MATH_LOOPUNROLL
    )

    target_include_directories(voice_car PRIVATE
            ${CMAKE_CURRENT_LIST_DIR}/include
            ${CMAKE_CURRENT_LIST_DIR}/drivers
            ${CMAKE_CURRENT_LIST_DIR}/ai
            ${CMAKE_CURRENT_LIST_DIR}/app
            ${EI_DIR}
            ${EI_DIR}/tflite-model
            ${EI_DIR}/model-parameters
    )

    target_link_libraries(voice_car
            pico_stdlib
            pico_multicore
            hardware_pwm
            hardware_gpio
            hardware_timer
            hardware_clocks
            hardware_irq
            hardware_sync
            hardware_adc
            hardware_dma
    )

    pico_set_program_name(voice_car "voice_car")
    pico_enable_stdio_uart(voice_car 0)
    pico_enable_stdio_usb(voice_car 1)
    pico_add_extra_outputs(voice_car)
else()
    message(STATUS "voice_car skipped: no Edge Impulse export in ${EI_DIR}")
endif()
