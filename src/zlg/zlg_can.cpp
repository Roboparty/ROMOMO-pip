// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty
//
// ZLG USBCANFD classic-CAN wrapper for MotorsCAN.

#include "can_iso.hpp"
#include "motors_win_backend.hpp"
#include "zlg_api.hpp"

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
class ZlgCAN final : public MotorsCAN
{
 public:
  explicit ZlgCAN(const std::string& interface)
      : interface_(interface), channel_(zlg::parse_config(interface))
  {
    ensure_logger();
    channel_.set_rx_callback([this](const zlg::Frame& frame, bool is_fd) {
      if (!is_fd)
        {
          on_rx(frame);
        }
    });
  }

  void transmit(const can_frame& frame) override
  {
    std::string error;
    if (!channel_.transmit_classic(frame.can_id, frame.can_dlc, frame.data,
                                   &error))
      {
        logger_->error("motors-win zlg CAN TX failed on {}: {}", interface_,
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
  void on_rx(const zlg::Frame& host)
  {
    can_frame frame{};
    frame.can_id = host.can_id;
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
  zlg::Channel channel_;
  std::mutex callback_mutex_;
  std::unordered_map<CanCbkId, CanCbkFunc> callbacks_;
  CanCbkKeyExtractor key_extractor_ = [](const can_frame& frame) -> CanCbkId {
    return static_cast<CanCbkId>(frame.can_id);
  };
};
}  // namespace

std::shared_ptr<MotorsCAN> create_zlg_can(const std::string& interface)
{
  return std::make_shared<ZlgCAN>(interface);
}
}  // namespace motors_win
