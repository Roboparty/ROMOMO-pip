// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty
//
// gs_usb (WinUSB) implementation of MotorsCANFD.
//
// The CAN-FD backend subscribes to the shared gs_usb device session and
// delivers both classic and FD frames as canfd_frame.  Classic frames keep a
// byte count <= 8 and have no CANFD_BRS flag.

#include "canfd_iso.hpp"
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
class GsUsbCANFD final : public MotorsCANFD
{
 public:
  explicit GsUsbCANFD(const std::string& interface) : interface_(interface)
  {
    ensure_logger();

    if (!parse_interface(interface_, &address_))
      {
        throw std::runtime_error(
            "motors-win: unsupported CAN-FD interface '" + interface_ + "'");
      }

    std::string error;
    channel_ = open_channel(address_, &error);
    if (!channel_)
      {
        throw std::runtime_error("motors-win: " + error);
      }

    channel_->set_rx_callback([this](const GsUsbFrame& frame) { on_rx(frame); });
    if (!channel_->start(true, address_, &error))
      {
        channel_.reset();
        throw std::runtime_error("motors-win: " + error);
      }
  }

  ~GsUsbCANFD() override
  {
    if (channel_)
      {
        channel_->stop();
      }
  }

  void transmit(const canfd_frame& frame) override
  {
    GsUsbFrame host;
    host.can_id = frame.can_id;
    host.dlc = gs_usb::len_to_dlc(frame.len);
    host.flags = gs_usb::kFlagFd;
    if ((frame.flags & CANFD_BRS) != 0)
      {
        host.flags |= gs_usb::kFlagBrs;
      }
    if ((frame.flags & CANFD_ESI) != 0)
      {
        host.flags |= gs_usb::kFlagEsi;
      }
    const size_t len = frame.len <= sizeof(host.data) ? frame.len
                                                      : sizeof(host.data);
    std::memcpy(host.data, frame.data, len);

    std::string error;
    if (!channel_->transmit(host, &error))
      {
        logger_->error("motors-win CAN-FD TX failed on {}: {}", interface_,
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
  void on_rx(const GsUsbFrame& host)
  {
    const bool fd = (host.flags & gs_usb::kFlagFd) != 0;

    canfd_frame frame{};
    frame.can_id = host.can_id;
    frame.len = static_cast<uint8_t>(gs_usb::dlc_to_len(host.dlc, fd));
    if ((host.flags & gs_usb::kFlagBrs) != 0)
      {
        frame.flags |= CANFD_BRS;
      }
    if ((host.flags & gs_usb::kFlagEsi) != 0)
      {
        frame.flags |= CANFD_ESI;
      }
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
  GsUsbAddress address_;
  std::unique_ptr<GsUsbChannel> channel_;
  std::mutex callback_mutex_;
  std::unordered_map<CanFdCbkId, CanFdCbkFunc> callbacks_;
  CanFdCbkKeyExtractor key_extractor_ = [](const canfd_frame& frame)
      -> CanFdCbkId { return static_cast<CanFdCbkId>(frame.can_id); };
};
}  // namespace

std::shared_ptr<MotorsCANFD> create_gsusb_canfd(const std::string& interface)
{
  return std::make_shared<GsUsbCANFD>(interface);
}
}  // namespace motors_win
