// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty
//
// gs_usb (WinUSB) implementation of MotorsCAN.
//
// The classic-CAN backend subscribes to the shared gs_usb device session and
// ignores CAN-FD frames.  Frames are translated from the gs_usb host frame to
// the portable can_frame before user callbacks run.

#include "can_iso.hpp"
#include "gs_usb_device.hpp"
#include "gs_usb_protocol.hpp"
#include "motors_win_backend.hpp"

#include <cstring>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <unordered_map>

namespace motors_win
{
namespace
{
class GsUsbCAN final : public MotorsCAN
{
 public:
  explicit GsUsbCAN(const std::string& interface) : interface_(interface)
  {
    ensure_logger();

    if (!parse_interface(interface_, &address_))
      {
        throw std::runtime_error(
            "motors-win: unsupported CAN interface '" + interface_ + "'");
      }

    std::string error;
    channel_ = open_channel(address_, &error);
    if (!channel_)
      {
        throw std::runtime_error("motors-win: " + error);
      }

    channel_->set_rx_callback([this](const GsUsbFrame& frame) { on_rx(frame); });
    if (!channel_->start(false, address_, &error))
      {
        channel_.reset();
        throw std::runtime_error("motors-win: " + error);
      }
  }

  ~GsUsbCAN() override
  {
    if (channel_)
      {
        channel_->stop();
      }
  }

  void transmit(const can_frame& frame) override
  {
    GsUsbFrame host;
    host.can_id = frame.can_id;
    host.dlc = frame.can_dlc;
    host.flags = 0;
    const size_t len = gs_usb::dlc_to_len(frame.can_dlc, false);
    std::memcpy(host.data, frame.data, len);

    std::string error;
    if (!channel_->transmit(host, &error))
      {
        logger_->error("motors-win CAN TX failed on {}: {}", interface_, error);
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
  void on_rx(const GsUsbFrame& host)
  {
    if ((host.flags & gs_usb::kFlagFd) != 0)
      {
        return;
      }

    can_frame frame{};
    frame.can_id = host.can_id;
    frame.can_dlc = host.dlc;
    const size_t len = gs_usb::dlc_to_len(host.dlc, false);
    std::memcpy(frame.data, host.data, len);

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
  GsUsbAddress address_;
  std::unique_ptr<GsUsbChannel> channel_;
  std::mutex callback_mutex_;
  std::unordered_map<CanCbkId, CanCbkFunc> callbacks_;
  CanCbkKeyExtractor key_extractor_ = [](const can_frame& frame) -> CanCbkId {
    return static_cast<CanCbkId>(frame.can_id);
  };
};
}  // namespace

std::shared_ptr<MotorsCAN> create_gsusb_can(const std::string& interface)
{
  return std::make_shared<GsUsbCAN>(interface);
}
}  // namespace motors_win
