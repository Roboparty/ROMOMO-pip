// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty
//
// ZLG USBCANFD backend implementation.
//
// IMPORTANT: the ZLG SDK (zlgcan.h / zlgcan.dll / kerneldlls) is NOT
// redistributed in this repository.  The header is used only at build time
// (downloaded by CMake on Windows) and at runtime zlgcan.dll must be supplied
// by the user's ZLG SDK installation (or pointed to by MOTORS_ZLG_DLL).

#include "zlg_api.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifndef WIN32
#define WIN32
#endif
#endif

// Pull in the vendor ABI only in this translation unit.  The rest of the
// addon never includes zlgcan.h and therefore does not collide with the
// portable can_frame / canfd_frame definitions.
#include "zlgcan.h"

namespace motors_win::zlg
{
namespace
{
bool parse_u32(const std::string& text, uint32_t* value)
{
  if (text.empty() || value == nullptr)
    {
      return false;
    }
  char* end = nullptr;
  const unsigned long parsed = std::strtoul(text.c_str(), &end, 10);
  if (end == text.c_str() || *end != '\0' || parsed > 0xFFFFFFFFul)
    {
      return false;
    }
  *value = static_cast<uint32_t>(parsed);
  return true;
}

uint32_t env_u32(const char* name, uint32_t fallback)
{
  const char* raw = std::getenv(name);
  if (raw == nullptr || *raw == '\0')
    {
      return fallback;
    }
  uint32_t parsed = fallback;
  return parse_u32(raw, &parsed) ? parsed : fallback;
}

std::string lower_copy(std::string text)
{
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return text;
}

std::vector<std::string> split(const std::string& text, char delimiter)
{
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (true)
    {
      const std::size_t pos = text.find(delimiter, start);
      if (pos == std::string::npos)
        {
          parts.push_back(text.substr(start));
          break;
        }
      parts.push_back(text.substr(start, pos - start));
      start = pos + 1;
    }
  return parts;
}

unsigned int parse_device_type(const std::string& token)
{
  const std::string key = lower_copy(token);
  if (key == "100u")
    {
      return ZCAN_USBCANFD_100U;
    }
  if (key == "200u")
    {
      return ZCAN_USBCANFD_200U;
    }
  if (key == "mini")
    {
      return ZCAN_USBCANFD_MINI;
    }
  if (key == "400u")
    {
      return ZCAN_USBCANFD_400U;
    }
  if (key == "800u")
    {
      return ZCAN_USBCANFD_800U;
    }
  if (key == "800h")
    {
      return ZCAN_USBCANFD_800H;
    }
  uint32_t numeric = 0;
  if (parse_u32(token, &numeric))
    {
      return static_cast<unsigned int>(numeric);
    }
  throw std::runtime_error("motors-win zlg: unknown device type '" + token +
                           "' (use 100u/200u/400u/800u/800h/mini or a numeric "
                           "ZLG device type)");
}

void set_error(std::string* error, const std::string& message)
{
  if (error != nullptr)
    {
      *error = message;
    }
}

#ifdef _WIN32
struct Api
{
  HMODULE module{nullptr};
  decltype(&ZCAN_OpenDevice) open_device{nullptr};
  decltype(&ZCAN_CloseDevice) close_device{nullptr};
  decltype(&ZCAN_InitCAN) init_can{nullptr};
  decltype(&ZCAN_StartCAN) start_can{nullptr};
  decltype(&ZCAN_GetReceiveNum) get_receive_num{nullptr};
  decltype(&ZCAN_Transmit) transmit{nullptr};
  decltype(&ZCAN_Receive) receive{nullptr};
  decltype(&ZCAN_TransmitFD) transmit_fd{nullptr};
  decltype(&ZCAN_ReceiveFD) receive_fd{nullptr};
  decltype(&ZCAN_SetValue) set_value{nullptr};
  decltype(&ZCAN_GetValue) get_value{nullptr};
};

Api* load_api(std::string* error)
{
  static std::mutex mutex;
  static Api api;
  static bool ready = false;
  static bool failed = false;
  static std::string failure;

  std::lock_guard<std::mutex> lock(mutex);
  if (ready)
    {
      return &api;
    }
  if (failed)
    {
      set_error(error, failure);
      return nullptr;
    }

  std::vector<std::string> candidates;
  const char* explicit_dll = std::getenv("MOTORS_ZLG_DLL");
  if (explicit_dll != nullptr && *explicit_dll != '\0')
    {
      candidates.emplace_back(explicit_dll);
    }
  const char* sdk_dir = std::getenv("MOTORS_ZLG_SDK_DIR");
  if (sdk_dir != nullptr && *sdk_dir != '\0')
    {
      std::string dir = sdk_dir;
      if (!dir.empty() && dir.back() != '\\' && dir.back() != '/')
        {
          dir.push_back('\\');
        }
      candidates.push_back(dir + "zlgcan.dll");
    }
  candidates.emplace_back("zlgcan.dll");

  HMODULE module = nullptr;
  std::string tried;
  for (const auto& candidate : candidates)
    {
      if (!tried.empty())
        {
          tried += ", ";
        }
      tried += candidate;
      module = LoadLibraryA(candidate.c_str());
      if (module != nullptr)
        {
          break;
        }
    }

  if (module == nullptr)
    {
      failed = true;
      failure = "failed to load zlgcan.dll (tried: " + tried +
                "). Install the ZLG USBCANFD SDK and put zlgcan.dll + "
                "kerneldlls in PATH, next to the executable, or set "
                "MOTORS_ZLG_DLL.";
      set_error(error, failure);
      return nullptr;
    }

  Api loaded;
  loaded.module = module;
  bool ok = true;
  std::string missing;
  auto resolve = [&](auto& target, const char* name) {
    target = reinterpret_cast<std::remove_reference_t<decltype(target)>>(
        GetProcAddress(module, name));
    if (target == nullptr)
      {
        ok = false;
        if (!missing.empty())
          {
            missing += ", ";
          }
        missing += name;
      }
  };
  resolve(loaded.open_device, "ZCAN_OpenDevice");
  resolve(loaded.close_device, "ZCAN_CloseDevice");
  resolve(loaded.init_can, "ZCAN_InitCAN");
  resolve(loaded.start_can, "ZCAN_StartCAN");
  resolve(loaded.get_receive_num, "ZCAN_GetReceiveNum");
  resolve(loaded.transmit, "ZCAN_Transmit");
  resolve(loaded.receive, "ZCAN_Receive");
  resolve(loaded.transmit_fd, "ZCAN_TransmitFD");
  resolve(loaded.receive_fd, "ZCAN_ReceiveFD");
  resolve(loaded.set_value, "ZCAN_SetValue");
  resolve(loaded.get_value, "ZCAN_GetValue");

  if (!ok)
    {
      FreeLibrary(module);
      failed = true;
      failure = "zlgcan.dll is missing required symbol(s): " + missing;
      set_error(error, failure);
      return nullptr;
    }

  api = loaded;
  ready = true;
  return &api;
}
#else
struct Api
{
};

Api* load_api(std::string* error)
{
  set_error(error, "ZLG backend is only available on Windows");
  return nullptr;
}
#endif
}  // namespace

Config parse_config(const std::string& interface)
{
  Config config;
  config.bitrate = env_u32("MOTORS_ZLG_BITRATE", config.bitrate);
  config.data_bitrate = env_u32("MOTORS_ZLG_DBITRATE", config.data_bitrate);
  config.termination = env_u32("MOTORS_ZLG_TERMINATION", 1) != 0;

  std::string value = interface;
  constexpr const char* kPrefix = "zlg:";
  if (value.rfind(kPrefix, 0) == 0)
    {
      value.erase(0, std::strlen(kPrefix));
    }

  const auto at = value.rfind('@');
  if (at != std::string::npos)
    {
      const std::string rates = value.substr(at + 1);
      value.erase(at);
      const auto slash = rates.find('/');
      uint32_t abit = config.bitrate;
      if (!parse_u32(slash == std::string::npos ? rates
                                                : rates.substr(0, slash),
                     &abit))
        {
          throw std::runtime_error(
              "motors-win zlg: invalid bitrate in interface '" + interface +
              "'");
        }
      config.bitrate = abit;
      if (slash != std::string::npos)
        {
          uint32_t dbit = config.data_bitrate;
          if (!parse_u32(rates.substr(slash + 1), &dbit))
            {
              throw std::runtime_error(
                  "motors-win zlg: invalid data bitrate in interface '" +
                  interface + "'");
            }
          config.data_bitrate = dbit;
        }
    }

  const auto parts = split(value, ':');
  std::string type_token;
  std::string device_token;
  std::string channel_token;
  if (parts.size() == 2)
    {
      device_token = parts[0];
      channel_token = parts[1];
    }
  else if (parts.size() == 3)
    {
      type_token = parts[0];
      device_token = parts[1];
      channel_token = parts[2];
    }
  else
    {
      throw std::runtime_error(
          "motors-win zlg: invalid interface '" + interface +
          "' (expected zlg:<dev>:<ch> or zlg:<type>:<dev>:<ch>)");
    }

  if (!type_token.empty())
    {
      config.device_type = parse_device_type(type_token);
    }
  uint32_t device_index = 0;
  uint32_t channel = 0;
  if (!parse_u32(device_token, &device_index) ||
      !parse_u32(channel_token, &channel))
    {
      throw std::runtime_error(
          "motors-win zlg: invalid device/channel index in interface '" +
          interface + "'");
    }
  config.device_index = device_index;
  config.channel = channel;
  return config;
}

struct Channel::Impl
{
  explicit Impl(const Config& cfg) : config(cfg)
  {
    std::string error;
    api = load_api(&error);
    if (api == nullptr)
      {
        throw std::runtime_error("motors-win zlg: " + error);
      }

#ifdef _WIN32
    device = api->open_device(config.device_type, config.device_index, 0);
    if (device == nullptr)
      {
        throw std::runtime_error(
            "motors-win zlg: ZCAN_OpenDevice failed (type=" +
            std::to_string(config.device_type) +
            ", index=" + std::to_string(config.device_index) + ")");
      }

    try
      {
        const std::string prefix = std::to_string(config.channel) + "/";
        std::string value;
        auto set_required = [&](const std::string& key,
                                const std::string& val) {
          if (api->set_value(device, (prefix + key).c_str(), val.c_str()) !=
              STATUS_OK)
            {
              throw std::runtime_error("ZCAN_SetValue failed: " + prefix +
                                       key + "=" + val);
            }
        };
        auto set_optional = [&](const std::string& key,
                                const std::string& val) {
          api->set_value(device, (prefix + key).c_str(), val.c_str());
        };

        set_required("canfd_abit_baud_rate",
                     std::to_string(config.bitrate));
        set_required("canfd_dbit_baud_rate",
                     std::to_string(config.data_bitrate));
        set_optional("tx_timeout", "100");

        ZCAN_CHANNEL_INIT_CONFIG init{};
        init.can_type = TYPE_CANFD;
        init.can.mode = 0;  // normal mode
        channel = api->init_can(device, config.channel, &init);
        if (channel == nullptr)
          {
            throw std::runtime_error("ZCAN_InitCAN failed for channel " +
                                     std::to_string(config.channel));
          }

        set_optional("initenal_resistance",
                     config.termination ? "1" : "0");

        if (api->start_can(channel) != STATUS_OK)
          {
            throw std::runtime_error("ZCAN_StartCAN failed for channel " +
                                     std::to_string(config.channel));
          }
      }
    catch (...)
      {
        api->close_device(device);
        device = nullptr;
        throw;
      }

    running = true;
    rx_thread = std::thread([this]() { rx_loop(); });
#endif
  }

  ~Impl()
  {
#ifdef _WIN32
    running = false;
    if (rx_thread.joinable())
      {
        rx_thread.join();
      }
    if (api != nullptr && device != nullptr)
      {
        api->close_device(device);
        device = nullptr;
      }
#endif
  }

  void set_rx_callback(RxCallback callback)
  {
    std::lock_guard<std::mutex> lock(callback_mutex);
    rx_callback = std::move(callback);
  }

  void dispatch(const Frame& frame, bool is_fd)
  {
    RxCallback callback;
    {
      std::lock_guard<std::mutex> lock(callback_mutex);
      callback = rx_callback;
    }
    if (callback)
      {
        callback(frame, is_fd);
      }
  }

  void rx_loop()
  {
#ifdef _WIN32
    ZCAN_Receive_Data can_buf[64];
    ZCAN_ReceiveFD_Data fd_buf[64];

    while (running)
      {
        bool received = false;

        const UINT can_count = api->get_receive_num(channel, TYPE_CAN);
        if (can_count > 0)
          {
            const UINT count =
                api->receive(channel, can_buf, std::min<UINT>(can_count, 64),
                             10);
            for (UINT i = 0; i < count; ++i)
              {
                Frame frame;
                frame.can_id = can_buf[i].frame.can_id;
                frame.len =
                    std::min<uint8_t>(can_buf[i].frame.can_dlc, 8);
                frame.flags = 0;
                std::memcpy(frame.data, can_buf[i].frame.data, frame.len);
                dispatch(frame, false);
              }
            received = received || count > 0;
          }

        const UINT fd_count = api->get_receive_num(channel, TYPE_CANFD);
        if (fd_count > 0)
          {
            const UINT count =
                api->receive_fd(channel, fd_buf, std::min<UINT>(fd_count, 64),
                                10);
            for (UINT i = 0; i < count; ++i)
              {
                Frame frame;
                frame.can_id = fd_buf[i].frame.can_id;
                frame.len =
                    std::min<uint8_t>(fd_buf[i].frame.len, CANFD_MAX_DLEN);
                frame.flags = static_cast<uint8_t>(
                    fd_buf[i].frame.flags & (CANFD_BRS | CANFD_ESI));
                std::memcpy(frame.data, fd_buf[i].frame.data, frame.len);
                dispatch(frame, true);
              }
            received = received || count > 0;
          }

        if (!received)
          {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
          }
      }
#endif
  }

  Config config;
  Api* api{nullptr};
#ifdef _WIN32
  DEVICE_HANDLE device{nullptr};
  CHANNEL_HANDLE channel{nullptr};
  std::atomic<bool> running{false};
  std::thread rx_thread;
#endif
  std::mutex callback_mutex;
  RxCallback rx_callback;
  std::mutex write_mutex;
};

Channel::Channel(const Config& config)
    : impl_(std::make_unique<Impl>(config))
{
}

Channel::~Channel() = default;

void Channel::set_rx_callback(RxCallback callback)
{
  impl_->set_rx_callback(std::move(callback));
}

bool Channel::transmit_classic(uint32_t can_id, uint8_t dlc,
                               const uint8_t* data, std::string* error)
{
#ifdef _WIN32
  ZCAN_Transmit_Data transmit{};
  transmit.frame.can_id = can_id;
  transmit.frame.can_dlc = std::min<uint8_t>(dlc, 8);
  if (data != nullptr && transmit.frame.can_dlc > 0)
    {
      std::memcpy(transmit.frame.data, data, transmit.frame.can_dlc);
    }
  transmit.transmit_type = 0;

  std::lock_guard<std::mutex> lock(impl_->write_mutex);
  const UINT sent = impl_->api->transmit(impl_->channel, &transmit, 1);
  if (sent != 1)
    {
      set_error(error, "ZCAN_Transmit failed");
      return false;
    }
  return true;
#else
  (void)can_id;
  (void)dlc;
  (void)data;
  set_error(error, "ZLG backend is only available on Windows");
  return false;
#endif
}

bool Channel::transmit_fd(const Frame& frame, std::string* error)
{
#ifdef _WIN32
  ZCAN_TransmitFD_Data transmit{};
  transmit.frame.can_id = frame.can_id;
  transmit.frame.len = std::min<uint8_t>(frame.len, CANFD_MAX_DLEN);
  transmit.frame.flags = 0;
  if ((frame.flags & kFdFlagBrs) != 0)
    {
      transmit.frame.flags |= CANFD_BRS;
    }
  if ((frame.flags & kFdFlagEsi) != 0)
    {
      transmit.frame.flags |= CANFD_ESI;
    }
  std::memcpy(transmit.frame.data, frame.data, transmit.frame.len);
  transmit.transmit_type = 0;

  std::lock_guard<std::mutex> lock(impl_->write_mutex);
  const UINT sent = impl_->api->transmit_fd(impl_->channel, &transmit, 1);
  if (sent != 1)
    {
      set_error(error, "ZCAN_TransmitFD failed");
      return false;
    }
  return true;
#else
  (void)frame;
  set_error(error, "ZLG backend is only available on Windows");
  return false;
#endif
}
}  // namespace motors_win::zlg
