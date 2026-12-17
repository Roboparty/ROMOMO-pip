// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty

#include "can_iso.hpp"
#include "motors_win_backend.hpp"

#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace
{
std::mutex g_instances_mutex;
std::unordered_map<std::string, std::shared_ptr<MotorsCAN>> g_instances;
}  // namespace

// Windows implementation of the upstream factory.  There is no SocketCAN on
// Windows; requests are routed to gs_usb by default, or to the serial slcan
// backend when the interface starts with "slcan:" or backend == "slcan".
// Instances are cached per interface/backend so motors sharing a bus share one
// RX subscription, like SocketCAN does.
std::shared_ptr<MotorsCAN> MotorsCAN::get(const std::string& interface,
                                          const std::string& backend)
{
  ensure_logger();

  if (backend != "socketcan" && backend != "gsusb" &&
      backend != "winusb" && backend != "slcan" && backend != "zlg" &&
      backend != "gcan" && backend != "gfcan")
    {
      throw std::runtime_error("Unknown CAN backend on Windows: " + backend);
    }

  const bool use_zlg = backend == "zlg" || interface.rfind("zlg:", 0) == 0;
  const bool use_gcan = backend == "gcan" || backend == "gfcan" ||
                        interface.rfind("gcan:", 0) == 0 ||
                        interface.rfind("gfcan:", 0) == 0;
  const bool use_slcan =
      backend == "slcan" || interface.rfind("slcan:", 0) == 0;
  const std::string cache_key = interface + "|" + backend;

  std::lock_guard<std::mutex> lock(g_instances_mutex);
  auto it = g_instances.find(cache_key);
  if (it != g_instances.end())
    {
      return it->second;
    }

  std::shared_ptr<MotorsCAN> instance;
  if (use_zlg)
    {
      instance = motors_win::create_zlg_can(interface);
    }
  else if (use_gcan)
    {
      instance = motors_win::create_gcan_can(interface);
    }
  else if (use_slcan)
    {
      instance = motors_win::create_slcan_can(interface);
    }
  else
    {
      instance = motors_win::create_gsusb_can(interface);
    }
  g_instances.emplace(cache_key, instance);
  return instance;
}
