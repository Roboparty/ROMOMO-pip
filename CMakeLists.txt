# SPDX-License-Identifier: GPL-3.0
# Copyright (C) 2026 wentywenty
#
# ROMOMO-pip wrapper for the roboparty motors SDK (thin patch + Windows addon).
#
# Setup:
#   1. git submodule update --init --recursive
#   2. python patches/patch.py   (applies patches/*.patch)
#   3. Configure with vcpkg for fmt/spdlog/boost/eigen/libusb (pybind optional):
#
#      cmake -B build -S . -G Ninja ^
#            -DMOTORS_UPSTREAM_DIR=roboparty_motors ^
#            -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake
#      cmake --build build
#
# The patched upstream reads MOTORS_WIN_CAN_SOURCES / MOTORS_WIN_CANFD_SOURCES
# instead of globbing the Linux SocketCAN sources on Windows.

cmake_minimum_required(VERSION 3.16)
project(motors_win LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(MOTORS_UPSTREAM_DIR "${CMAKE_CURRENT_SOURCE_DIR}/roboparty_motors"
    CACHE PATH "Patched roboparty_motors source tree")

if(NOT EXISTS "${MOTORS_UPSTREAM_DIR}/CMakeLists.txt")
  message(FATAL_ERROR
    "MOTORS_UPSTREAM_DIR does not contain roboparty_motors: ${MOTORS_UPSTREAM_DIR}\n"
    "Run: git submodule update --init --recursive")
endif()

if(NOT EXISTS "${MOTORS_UPSTREAM_DIR}/src/protocol/motors_frame.h")
  message(FATAL_ERROR
    "roboparty_motors is not patched. Run patches/patch.py first.")
endif()

set(_mwin "${CMAKE_CURRENT_SOURCE_DIR}")

# MSVC does not define M_PI from <cmath> unless _USE_MATH_DEFINES is set.
if(MSVC)
  add_compile_definitions(_USE_MATH_DEFINES)
endif()

# ZLG USBCANFD SDK is NOT redistributed in this repository.  On Windows the
# vendor zip (zlgcan.h + zlgcan.dll + kerneldlls) is downloaded at configure
# time; only headers are used for compilation, the DLL is loaded at runtime by
# the user's installation.
if(WIN32)
  set(MOTORS_ZLG_SDK_URL
      "https://www.zlg.cn/data/upload/software/Can/CAN_lib.zip"
      CACHE STRING "ZLG USBCANFD SDK zip URL")
  if(NOT DEFINED MOTORS_ZLG_SDK_DIR OR "${MOTORS_ZLG_SDK_DIR}" STREQUAL "")
    set(_zlg_cache "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/zlg/CAN_lib.zip")
    set(_zlg_extract "${CMAKE_CURRENT_BINARY_DIR}/zlg_sdk")
    set(MOTORS_ZLG_SDK_DIR "${_zlg_extract}/zlgcan_x64")
    if(NOT EXISTS "${MOTORS_ZLG_SDK_DIR}/zlgcan.h")
      file(MAKE_DIRECTORY "${_zlg_extract}")
      if(NOT EXISTS "${_zlg_cache}")
        message(STATUS "Downloading ZLG USBCANFD SDK (source: ${MOTORS_ZLG_SDK_URL})")
        get_filename_component(_zlg_cache_dir "${_zlg_cache}" DIRECTORY)
        file(MAKE_DIRECTORY "${_zlg_cache_dir}")
        file(DOWNLOAD "${MOTORS_ZLG_SDK_URL}" "${_zlg_cache}"
             SHOW_PROGRESS STATUS _zlg_download_status)
        list(GET _zlg_download_status 0 _zlg_download_code)
        list(GET _zlg_download_status 1 _zlg_download_error)
        if(NOT _zlg_download_code EQUAL 0)
          message(FATAL_ERROR "Failed to download ZLG SDK: ${_zlg_download_error}")
        endif()
      endif()
      find_package(Python3 COMPONENTS Interpreter REQUIRED)
      execute_process(
        COMMAND "${Python3_EXECUTABLE}" -c
          "import sys, zipfile; z = zipfile.ZipFile(sys.argv[1]); [z.extract(n, sys.argv[2]) for n in z.namelist() if n.startswith('zlgcan_x64/') and n.endswith('.h') and n.count('/') == 1]"
          "${_zlg_cache}" "${_zlg_extract}"
        RESULT_VARIABLE _zlg_extract_result)
      if(NOT _zlg_extract_result EQUAL 0)
        message(FATAL_ERROR "Failed to extract ZLG SDK headers")
      endif()
    endif()
  endif()
  if(NOT EXISTS "${MOTORS_ZLG_SDK_DIR}/zlgcan.h")
    message(FATAL_ERROR
      "MOTORS_ZLG_SDK_DIR does not contain zlgcan.h: ${MOTORS_ZLG_SDK_DIR}")
  endif()
endif()

if(NOT DEFINED MOTORS_WIN_CAN_SOURCES)
  set(MOTORS_WIN_CAN_SOURCES
      "${_mwin}/src/can/can_factory_win.cpp"
      "${_mwin}/src/can/gs_usb_can.cpp"
      "${_mwin}/src/gs_usb/gs_usb_libusb.cpp"
      "${_mwin}/src/slcan/slcan_can.cpp"
      "${_mwin}/src/slcan/serial_port.cpp"
      "${_mwin}/src/zlg/zlg_library.cpp"
      "${_mwin}/src/zlg/zlg_can.cpp"
      "${_mwin}/src/gcan/gcan_library.cpp"
      "${_mwin}/src/gcan/gcan_can.cpp")
endif()

if(NOT DEFINED MOTORS_WIN_CANFD_SOURCES)
  set(MOTORS_WIN_CANFD_SOURCES
      "${_mwin}/src/canfd/canfd_factory_win.cpp"
      "${_mwin}/src/canfd/gs_usb_canfd.cpp"
      "${_mwin}/src/zlg/zlg_canfd.cpp"
      "${_mwin}/src/gcan/gcan_canfd.cpp")
endif()

add_subdirectory("${MOTORS_UPSTREAM_DIR}"
                 "${CMAKE_CURRENT_BINARY_DIR}/upstream")

# Importable Python module name is `romomo` (the upstream target is motors_py).
if(TARGET motors_py)
  set_target_properties(motors_py PROPERTIES OUTPUT_NAME romomo)
endif()

# Include directories for the Windows gs_usb addon sources/headers.
foreach(_target motors_can motors_canfd)
  if(TARGET ${_target})
    target_include_directories(${_target} PRIVATE
      "${_mwin}/src"
      "${_mwin}/src/gs_usb"
      "${_mwin}/src/slcan"
      "${_mwin}/src/zlg"
      "${_mwin}/src/gcan")
  endif()
endforeach()
if(WIN32 AND TARGET motors_can AND DEFINED MOTORS_ZLG_SDK_DIR)
  target_include_directories(motors_can PRIVATE "${MOTORS_ZLG_SDK_DIR}")
  if(MSVC)
    # zlgcan.h from the vendor zip is GBK-encoded; decode it as CP936.
    set_source_files_properties("${_mwin}/src/zlg/zlg_library.cpp"
      PROPERTIES COMPILE_OPTIONS "/source-charset:.936")
  endif()
endif()

# The CAN-FD backend calls open_channel()/DeviceSession defined in motors_can
# (gs_usb_libusb.cpp).  Make that dependency explicit so static link order is
# correct even when a program only pulls the CAN-FD symbols.
if(WIN32)
  target_link_libraries(motors_canfd PUBLIC motors_can)
endif()

# The libusb transport is compiled into motors_can (gs_usb_libusb.cpp); the
# CAN-FD backend reuses its open_channel()/DeviceSession through the linker.
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(MOTORS_LIBUSB QUIET libusb-1.0)
endif()

if(NOT MOTORS_LIBUSB_FOUND)
  find_package(libusb-1.0 CONFIG QUIET)
  if(libusb-1.0_FOUND)
    set(MOTORS_LIBUSB_FOUND TRUE)
  endif()
endif()

if(MOTORS_LIBUSB_FOUND)
  target_compile_definitions(motors_can PRIVATE MOTORS_WIN_HAVE_LIBUSB)
  if(MOTORS_LIBUSB_INCLUDE_DIRS)
    target_include_directories(motors_can PRIVATE ${MOTORS_LIBUSB_INCLUDE_DIRS})
  endif()
  if(MOTORS_LIBUSB_LIBRARIES)
    target_link_libraries(motors_can PRIVATE ${MOTORS_LIBUSB_LIBRARIES})
  endif()
  if(TARGET libusb-1.0::libusb-1.0)
    target_link_libraries(motors_can PRIVATE libusb-1.0::libusb-1.0)
  endif()
else()
  message(WARNING
    "motors-win: libusb-1.0 not found; gs_usb transport will fail at runtime. "
    "Install libusb (vcpkg: libusb) or provide pkg-config.")
endif()

# Wheel packaging: place the pybind extension at the wheel root so
# scikit-build-core produces an importable top-level `romomo` module.
if(MOTORS_BUILD_PYTHON AND TARGET motors_py)
  install(FILES "$<TARGET_FILE:motors_py>" DESTINATION .)
endif()
