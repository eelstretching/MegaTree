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

# Builds for the universal-strip-controller board (a custom RP2350B design).
# Its board header lives with that project's firmware rather than being
# copied here, so the two can't drift apart. The prototype breakout's header
# (waveshare_core2350b_prototype) is in the same directory.
set(USC_FIRMWARE_PATH ${CMAKE_CURRENT_LIST_DIR}/../universal-strip-controller/firmware
    CACHE PATH "Path to the universal-strip-controller firmware directory")
#
# MegaTree and NewYear also build for the LED processor board
# (-DPICO_BOARD=led_processor_board, or the "LED processor board" preset in
# CMakePresets.json), whose header lives in its own repo's firmware.
set(LPB_FIRMWARE_PATH ${CMAKE_CURRENT_LIST_DIR}/../led-processor-board/firmware
    CACHE PATH "Path to the led-processor-board firmware directory")
set(PICO_BOARD_HEADER_DIRS ${USC_FIRMWARE_PATH}/boards ${LPB_FIRMWARE_PATH}/boards)
# Lets board headers #include "boards/other.h" (see the note in the
# universal-strip-controller firmware's CMakeLists.txt).
include_directories(${USC_FIRMWARE_PATH})
set(PICO_BOARD universal_strip_controller CACHE STRING "Board type")

# Pull in Raspberry Pi Pico SDK (must be before project)
include(pico_sdk_import.cmake)

project(MegaTree C CXX ASM)

# Initialise the Raspberry Pi Pico SDK
pico_sdk_init()

# The PicoLEDs animation library, from its checkout next to this one.
set(PICOLEDS_PATH ${CMAKE_CURRENT_LIST_DIR}/../PicoLEDs CACHE PATH
    "Path to a PicoLEDs checkout")
add_subdirectory(${PICOLEDS_PATH}/src ${CMAKE_BINARY_DIR}/PicoLEDs)
# PicoLEDs' headers don't build cleanly under -Wall -Wextra, which the
# StatusLights driver uses, so treat them as system headers.
get_target_property(PICOLEDS_INCLUDES PicoLEDs INTERFACE_INCLUDE_DIRECTORIES)
set_target_properties(PicoLEDs PROPERTIES
    INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${PICOLEDS_INCLUDES}")

# The board's status lights driver, from the universal-strip-controller firmware.
add_subdirectory(${USC_FIRMWARE_PATH}/drivers/status_lights ${CMAKE_BINARY_DIR}/status_lights)

# The DS3231 driver uses the SDK's datetime_t, which is only built in on the
# RP2040 unless we ask for it (the universal-strip-controller firmware does
# the same).
add_compile_definitions(PICO_INCLUDE_RTC_DATETIME=1)

# The board's DS3231 RTC driver, from the universal-strip-controller firmware.
add_subdirectory(${USC_FIRMWARE_PATH}/drivers/ds3231 ${CMAKE_BINARY_DIR}/ds3231)

# Leaping arches: the Arch and Archimation classes.
add_subdirectory(arches)

# The New Year's Eve countdown show.
add_subdirectory(newyear)

# The star tree topper: the Topper class and its animations.
add_subdirectory(topper)

# Add executable. Default name is the project name, version 0.1

add_executable(MegaTree MegaTree.cpp)

pico_set_program_name(MegaTree "MegaTree")
pico_set_program_version(MegaTree "0.1")

# Modify the below lines to enable/disable output over UART/USB
pico_enable_stdio_uart(MegaTree 1)
pico_enable_stdio_usb(MegaTree 1)

# Add the standard library to the build
target_link_libraries(MegaTree
    PicoLEDs
    usc_status_lights
    pico_stdlib
)

# Add the standard include files to the build
target_include_directories(MegaTree PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
)

pico_add_extra_outputs(MegaTree)

# A demo of the leaping arch Archimations on a single output.
add_executable(LeapingArches LeapingArches.cpp)
pico_set_program_name(LeapingArches "LeapingArches")
pico_set_program_version(LeapingArches "0.1")
pico_enable_stdio_uart(LeapingArches 1)
pico_enable_stdio_usb(LeapingArches 1)
target_link_libraries(LeapingArches
    Arches
    pico_stdlib
)
pico_add_extra_outputs(LeapingArches)

# Steps through the arch patterns by hand (n/p, auto-advance, brightness over
# USB serial) on one group of three two-strand arches, with no show schedule,
# to try out the arches as they're wired.
add_executable(ArchPatternTest ArchPatternTest.cpp)
pico_set_program_name(ArchPatternTest "ArchPatternTest")
pico_set_program_version(ArchPatternTest "0.1")
pico_enable_stdio_uart(ArchPatternTest 1)
pico_enable_stdio_usb(ArchPatternTest 1)
target_link_libraries(ArchPatternTest
    Arches
    pico_stdlib
)
pico_add_extra_outputs(ArchPatternTest)

# Checks the mini tree's wiring (7 zig-zag strands of 200, 28 columns): walks
# a comet up each column in turn, or lights one column or strand at a time,
# over USB serial. No clock or radio.
add_executable(MiniTreeCheck MiniTreeCheck.cpp)
pico_set_program_name(MiniTreeCheck "MiniTreeCheck")
pico_set_program_version(MiniTreeCheck "0.1")
pico_enable_stdio_uart(MiniTreeCheck 1)
pico_enable_stdio_usb(MiniTreeCheck 1)
target_link_libraries(MiniTreeCheck
    PicoLEDs
    pico_stdlib
)
pico_add_extra_outputs(MiniTreeCheck)

# The New Year's Eve countdown, as its own firmware.
add_executable(NewYear NewYear.cpp)
pico_set_program_name(NewYear "NewYear")
pico_set_program_version(NewYear "0.1")
pico_enable_stdio_uart(NewYear 1)
pico_enable_stdio_usb(NewYear 1)
target_link_libraries(NewYear
    NewYearShow
    PicoLEDs
    usc_status_lights
    usc_ds3231
    hardware_i2c
    pico_stdlib
)
pico_add_extra_outputs(NewYear)

# A demo of the star topper animations on a single output.
add_executable(StarTopper StarTopper.cpp)
pico_set_program_name(StarTopper "StarTopper")
pico_set_program_version(StarTopper "0.1")
pico_enable_stdio_uart(StarTopper 1)
pico_enable_stdio_usb(StarTopper 1)
target_link_libraries(StarTopper
    Topper
    pico_stdlib
)
pico_add_extra_outputs(StarTopper)

# The coordinated Christmas show (show/, ShowTree.cpp, ShowArches.cpp). The
# props need a radio for NTP, and the tree needs the processor board's 32
# outputs, so they're built for boards with a CYW43 (the LED processor board,
# the Pico 2 W).
if(PICO_CYW43_SUPPORTED)
    add_subdirectory(show)

    if(PICO_BOARD STREQUAL "led_processor_board")
        add_executable(ShowTree ShowTree.cpp)
        pico_set_program_name(ShowTree "ShowTree")
        pico_set_program_version(ShowTree "0.1")
        pico_enable_stdio_uart(ShowTree 1)
        pico_enable_stdio_usb(ShowTree 1)
        target_link_libraries(ShowTree ShowTreeAnimator pico_stdlib)
        show_ota(ShowTree showtree)
        pico_add_extra_outputs(ShowTree)
    endif()

    # The mini tree: 7 zig-zag strands of 200 (one tree in 2026).
    add_executable(ShowMiniTree ShowMiniTree.cpp)
    pico_set_program_name(ShowMiniTree "ShowMiniTree")
    pico_set_program_version(ShowMiniTree "0.1")
    pico_enable_stdio_uart(ShowMiniTree 1)
    pico_enable_stdio_usb(ShowMiniTree 1)
    target_link_libraries(ShowMiniTree ShowTreeAnimator pico_stdlib)
    show_ota(ShowMiniTree minitree)
    pico_add_extra_outputs(ShowMiniTree)

    # One firmware per group of three arches: group 1 is arches 1-3 (from
    # the left, seen from the street), group 2 arches 4-6.
    foreach(group 1 2)
        add_executable(ShowArches${group} ShowArches.cpp)
        pico_set_program_name(ShowArches${group} "ShowArches${group}")
        pico_set_program_version(ShowArches${group} "0.1")
        pico_enable_stdio_uart(ShowArches${group} 1)
        pico_enable_stdio_usb(ShowArches${group} 1)
        target_compile_definitions(ShowArches${group} PRIVATE SHOW_ARCH_GROUP=${group})
        target_link_libraries(ShowArches${group} ShowArchAnimator pico_stdlib)
        show_ota(ShowArches${group} arches${group})
        pico_add_extra_outputs(ShowArches${group})
    endforeach()
endif()

# Lights the star topper's pixels one at a time in wire order, ring colors and
# serial controls, to check every pixel is in the right place on the star.
# Boots on GP35 on the processor board.
add_executable(TopperOrder TopperOrder.cpp)
pico_set_program_name(TopperOrder "TopperOrder")
pico_set_program_version(TopperOrder "0.1")
pico_enable_stdio_uart(TopperOrder 1)
pico_enable_stdio_usb(TopperOrder 1)
target_link_libraries(TopperOrder
    PicoLEDs
    pico_stdlib
)
pico_add_extra_outputs(TopperOrder)

# The same, for the mini tree's 19" 2 row star on output 8 (GP7).
add_executable(TopperOrderMini TopperOrder.cpp)
pico_set_program_name(TopperOrderMini "TopperOrderMini")
pico_set_program_version(TopperOrderMini "0.1")
pico_enable_stdio_uart(TopperOrderMini 1)
pico_enable_stdio_usb(TopperOrderMini 1)
target_compile_definitions(TopperOrderMini PRIVATE MINI_STAR=1)
target_link_libraries(TopperOrderMini
    PicoLEDs
    pico_stdlib
)
pico_add_extra_outputs(TopperOrderMini)
