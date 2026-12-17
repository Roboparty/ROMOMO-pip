// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty
//
// GCAN USBCANFD CAN-FD wrapper for MotorsCANFD.

#include "canfd_iso.hpp"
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
class GcanCANFD final : public MotorsCANFD
{
 public:
  explicit GcanCANFD(const std::string& interface)
      : interface_(interface), channel_(gcan::parse_config(interface))
  {
    ensure_logger();
    channel_.set_rx_callback(
        [this](const gcan::Frame& frame) { on_rx(frame); });
  }

  void transmit(const canfd_frame& frame) override
  {
    const bool extended = (frame.can_id & CAN_EFF_FLAG) != 0;
    const bool rtr = (frame.can_id & CAN_RTR_FLAG) != 0;

    gcan::Frame host;
    host.id = extended ? (frame.can_id & CAN_EFF_MASK)
                       : (frame.can_id & CAN_SFF_MASK);
    host.len = std::min<uint8_t>(frame.len, sizeof(host.data));
    host.extended = extended;
    host.rtr = rtr;
    host.fd = true;
    host.brs = (frame.flags & CANFD_BRS) != 0;
    std::memcpy(host.data, frame.data, host.len);

    std::string error;
    if (!channel_.transmit(host, &error))
      {
        logger_->error("motors-win gcan CAN-FD TX failed on {}: {}", interface_,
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
  void on_rx(const gcan::Frame& host)
  {
    canfd_frame frame{};
    frame.can_id = host.id;
    if (host.extended)
      {
        frame.can_id |= CAN_EFF_FLAG;
      }
    if (host.rtr)
      {
        frame.can_id |= CAN_RTR_FLAG;
      }
    frame.len = host.fd
                    ? static_cast<uint8_t>(
                          std::min<uint8_t>(host.len, sizeof(frame.data)))
                    : static_cast<uint8_t>(std::min<uint8_t>(host.len, 8));
    frame.flags = (host.fd && host.brs) ? CANFD_BRS : 0;
    if (frame.len > 0)
      {
        std::memcpy(frame.data, host.data, frame.len);
      }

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
  gcan::Channel channel_;
  std::mutex callback_mutex_;
  std::unordered_map<CanFdCbkId, CanFdCbkFunc> callbacks_;
  CanFdCbkKeyExtractor key_extractor_ =
      [](const canfd_frame& frame) -> CanFdCbkId {
    return static_cast<CanFdCbkId>(frame.can_id);
  };
};
}  // namespace

std::shared_ptr<MotorsCANFD> create_gcan_canfd(const std::string& interface)
{
  return std::make_shared<GcanCANFD>(interface);
}
}  // namespace motors_win
