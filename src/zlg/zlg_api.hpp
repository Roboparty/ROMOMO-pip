// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty
//
// Thin opaque wrapper around the vendor zlgcan.dll / zlgcan.h SDK.
// The vendor header is isolated in zlg_library.cpp; this header keeps the
// rest of ROMOMO-pip free of ZLG's CAN frame type definitions.

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace motors_win::zlg
{
constexpr uint8_t kFdFlagBrs = 0x01;
constexpr uint8_t kFdFlagEsi = 0x02;

struct Config
{
  unsigned int device_type{41};  // ZCAN_USBCANFD_200U
  unsigned int device_index{0};
  unsigned int channel{0};
  uint32_t bitrate{1000000};
  uint32_t data_bitrate{5000000};
  bool termination{true};
};

struct Frame
{
  uint32_t can_id{0};
  uint8_t len{0};
  uint8_t flags{0};
  uint8_t data[64]{};
};

using RxCallback = std::function<void(const Frame& frame, bool is_fd)>;

/// Parse "zlg:<dev>:<ch>", "zlg:<type>:<dev>:<ch>" with optional
/// "@<abit>" or "@<abit>/<dbit>" bitrate suffix.
Config parse_config(const std::string& interface);

/// One ZLG CAN/CAN-FD channel (owns a device handle + RX polling thread).
class Channel
{
 public:
  explicit Channel(const Config& config);
  ~Channel();

  Channel(const Channel&) = delete;
  Channel& operator=(const Channel&) = delete;

  void set_rx_callback(RxCallback callback);

  bool transmit_classic(uint32_t can_id, uint8_t dlc, const uint8_t* data,
                        std::string* error);
  bool transmit_fd(const Frame& frame, std::string* error);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}  // namespace motors_win::zlg
