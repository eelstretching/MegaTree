# The coordinated Christmas show: the schedule every prop shares, the time
# keeping on core 1 (DS3231 + NTP over WiFi), and the animators that play the
# schedule on the tree, topper and arches. See README.md.

# WiFi details for NTP, kept out of git. Any one of:
#   - show/wifi_secrets.cmake (gitignored), containing
#       set(SHOW_WIFI_SSID "myssid")
#       set(SHOW_WIFI_PASSWORD "mypassword")
#   - SHOW_WIFI_SSID / SHOW_WIFI_PASSWORD environment variables
#   - cmake -DSHOW_WIFI_SSID=... -DSHOW_WIFI_PASSWORD=...
# With no SSID the props go by their DS3231s alone.
include(${CMAKE_CURRENT_LIST_DIR}/wifi_secrets.cmake OPTIONAL)
if(NOT DEFINED SHOW_WIFI_SSID)
    set(SHOW_WIFI_SSID "$ENV{SHOW_WIFI_SSID}")
endif()
if(NOT DEFINED SHOW_WIFI_PASSWORD)
    set(SHOW_WIFI_PASSWORD "$ENV{SHOW_WIFI_PASSWORD}")
endif()
set(SHOW_WIFI_SSID "${SHOW_WIFI_SSID}" CACHE STRING "WiFi SSID the show props use for NTP")
set(SHOW_WIFI_PASSWORD "${SHOW_WIFI_PASSWORD}" CACHE STRING "WiFi password for SHOW_WIFI_SSID")

# Home Assistant over MQTT (show/include/HomeAssistant.h), also kept out of
# git, the same three ways, e.g. in show/wifi_secrets.cmake:
#   set(SHOW_MQTT_HOST "192.168.1.20")   # the broker's IP address (Home
#                                        # Assistant's Mosquitto add-on)
#   set(SHOW_MQTT_USER "picoleds")       # a Home Assistant user, if the
#   set(SHOW_MQTT_PASSWORD "...")        # broker wants a login
#   set(SHOW_MQTT_PORT 1883)             # (the default)
# With no SHOW_MQTT_HOST (or no WiFi) there's no MQTT.
foreach(v HOST USER PASSWORD PORT)
    if(NOT DEFINED SHOW_MQTT_${v})
        set(SHOW_MQTT_${v} "$ENV{SHOW_MQTT_${v}}")
    endif()
endforeach()
if(SHOW_MQTT_PORT STREQUAL "")
    set(SHOW_MQTT_PORT 1883)
endif()
set(SHOW_MQTT_HOST "${SHOW_MQTT_HOST}" CACHE STRING "Home Assistant's MQTT broker (IP address or DNS name)")
set(SHOW_MQTT_PORT "${SHOW_MQTT_PORT}" CACHE STRING "The MQTT broker's port")
set(SHOW_MQTT_USER "${SHOW_MQTT_USER}" CACHE STRING "MQTT user name")
set(SHOW_MQTT_PASSWORD "${SHOW_MQTT_PASSWORD}" CACHE STRING "MQTT password")
if(NOT SHOW_MQTT_PORT MATCHES "^[0-9]+$")
    message(FATAL_ERROR "SHOW_MQTT_PORT must be a number, not '${SHOW_MQTT_PORT}'")
endif()

# -DSHOW_RTC=OFF leaves the DS3231 alone entirely (the time comes from NTP
# alone), for a prop whose RTC is misbehaving.
option(SHOW_RTC "Show props read their DS3231" ON)

# The schedule itself: plain C++, also built on a computer by show/test.
add_library(ShowSchedule src/ShowSchedule.cpp)
target_include_directories(ShowSchedule PUBLIC ${CMAKE_CURRENT_LIST_DIR}/include)

# Which commit a firmware was built from, for its status: a header rewritten
# (only when it changes) at every build, not just at configure time.
set(SHOW_VERSION_H ${CMAKE_CURRENT_BINARY_DIR}/generated/show_version.h)
add_custom_target(ShowVersionHeader
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_CURRENT_LIST_DIR}/..
            -DOUT=${SHOW_VERSION_H} -P ${CMAKE_CURRENT_LIST_DIR}/cmake/ShowVersion.cmake
    BYPRODUCTS ${SHOW_VERSION_H}
    COMMENT "Show: build version")

# Time keeping and the director.
add_library(Show src/ShowTime.cpp src/ShowDirector.cpp src/ShowLog.cpp src/ShowRemote.cpp
            src/HomeAssistant.cpp)
target_compile_options(Show PRIVATE -Wall -Wextra)
add_dependencies(Show ShowVersionHeader)
target_include_directories(Show PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
if(NOT SHOW_RTC)
    target_compile_definitions(Show PRIVATE SHOW_NO_RTC=1)
endif()
target_include_directories(Show PUBLIC ${CMAKE_CURRENT_LIST_DIR}/include)
target_link_libraries(Show PUBLIC
    ShowSchedule
    ds3231
    hardware_i2c
    pico_multicore
    pico_stdlib
    pico_stdio_usb
)
if(SHOW_WIFI_SSID STREQUAL "")
    message(STATUS "Show: no SHOW_WIFI_SSID, so no NTP; the props go by their DS3231s")
    target_compile_definitions(Show PRIVATE SHOW_WIFI=0)
else()
    message(STATUS "Show: NTP over WiFi ${SHOW_WIFI_SSID}")
    # The SSID and password go into a generated header as C strings, with
    # backslashes and quotes escaped, rather than as -D definitions, where a
    # ; splits the value and quotes and backslashes get mangled on the way
    # through CMake and the shell.
    foreach(v WIFI_SSID WIFI_PASSWORD MQTT_HOST MQTT_USER MQTT_PASSWORD)
        set(s "${SHOW_${v}}")
        string(REPLACE "\\" "\\\\" s "${s}")
        string(REPLACE "\"" "\\\"" s "${s}")
        set(SHOW_${v}_C "${s}")
    endforeach()
    configure_file(${CMAKE_CURRENT_LIST_DIR}/wifi_secrets.h.in
                   ${CMAKE_CURRENT_BINARY_DIR}/generated/wifi_secrets.h @ONLY)
    target_include_directories(Show PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
    target_compile_definitions(Show PRIVATE SHOW_WIFI=1)
    target_link_libraries(Show PUBLIC pico_cyw43_arch_lwip_poll)
    if(SHOW_MQTT_HOST STREQUAL "")
        message(STATUS "Show: no SHOW_MQTT_HOST, so no Home Assistant (MQTT)")
        target_compile_definitions(Show PRIVATE SHOW_MQTT=0)
    else()
        message(STATUS "Show: Home Assistant over MQTT, broker ${SHOW_MQTT_HOST}:${SHOW_MQTT_PORT}")
        target_compile_definitions(Show PRIVATE SHOW_MQTT=1)
        target_link_libraries(Show PRIVATE pico_lwip_mqtt)
    endif()
endif()

# Over-the-air updates (show/OTA.md): processor board WiFi builds only, since
# they need the WiFi and the 16 MB flash's A/B partition table. The update
# library is the processor board's (led-processor-board/firmware/drivers/ota).
if(NOT SHOW_WIFI_SSID STREQUAL "" AND PICO_BOARD STREQUAL "led_processor_board")
    set(SHOW_OTA ON)
    add_subdirectory(${LPB_FIRMWARE_PATH}/drivers/ota ${CMAKE_BINARY_DIR}/ota)
    target_compile_definitions(Show PRIVATE SHOW_OTA=1)
    target_link_libraries(Show PRIVATE ota pico_lwip_mdns)
    message(STATUS "Show: over-the-air updates on (port 4242, <prop>.local)")
else()
    set(SHOW_OTA OFF)
    message(STATUS "Show: no over-the-air updates (needs WiFi and the processor board)")
endif()
set(SHOW_OTA ${SHOW_OTA} PARENT_SCOPE)
#
# WiFi builds without OTA (the budget board's Pico 2 W) still answer to
# <prop>.local, for show/cmd.py and nc.
if(NOT SHOW_WIFI_SSID STREQUAL "" AND NOT SHOW_OTA)
    set(SHOW_MDNS ON)
    target_compile_definitions(Show PRIVATE SHOW_MDNS=1)
    target_link_libraries(Show PRIVATE pico_lwip_mdns)
    message(STATUS "Show: answers to <prop>.local (mDNS), no OTA")
else()
    set(SHOW_MDNS OFF)
endif()
set(SHOW_MDNS ${SHOW_MDNS} PARENT_SCOPE)
# show_ota(target name): sets a show firmware up for over-the-air updates, if
# this build has them. It answers to <name>.local and labels its image with
# the target's name (e.g. ShowTree), which show/push.py checks before a push.
#
# It makes two images of the firmware:
#   <target>.uf2      a plain image, for loading over USB. It runs straight
#                     away, like any other firmware.
#   <target>_ota.uf2  the same firmware as a "try before you buy" image, for
#                     show/push.py. After a push the bootrom runs it as a trial
#                     and rolls it back unless it commits within 16.7 s, which
#                     it does once it's on WiFi with its update server up.
# A trial loaded over USB has to commit before it has joined WiFi, and that
# commit (a flash write with core 0 paused) left the WiFi join that followed
# stuck, 0 times out of 7 on the bench board, against 5 out of 5 for a plain
# image. Hence a plain image for USB.
#
# A board on the bench running a lawn prop's firmware would answer to the
# same name as the prop: -DSHOW_OTA_NAME_SUFFIX=-bench makes it
# showtree-bench.local and so on instead.
set(SHOW_OTA_NAME_SUFFIX "" CACHE STRING
    "Added to every prop's network name (e.g. -bench for a bench board)")
#
# In a WiFi build without OTA (the budget board) it only gives the firmware
# its network name, <name>.local.

function(show_ota target name)
    if(NOT SHOW_OTA AND NOT SHOW_MDNS)
        return()
    endif()
    set(name "${name}${SHOW_OTA_NAME_SUFFIX}")
    set(src ${CMAKE_CURRENT_BINARY_DIR}/${target}_ota_name.cpp)
    file(WRITE ${src}.in
        "// Generated by show_ota() in show/CMakeLists.txt.\n"
        "namespace show {\n"
        "extern const char kOtaName[] = \"${name}\";\n"
        "extern const char kOtaLabelTag[] = \"OTA_LABEL=${target};\";\n"
        "}\n")
    configure_file(${src}.in ${src} COPYONLY)
    target_sources(${target} PRIVATE ${src})
    if(NOT SHOW_OTA)
        return()  # Just the name: no pushed image without OTA.
    endif()
    #
    # The pushed image: the same sources, libraries and settings, as TBYB.
    get_target_property(dir ${target} SOURCE_DIR)
    get_target_property(sources ${target} SOURCES)
    get_target_property(libs ${target} LINK_LIBRARIES)
    get_target_property(defs ${target} COMPILE_DEFINITIONS)
    get_target_property(incs ${target} INCLUDE_DIRECTORIES)
    get_target_property(opts ${target} COMPILE_OPTIONS)
    set(abs_sources "")
    foreach(f ${sources})
        if(NOT IS_ABSOLUTE ${f})
            set(f ${dir}/${f})
        endif()
        list(APPEND abs_sources ${f})
    endforeach()
    add_executable(${target}_ota ${abs_sources})
    target_link_libraries(${target}_ota ${libs})
    if(defs)
        target_compile_definitions(${target}_ota PRIVATE ${defs})
    endif()
    if(incs)
        target_include_directories(${target}_ota PRIVATE ${incs})
    endif()
    if(opts)
        target_compile_options(${target}_ota PRIVATE ${opts})
    endif()
    target_compile_definitions(${target}_ota PRIVATE PICO_CRT0_IMAGE_TYPE_TBYB=1)
    pico_set_program_name(${target}_ota "${target}")
    pico_enable_stdio_uart(${target}_ota 1)
    pico_enable_stdio_usb(${target}_ota 1)
    pico_add_extra_outputs(${target}_ota)
endfunction()

# The Swirl scene's band colors and the Leap scenes' fresh colors, shared by
# the trees and the arches.
add_library(ShowBands src/BandColors.cpp src/LeapColors.cpp)
target_link_libraries(ShowBands PUBLIC Show PicoLEDs)
target_compile_options(ShowBands PRIVATE -Wall -Wextra)

add_library(ShowTreeAnimator src/ShowTreeAnimator.cpp src/TreeGreetings.cpp
            src/SweepingBands.cpp src/Menorah.cpp src/SantaFlight.cpp
            src/CitgoScene.cpp src/SantaFaceScene.cpp src/Sprinkle.cpp
            src/ArcadeScene.cpp src/NewYearScene.cpp)
target_link_libraries(ShowTreeAnimator PUBLIC Show ShowBands PicoLEDs Topper)
target_compile_options(ShowTreeAnimator PRIVATE -Wall -Wextra)

add_library(ShowArchAnimator src/ShowArchAnimator.cpp src/ArchBands.cpp)
target_link_libraries(ShowArchAnimator PUBLIC Show ShowBands Arches)
target_compile_options(ShowArchAnimator PRIVATE -Wall -Wextra)
