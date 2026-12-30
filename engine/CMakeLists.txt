# SPDX-License-Identifier: GPL-3.0-only
#
# ptcore: the picoTracker Advance firmware (sequencer, instruments, mixer,
# project persistence and the tracker's own screens) built for Linux,
# plus a host adapter that stands in for the STM32 hardware layer.
#
# Firmware code is GPL-3.0-only / BSD-3-Clause; anything linking ptcore is
# therefore GPL-3.0-only.

set(FW "${PT_FIRMWARE_DIR}/sources")

option(PT_ENABLE_LOGGING "Print firmware Trace output to stderr" OFF)

# --- firmware sources, from its checkout (with the keyboard patch) ---------------------------------

set(FW_GLOB_DIRS
  Application/Audio
  Application/Effects
  Application/Instruments
  Application/Instruments/AdvanceFM6
  Application/Instruments/AdvanceSID
  Application/Mixer
  Application/Model
  Application/Persistency
  Application/Player
  Application/Utils
  Application/Views
  Application/Views/BaseClasses
  Application/Views/ModalDialogs
  Foundation
  Foundation/Services
  Foundation/Variables
  Services/Audio
  Services/Midi
  Services/Midi/ControlSurface
  System/Console
  System/Process
  System/RemoteUI
  System/Timer
  System/io
  UIFramework/BasicDatas
  UIFramework/Interfaces
  UIFramework/SimpleBaseClasses
)

set(FW_SOURCES)
foreach(dir ${FW_GLOB_DIRS})
  file(GLOB dir_sources CONFIGURE_DEPENDS "${FW}/${dir}/*.cpp" "${FW}/${dir}/*.c")
  list(APPEND FW_SOURCES ${dir_sources})
endforeach()

# OpalInstrument and GUIBitmap are leftovers the firmware itself does not
# build; the two template implementation files are #included by their headers.
list(FILTER FW_SOURCES EXCLUDE REGEX
  "/(OpalInstrument|GUIBitmap|T_Factory|T_Singleton)\\.cpp$")

# The engine has its own reader for streamed samples (host/HostStream.cpp).
list(FILTER FW_SOURCES EXCLUDE REGEX "/SampleStreamService\\.cpp$")

list(APPEND FW_SOURCES
  ${FW}/Application/AppWindow.cpp
  ${FW}/Application/Commands/ApplicationCommandDispatcher.cpp
  ${FW}/Application/Commands/EventDispatcher.cpp
  # The hardware sample pool is plain C++ over two static RAM regions; reusing
  # it keeps the 32 MiB + 16 MiB sample budget identical to the device.
  ${FW}/Adapters/adv/system/advSamplePool.cpp
  ${FW}/Adapters/adv/system/assets/error_bitmaps.c
  ${FW}/Adapters/adv/display/text_fonts.c
  ${FW}/Adapters/adv/display/pixel_targets.c
  ${FW}/Externals/braids/analog_oscillator.cc
  ${FW}/Externals/braids/digital_oscillator.cc
  ${FW}/Externals/braids/macro_oscillator.cc
  ${FW}/Externals/braids/quantizer.cc
  ${FW}/Externals/braids/random.cc
  ${FW}/Externals/braids/resources.cc
  ${FW}/Externals/braids/settings.cc
  ${FW}/Externals/SRC/samplerate.c
  ${FW}/Externals/SRC/src_linear.c
  ${FW}/Externals/SRC/src_sinc.c
  ${FW}/Externals/TinyXML2/tinyxml2_printer_only.cpp
  ${FW}/Externals/TinyXML2/tinyxml2adapter.cpp
  ${FW}/Externals/yxml/yxml.c
  ${FW}/Externals/miniz/miniz.c
)

# --- host adapter -----------------------------------------------------------

set(HOST_SOURCES
  host/HostAudio.cpp
  ${PT_DISPLAY_HOST}  # the display host comes from the program that uses the engine
  host/HostFileSystem.cpp
  host/HostMidi.cpp
  host/HostPlatform.cpp
  host/HostRecord.cpp
  host/HostStream.cpp
  host/HostSystem.cpp
  host/HostTimer.cpp
  host/HostWindow.cpp
  src/Engine.cpp
)

add_library(ptcore STATIC ${FW_SOURCES} ${HOST_SOURCES})

# See shims/Adapters/adv/system/boardRevision.h.
set_source_files_properties(${FW}/Adapters/adv/system/advSamplePool.cpp PROPERTIES
  COMPILE_OPTIONS "-include;${CMAKE_CURRENT_LIST_DIR}/shims/Adapters/adv/system/boardRevision.h")

target_include_directories(ptcore
  PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/include
  PRIVATE
    # Shims must come first: they shadow hardware headers (platform.h, tim.h,
    # record.h) that firmware files include by path.
    ${CMAKE_CURRENT_LIST_DIR}/shims
    ${CMAKE_CURRENT_LIST_DIR}/shims/Adapters/adv/platform
    ${CMAKE_CURRENT_LIST_DIR}/host
    ${CMAKE_SOURCE_DIR}/src
    ${FW}
    ${FW}/config
    ${FW}/Externals
    ${FW}/Externals/SRC/include
    ${FW}/Externals/etl/include
    ${FW}/Externals/TinyXML2
    ${FW}/Adapters/adv/system
    ${FW}/Application
    ${FW}/Application/Model
    ${FW}/Application/Persistency
    ${FW}/Application/Instruments
    ${FW}/Application/Player
    ${FW}/Application/Views
    ${FW}/Application/Views/BaseClasses
    ${FW}/Application/Views/ModalDialogs
    ${FW}/Foundation
    ${FW}/Foundation/Services
    ${FW}/Foundation/Variables
    ${FW}/Services/Audio
    ${FW}/Services/Midi
    ${FW}/System/Console
    ${FW}/System/FileSystem
    ${FW}/System/Process
    ${FW}/System/Profiler
    ${FW}/System/RemoteUI
    ${FW}/System/System
    ${FW}/System/Timer
    ${FW}/System/io
    ${FW}/UIFramework/BasicDatas
    ${FW}/UIFramework/Framework
    ${FW}/UIFramework/Interfaces
    ${FW}/UIFramework/SimpleBaseClasses
)

target_compile_definitions(ptcore PRIVATE
  HOST_TEST            # firmware's own switch for off-target builds
  PT_HOST=1
  ENABLE_PROFILING=0
  HAVE_STDBOOL_H
  ENABLE_SINC_FAST_CONVERTER
  ENABLE_SINC_MEDIUM_CONVERTER
  PACKAGE="ptcore"
  VERSION="host"
  $<$<BOOL:${PT_ENABLE_LOGGING}>:ENABLE_LOGGING>
)

target_compile_options(ptcore PRIVATE
  -Wall
  -Wno-format
  -Wno-unused-variable
  -Wno-array-bounds
  -Wno-unused-parameter
  -Wno-missing-field-initializers
  -Wno-unknown-pragmas
  -Wno-attributes
)
