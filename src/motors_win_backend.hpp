// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty
//
// Windows backend factory interface for the roboparty motors SDK.
//
// The upstream factories (MotorsCAN::get / MotorsCANFD::get) are implemented
// by can_factory_win.cpp / canfd_factory_win.cpp in this addon.  Those call
// the backend-specific create_* helpers below.

#pragma once

#include <memory>
#include <string>

class MotorsCAN;
class MotorsCANFD;

namespace motors_win
{
/// gs_usb (libusb / WinUSB) classic CAN backend.
/// Interface naming (parsed by gs_usb/gs_usb_libusb.cpp):
///   "can0" .. "can3"     -> gs_usb device 0, channel 0..3
///   "gsusb<dev>:ch<ch>"  -> explicit device/channel for multi-adapter setups
std::shared_ptr<MotorsCAN> create_gsusb_can(const std::string& interface);

/// gs_usb (libusb / WinUSB) CAN-FD backend.
std::shared_ptr<MotorsCANFD> create_gsusb_canfd(const std::string& interface);

/// Create a slcan (serial ASCII CAN) classic-CAN backend.
std::shared_ptr<MotorsCAN> create_slcan_can(const std::string& interface);

/// ZLG USBCANFD (zlgcan.dll) classic-CAN and CAN-FD backends.
std::shared_ptr<MotorsCAN> create_zlg_can(const std::string& interface);
std::shared_ptr<MotorsCANFD> create_zlg_canfd(const std::string& interface);

/// GCAN USBCANFD (ECANFDVCI64.dll) classic-CAN and CAN-FD backends.
std::shared_ptr<MotorsCAN> create_gcan_can(const std::string& interface);
std::shared_ptr<MotorsCANFD> create_gcan_canfd(const std::string& interface);
}  // namespace motors_win
