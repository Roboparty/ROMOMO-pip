// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty
//
// WinUSB/gs_usb transport interface for the Windows motors backend.
//
// One GsUsbChannel maps to one physical CAN channel (0..3) on a single
// gs_usb/CAN-FD adapter.  The libusb implementation lives in
// gs_usb_libusb.cpp; a mock implementation is used by tests/.

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace motors_win
{
struct GsUsbAddress
{
  int device_index{0};   // index among gs_usb devices, enumeration order
  uint8_t channel{0};    // CAN channel 0..3 on that adapter
  uint32_t bitrate{1000000};    // nominal/arbitration bitrate
  uint32_t data_bitrate{5000000};  // CAN-FD data phase bitrate
};

/// Parse "can0".."can3", "gsusb<idx>" or "gsusb<idx>:ch<ch>".
/// Bitrates come from MOTORS_GSUSB_BITRATE / MOTORS_GSUSB_DBITRATE when set.
bool parse_interface(const std::string& interface, GsUsbAddress* address);

/// One device<->host CAN frame in gs_usb wire form (64-byte payload slot).
struct GsUsbFrame
{
  uint32_t can_id{0};
  uint8_t dlc{0};     // DLC code, not byte count
  uint8_t channel{0};
  uint8_t flags{0};   // GS_CAN_FLAG_FD / BRS / ESI / OVERFLOW
  uint8_t reserved{0};
  uint8_t data[64]{};
};

using GsUsbRxCallback = std::function<void(const GsUsbFrame&)>;

class GsUsbChannel
{
 public:
  virtual ~GsUsbChannel() = default;

  /// Register the device-to-host frame callback.  Must be set before start().
  virtual void set_rx_callback(GsUsbRxCallback callback) = 0;

  /// Configure bit timing, put the channel in START (and FD) mode, and start
  /// the receive thread.  `fd` enables CAN-FD mode and the data bitrate.
  virtual bool start(bool fd, const GsUsbAddress& address,
                     std::string* error) = 0;

  /// Stop the channel and join the receive thread.
  virtual void stop() = 0;

  /// Queue one frame on the bulk OUT endpoint.  Thread-safe.
  virtual bool transmit(const GsUsbFrame& frame, std::string* error) = 0;
};

/// Open and claim the gs_usb adapter described by `address`.  Returns nullptr
/// and fills *error on failure.
std::unique_ptr<GsUsbChannel> open_channel(const GsUsbAddress& address,
                                           std::string* error);
}  // namespace motors_win
