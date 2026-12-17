// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty
//
// ZLG USBCANFD CAN-FD wrapper for MotorsCANFD.

#include "canfd_iso.hpp"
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
class ZlgCANFD final : public MotorsCANFD
{
 public:
  explicit ZlgCANFD(const std::string& interface)
      : interface_(interface), channel_(zlg::parse_config(interface))
  {
    ensure_logger();
    channel_.set_rx_callback(
        [this](const zlg::Frame& frame, bool is_fd) { on_rx(frame, is_fd); });
  }

  void transmit(const canfd_frame& frame) override
  {
    zlg::Frame host;
    host.can_id = frame.can_id;
    host.len = std::min<uint8_t>(frame.len, sizeof(host.data));
    host.flags = static_cast<uint8_t>(
        frame.flags & (CANFD_BRS | CANFD_ESI));
    std::memcpy(host.data, frame.data, host.len);

    std::string error;
    if (!channel_.transmit_fd(host, &error))
      {
        logger_->error("motors-win zlg CAN-FD TX failed on {}: {}", interface_,
                       error);
      }
  }

  void add_canfd_callback(const CanFdCbkFunc& callback, CanFdCbkId id) override
  {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    callbacks_[id] = callback;
  }

  void remove_canfd_callback(CanFdCbkId id) override
  {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    callbacks_.erase(id);
  }

  void clear_canfd_callbacks() override
  {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    callbacks_.clear();
  }

  void set_canfd_key_extractor(CanFdCbkKeyExtractor extractor) override
  {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    key_extractor_ = std::move(extractor);
  }

 private:
  void on_rx(const zlg::Frame& host, bool is_fd)
  {
    canfd_frame frame{};
    frame.can_id = host.can_id;
    frame.len = std::min<uint8_t>(host.len, sizeof(frame.data));
    frame.flags =
        is_fd ? static_cast<uint8_t>(host.flags & (CANFD_BRS | CANFD_ESI)) : 0;
    std::memcpy(frame.data, host.data, frame.len);

    CanFdCbkFunc callback;
    {
      std::lock_guard<std::mutex> lock(callback_mutex_);
      const CanFdCbkId key = key_extractor_(frame);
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
  std::unordered_map<CanFdCbkId, CanFdCbkFunc> callbacks_;
  CanFdCbkKeyExtractor key_extractor_ = [](const canfd_frame& frame) -> CanFdCbkId {
    return static_cast<CanFdCbkId>(frame.can_id);
  };
};
}  // namespace

std::shared_ptr<MotorsCANFD> create_zlg_canfd(const std::string& interface)
{
  return std::make_shared<ZlgCANFD>(interface);
}
}  // namespace motors_win
