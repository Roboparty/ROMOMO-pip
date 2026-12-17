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

  if (backend == "slcan" || interface.rfind("slcan:", 0) == 0)
    {
      throw std::runtime_error(
          "motors-win slcan: classic CAN only; CAN-FD is not supported");
    }

  if (backend != "socketcan" && backend != "gsusb" &&
      backend != "winusb" && backend != "zlg" && backend != "gcan" &&
      backend != "gfcan")
    {
      throw std::runtime_error("Unknown CANFD backend on Windows: " + backend);
    }

  const std::string cache_key = interface + "|" + backend;
  std::lock_guard<std::mutex> lock(g_instances_mutex);
  auto it = g_instances.find(cache_key);
  if (it != g_instances.end())
    {
      return it->second;
    }

  const bool use_zlg = backend == "zlg" || interface.rfind("zlg:", 0) == 0;
  const bool use_gcan = backend == "gcan" || backend == "gfcan" ||
                        interface.rfind("gcan:", 0) == 0 ||
                        interface.rfind("gfcan:", 0) == 0;
  std::shared_ptr<MotorsCANFD> instance;
  if (use_zlg)
    {
      instance = motors_win::create_zlg_canfd(interface);
    }
  else if (use_gcan)
    {
      instance = motors_win::create_gcan_canfd(interface);
    }
  else
    {
      instance = motors_win::create_gsusb_canfd(interface);
    }
  g_instances.emplace(cache_key, instance);
  return instance;
}
