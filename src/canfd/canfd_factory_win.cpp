// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty

#include "canfd_iso.hpp"
#include "motors_win_backend.hpp"

#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace
{
std::mutex g_instances_mutex;
std::unordered_map<std::string, std::shared_ptr<MotorsCANFD>> g_instances;
}  // namespace

// Windows implementation of the upstream factory.  There is no SocketCAN on
// Windows, so every CAN-FD request is routed to the gs_usb transport regardless
// of the backend string the drivers pass.  Instances are cached per interface
// so motors sharing a bus share one RX subscription, like SocketCAN does.
std::shared_ptr<MotorsCANFD> MotorsCANFD::get(const std::string& interface,
                                              const std::string& backend)
{
  ensure_logger();

  if (backend != "socketcan" && backend != "gsusb" && backend != "winusb")
    {
      throw std::runtime_error("Unknown CANFD backend on Windows: " + backend);
    }

  std::lock_guard<std::mutex> lock(g_instances_mutex);
  auto it = g_instances.find(interface);
  if (it != g_instances.end())
    {
      return it->second;
    }

  auto instance = motors_win::create_canfd(interface);
  g_instances.emplace(interface, instance);
  return instance;
}
