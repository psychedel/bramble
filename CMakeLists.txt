# SPDX-License-Identifier: GPL-3.0-only
cmake_minimum_required(VERSION 3.20)

project(bramble C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# The picoTracker Advance firmware checkout the engine is built from: release
# v4.0-beta1 with engine/firmware-keyboard.patch applied (see the README).
set(PT_FIRMWARE_DIR "${CMAKE_CURRENT_LIST_DIR}/../advance-firmware"
    CACHE PATH "picoTracker Advance firmware checkout")
get_filename_component(PT_FIRMWARE_DIR "${PT_FIRMWARE_DIR}" ABSOLUTE)
if(NOT EXISTS "${PT_FIRMWARE_DIR}/sources/Application/Player/Player.cpp")
  message(FATAL_ERROR "PT_FIRMWARE_DIR does not point at the firmware: ${PT_FIRMWARE_DIR}")
endif()
if(NOT EXISTS "${PT_FIRMWARE_DIR}/sources/Application/Views/BaseClasses/KeyInput.h")
  message(FATAL_ERROR "The firmware lacks the keyboard patch: apply engine/firmware-keyboard.patch in ${PT_FIRMWARE_DIR}")
endif()

# The firmware's LCD driver for this panel; the engine links it in.
set(PT_DISPLAY_HOST "${CMAKE_CURRENT_LIST_DIR}/src/CbDisplay.cpp")
add_subdirectory(engine)

add_executable(bramble
  src/main.cpp
  src/Keys.cpp
  src/Led.cpp
  src/Pane.cpp
  src/Pcm.cpp
  src/Screen.cpp
  src/Script.cpp
  src/Sound.cpp
)
target_compile_options(bramble PRIVATE -Wall)
find_package(Threads REQUIRED)
target_link_libraries(bramble PRIVATE ptcore Threads::Threads)
