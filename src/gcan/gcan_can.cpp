// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty
//
// GCAN USBCANFD classic-CAN wrapper for MotorsCAN.

#include "can_iso.hpp"
#include "gcan_api.hpp"
#include "motors_win_backend.hpp"

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>

namespace motors_win
{
namespace
{
class GcanCAN final : public MotorsCAN
{
 public:
  explicit GcanCAN(const std::string& interface)
      : interface_(interface), channel_(gcan::parse_config(interface))
  {
    ensure_logger();
    channel_.set_rx_callback([this](const gcan::Frame& frame) {
      if (!frame.fd)
        {
          on_rx(frame);
        }
    });
  }

  void transmit(const can_frame& frame) override
  {
    const bool extended = (frame.can_id & CAN_EFF_FLAG) != 0;
    const bool rtr = (frame.can_id & CAN_RTR_FLAG) != 0;

    gcan::Frame host;
    host.id = extended ? (frame.can_id & CAN_EFF_MASK)
                       : (frame.can_id & CAN_SFF_MASK);
    host.len = std::min<uint8_t>(frame.can_dlc, 8);
    host.extended = extended;
    host.rtr = rtr;
    host.fd = false;
    host.brs = false;
    if (host.len > 0)
      {
        std::memcpy(host.data, frame.data, host.len);
      }

    std::string error;
    if (!channel_.transmit(host, &error))
      {
        logger_->error("motors-win gcan CAN TX failed on {}: {}", interface_,
                       error);
      }
  }

  void add_can_callback(const CanCbkFunc& callback, CanCbkId id) override
  {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    callbacks_[id] = callback;
  }

  void remove_can_callback(CanCbkId id) override
  {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    callbacks_.erase(id);
  }

  void clear_can_callbacks() override
  {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    callbacks_.clear();
  }

  void set_can_key_extractor(CanCbkKeyExtractor extractor) override
  {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    key_extractor_ = std::move(extractor);
  }

 private:
  void on_rx(const gcan::Frame& host)
  {
    can_frame frame{};
    frame.can_id = host.id;
    if (host.extended)
      {
        frame.can_id |= CAN_EFF_FLAG;
      }
    if (host.rtr)
      {
        frame.can_id |= CAN_RTR_FLAG;
      }
    frame.can_dlc = static_cast<uint8_t>(std::min<uint8_t>(host.len, 8));
    if (frame.can_dlc > 0)
      {
        std::memcpy(frame.data, host.data, frame.can_dlc);
      }

    CanCbkFunc callback;
    {
      std::lock_guard<std::mutex> lock(callback_mutex_);
      const CanCbkId key = key_extractor_(frame);
      auto it = callbacks_.find(key);
      if (it != callbacks_.end())
        {
          callback = it->second;
        }
    }
    if (callback)
      {
        callback(frame);
      }
  }

  std::string interface_;
  gcan::Channel channel_;
  std::mutex callback_mutex_;
  std::unordered_map<CanCbkId, CanCbkFunc> callbacks_;
  CanCbkKeyExtractor key_extractor_ = [](const can_frame& frame) -> CanCbkId {
    return static_cast<CanCbkId>(frame.can_id);
  };
};
}  // namespace

std::shared_ptr<MotorsCAN> create_gcan_can(const std::string& interface)
{
  return std::make_shared<GcanCAN>(interface);
}
}  // namespace motors_win
