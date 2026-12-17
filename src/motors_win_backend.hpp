// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty
//
// Windows backend factory interface for the roboparty motors SDK.
//
// The upstream factories (MotorsCAN::get / MotorsCANFD::get) are implemented
// by can_factory_win.cpp / canfd_factory_win.cpp in this addon.  Those call
// the create_* helpers below; the concrete gs_usb/WinUSB transport is stubbed
// in gs_usb_can.cpp / gs_usb_canfd.cpp and will be filled in next.

#pragma once

#include <memory>
#include <string>

class MotorsCAN;
class MotorsCANFD;

namespace motors_win
{
/// Interface naming (parsed by gs_usb_device.cpp later):
///   "can0" .. "can3"     -> gs_usb device 0, channel 0..3
///   "gsusb<dev>:ch<ch>"  -> explicit device/channel for multi-adapter setups
std::shared_ptr<MotorsCAN> create_can(const std::string& interface);

std::shared_ptr<MotorsCANFD> create_canfd(const std::string& interface);

/// Create a slcan (serial ASCII CAN) classic-CAN backend.
std::shared_ptr<MotorsCAN> create_slcan(const std::string& interface);
}  // namespace motors_win
