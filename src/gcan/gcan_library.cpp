// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty
//
// GCAN USBCANFD (ECANFDVCI64.dll) backend implementation.
//
// The GCAN SDK is NOT redistributed in this repository.  The Windows DLL is
// loaded dynamically at runtime from PATH / next to the executable /
// MOTORS_GCAN_DLL / MOTORS_GCAN_SDK_DIR.  ABI definitions below match the
// official ECanFDVci.h (USBCAN-II FD SDK).

#include "gcan_api.hpp"

#include <algorithm>
#include <array>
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
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace motors_win::gcan
{
namespace
{
#ifdef _WIN32
#define GCAN_CALL __stdcall
#else
#define GCAN_CALL
#endif

using GcanDword = uint32_t;
using GcanByte = uint8_t;

constexpr GcanDword kUsbCanFdDeviceType = 6;
constexpr GcanDword kStatusOk = 0;

constexpr uint8_t kReceiveGlobalStdAndExt = 3;
constexpr uint8_t kSendPassive = 1;

struct GcanInitConfig
{
  GcanByte CanReceMode;
  GcanByte CanSendMode;
  GcanDword NominalBitRate;
  GcanDword DataBitRate;
  GcanByte FilterUsedBits;
  GcanByte StdOrExdBits;
  GcanByte NominalBitRateSelect;
  GcanByte DataBitRateSelect;
  GcanDword StandardORExtendedfilter1;
  GcanDword StandardORExtendedfilter1Mask;
  GcanDword StandardORExtendedfilter2;
  GcanDword StandardORExtendedfilter2Mask;
  GcanDword StandardORExtendedfilter3;
  GcanDword StandardORExtendedfilter3Mask;
  GcanDword StandardORExtendedfilter4;
  GcanDword StandardORExtendedfilter4Mask;
  GcanDword StandardORExtendedfilter5;
  GcanDword StandardORExtendedfilter5Mask;
  GcanDword StandardORExtendedfilter6;
  GcanDword StandardORExtendedfilter6Mask;
  GcanDword StandardORExtendedfilter7;
  GcanDword StandardORExtendedfilter7Mask;
  GcanDword StandardORExtendedfilter8;
  GcanDword StandardORExtendedfilter8Mask;
};

struct GcanFrameType
{
  GcanByte proto : 1;        // 0 = CAN, 1 = CANFD
  GcanByte format : 1;       // 0 = standard, 1 = extended
  GcanByte type : 1;         // 0 = data, 1 = RTR
  GcanByte bitratemode : 1;  // BRS on/off
  GcanByte reserved : 4;
};

struct GcanTimestamp
{
  GcanByte mday;
  GcanByte hour;
  GcanByte minute;
  GcanByte second;
  uint16_t millisecond;
  uint16_t microsecond;
};

struct GcanCanFdObj
{
  GcanFrameType CanORCanfdType;
  GcanByte DataLen;
  GcanByte Reserved[2];
  GcanDword ID;
  GcanTimestamp TimeStamp;
  GcanByte Data[64];
};

static_assert(sizeof(GcanInitConfig) == 80,
              "GCAN INIT_CONFIG ABI size mismatch");
static_assert(sizeof(GcanCanFdObj) == 80,
              "GCAN CANFD_OBJ ABI size mismatch");

using OpenDeviceFdFn = GcanDword(GCAN_CALL*)(GcanDword, GcanDword);
using CloseDeviceFdFn = GcanDword(GCAN_CALL*)(GcanDword, GcanDword);
using InitCanFdFn = GcanDword(GCAN_CALL*)(GcanDword, GcanDword, GcanByte,
                                          GcanInitConfig*);
using StartCanFdFn = GcanDword(GCAN_CALL*)(GcanDword, GcanDword, GcanByte);
using StopCanFdFn = GcanDword(GCAN_CALL*)(GcanDword, GcanDword, GcanByte);
using TransmitFdFn = GcanDword(GCAN_CALL*)(GcanDword, GcanDword, GcanByte,
                                           GcanCanFdObj*, GcanDword);
using ReceiveFdFn = GcanDword(GCAN_CALL*)(GcanDword, GcanDword, GcanByte,
                                          GcanCanFdObj*, GcanDword*);

struct Api
{
#ifdef _WIN32
  HMODULE module{nullptr};
#endif
  OpenDeviceFdFn open_device{nullptr};
  CloseDeviceFdFn close_device{nullptr};
  InitCanFdFn init_can{nullptr};
  StartCanFdFn start_can{nullptr};
  StopCanFdFn stop_can{nullptr};
  TransmitFdFn transmit{nullptr};
  ReceiveFdFn receive{nullptr};
};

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

void set_error(std::string* error, const std::string& message)
{
  if (error != nullptr)
    {
      *error = message;
    }
}

uint8_t map_arbitration_bitrate(uint32_t bitrate)
{
  switch (bitrate)
    {
    case 1000000:
      return 0;
    case 800000:
      return 1;
    case 500000:
      return 2;
    case 400000:
      return 3;
    case 250000:
      return 4;
    case 200000:
      return 5;
    case 125000:
      return 6;
    case 100000:
      return 7;
    case 80000:
      return 8;
    case 62500:
      return 9;
    case 50000:
      return 10;
    case 40000:
      return 11;
    case 25000:
      return 12;
    case 20000:
      return 13;
    case 10000:
      return 14;
    case 5000:
      return 15;
    default:
      return 0xFF;
    }
}

uint8_t map_data_bitrate(uint32_t bitrate)
{
  switch (bitrate)
    {
    case 5000000:
      return 0;
    case 4000000:
      return 1;
    case 2000000:
      return 2;
    case 1000000:
      return 3;
    case 800000:
      return 4;
    case 500000:
      return 5;
    case 400000:
      return 6;
    case 250000:
      return 7;
    case 200000:
      return 8;
    case 125000:
      return 9;
    case 100000:
      return 10;
    case 80000:
      return 11;
    case 62500:
      return 12;
    case 50000:
      return 13;
    case 40000:
      return 14;
    case 25000:
      return 15;
    case 20000:
      return 16;
    case 10000:
      return 17;
    case 5000:
      return 18;
    default:
      return 0xFF;
    }
}

#ifdef _WIN32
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
  const char* explicit_dll = std::getenv("MOTORS_GCAN_DLL");
  if (explicit_dll != nullptr && *explicit_dll != '\0')
    {
      candidates.emplace_back(explicit_dll);
    }
  const char* sdk_dir = std::getenv("MOTORS_GCAN_SDK_DIR");
  if (sdk_dir != nullptr && *sdk_dir != '\0')
    {
      std::string dir = sdk_dir;
      if (!dir.empty() && dir.back() != '\\' && dir.back() != '/')
        {
          dir.push_back('\\');
        }
      candidates.push_back(dir + "ECANFDVCI64.dll");
    }
  candidates.emplace_back("ECANFDVCI64.dll");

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
      failure = "failed to load ECANFDVCI64.dll (tried: " + tried +
                "). Install the GCAN USBCANFD SDK/driver and put "
                "ECANFDVCI64.dll + GCANUSB_x64.dll in PATH, next to the "
                "executable, or set MOTORS_GCAN_DLL.";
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
  resolve(loaded.open_device, "OpenDeviceFD");
  resolve(loaded.close_device, "CloseDeviceFD");
  resolve(loaded.init_can, "InitCANFD");
  resolve(loaded.start_can, "StartCANFD");
  resolve(loaded.stop_can, "StopCANFD");
  resolve(loaded.transmit, "TransmitFD");
  resolve(loaded.receive, "ReceiveFD");

  if (!ok)
    {
      FreeLibrary(module);
      failed = true;
      failure = "ECANFDVCI64.dll is missing required symbol(s): " + missing;
      set_error(error, failure);
      return nullptr;
    }

  api = loaded;
  ready = true;
  return &api;
}
#else
Api* load_api(std::string* error)
{
  set_error(error, "GCAN backend is only available on Windows");
  return nullptr;
}
#endif

class Session;

std::mutex g_sessions_mutex;
std::unordered_map<unsigned int, std::weak_ptr<Session>> g_sessions;

class Session
{
 public:
  static std::shared_ptr<Session> get(unsigned int device_index);

  explicit Session(unsigned int device_index) : device_index_(device_index)
  {
    std::string error;
    api_ = load_api(&error);
    if (api_ == nullptr)
      {
        throw std::runtime_error("motors-win gcan: " + error);
      }
#ifdef _WIN32
    const GcanDword status =
        api_->open_device(kUsbCanFdDeviceType, device_index_);
    if (status != kStatusOk)
      {
        throw std::runtime_error("motors-win gcan: OpenDeviceFD failed (index=" +
                                 std::to_string(device_index_) +
                                 ", code=" + std::to_string(status) + ")");
      }
    running_ = true;
    poll_thread_ = std::thread([this]() { poll_loop(); });
#endif
  }

  ~Session()
  {
#ifdef _WIN32
    running_ = false;
    if (poll_thread_.joinable())
      {
        poll_thread_.join();
      }
    {
      std::lock_guard<std::mutex> lock(api_mutex_);
      if (api_ != nullptr)
        {
          for (unsigned int ch = 0; ch < 2; ++ch)
            {
              if (active_[ch])
                {
                  api_->stop_can(kUsbCanFdDeviceType, device_index_,
                                 static_cast<GcanByte>(ch));
                }
            }
          api_->close_device(kUsbCanFdDeviceType, device_index_);
        }
    }
#endif
  }

  bool configure_channel(unsigned int channel, const Config& config,
                         std::string* error)
  {
#ifdef _WIN32
    const uint8_t nominal = map_arbitration_bitrate(config.bitrate);
    const uint8_t data = map_data_bitrate(config.data_bitrate);
    if (nominal == 0xFF || data == 0xFF)
      {
        set_error(error,
                  "unsupported GCAN bitrate (arbitration=" +
                      std::to_string(config.bitrate) +
                      ", data=" + std::to_string(config.data_bitrate) + ")");
        return false;
      }

    std::lock_guard<std::mutex> lock(api_mutex_);
    GcanInitConfig init{};
    init.CanReceMode = kReceiveGlobalStdAndExt;
    init.CanSendMode = kSendPassive;
    init.NominalBitRateSelect = nominal;
    init.DataBitRateSelect = data;
    GcanDword status = api_->init_can(kUsbCanFdDeviceType, device_index_,
                                      static_cast<GcanByte>(channel), &init);
    if (status != kStatusOk)
      {
        set_error(error, "InitCANFD failed (code=" + std::to_string(status) +
                             ")");
        return false;
      }
    status = api_->start_can(kUsbCanFdDeviceType, device_index_,
                             static_cast<GcanByte>(channel));
    if (status != kStatusOk)
      {
        set_error(error, "StartCANFD failed (code=" + std::to_string(status) +
                             ")");
        return false;
      }
    active_[channel] = true;
    // The vendor manual recommends waiting 10 ms after StartCANFD before TX.
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return true;
#else
    (void)channel;
    (void)config;
    set_error(error, "GCAN backend is only available on Windows");
    return false;
#endif
  }

  void stop_channel(unsigned int channel)
  {
#ifdef _WIN32
    std::lock_guard<std::mutex> lock(api_mutex_);
    if (channel < active_.size() && active_[channel])
      {
        api_->stop_can(kUsbCanFdDeviceType, device_index_,
                       static_cast<GcanByte>(channel));
        active_[channel] = false;
      }
#else
    (void)channel;
#endif
  }

  void set_callback(unsigned int channel, RxCallback callback)
  {
    if (channel >= callbacks_.size())
      {
        return;
      }
    std::lock_guard<std::mutex> lock(callback_mutex_);
    callbacks_[channel] = std::move(callback);
  }

  void clear_callback(unsigned int channel)
  {
    if (channel >= callbacks_.size())
      {
        return;
      }
    std::lock_guard<std::mutex> lock(callback_mutex_);
    callbacks_[channel] = nullptr;
  }

  bool transmit(unsigned int channel, const Frame& frame, std::string* error)
  {
#ifdef _WIN32
    GcanCanFdObj obj{};
    obj.CanORCanfdType.proto = frame.fd ? 1 : 0;
    obj.CanORCanfdType.format = frame.extended ? 1 : 0;
    obj.CanORCanfdType.type = frame.rtr ? 1 : 0;
    obj.CanORCanfdType.bitratemode = (frame.fd && frame.brs) ? 1 : 0;
    obj.DataLen = std::min<uint8_t>(frame.len, sizeof(obj.Data));
    obj.ID = frame.id;
    std::memcpy(obj.Data, frame.data, obj.DataLen);

    std::lock_guard<std::mutex> lock(api_mutex_);
    const GcanDword status =
        api_->transmit(kUsbCanFdDeviceType, device_index_,
                       static_cast<GcanByte>(channel), &obj, 1);
    if (status != kStatusOk)
      {
        set_error(error, "TransmitFD failed (code=" + std::to_string(status) +
                             ")");
        return false;
      }
    return true;
#else
    (void)channel;
    (void)frame;
    set_error(error, "GCAN backend is only available on Windows");
    return false;
#endif
  }

 private:
  void poll_loop()
  {
#ifdef _WIN32
    GcanCanFdObj buffer[32];
    while (running_)
      {
        bool received = false;
        for (unsigned int ch = 0; ch < 2; ++ch)
          {
            GcanDword count = 32;
            GcanDword status = 0;
            {
              std::lock_guard<std::mutex> lock(api_mutex_);
              if (!active_[ch])
                {
                  continue;
                }
              status = api_->receive(kUsbCanFdDeviceType, device_index_,
                                     static_cast<GcanByte>(ch), buffer, &count);
            }
            if (status != kStatusOk || count == 0)
              {
                continue;
              }
            received = true;

            std::lock_guard<std::mutex> lock(callback_mutex_);
            RxCallback callback = callbacks_[ch];
            if (!callback)
              {
                continue;
              }
            const GcanDword limit = std::min<GcanDword>(count, 32);
            for (GcanDword i = 0; i < limit; ++i)
              {
                Frame frame;
                frame.id = buffer[i].ID;
                frame.len = std::min<uint8_t>(
                    buffer[i].DataLen,
                    buffer[i].CanORCanfdType.proto != 0 ? 64 : 8);
                frame.extended = buffer[i].CanORCanfdType.format != 0;
                frame.rtr = buffer[i].CanORCanfdType.type != 0;
                frame.fd = buffer[i].CanORCanfdType.proto != 0;
                frame.brs = buffer[i].CanORCanfdType.bitratemode != 0;
                std::memcpy(frame.data, buffer[i].Data, frame.len);
                callback(frame);
              }
          }
        if (!received)
          {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
          }
      }
#endif
  }

  unsigned int device_index_;
  Api* api_{nullptr};
  std::mutex api_mutex_;
  std::mutex callback_mutex_;
  std::array<RxCallback, 2> callbacks_{};
  std::array<bool, 2> active_{{false, false}};
#ifdef _WIN32
  std::atomic<bool> running_{false};
  std::thread poll_thread_;
#endif
};

std::shared_ptr<Session> Session::get(unsigned int device_index)
{
  std::lock_guard<std::mutex> lock(g_sessions_mutex);
  auto it = g_sessions.find(device_index);
  if (it != g_sessions.end())
    {
      if (auto existing = it->second.lock())
        {
          return existing;
        }
    }
  auto created = std::make_shared<Session>(device_index);
  g_sessions[device_index] = created;
  return created;
}
}  // namespace

Config parse_config(const std::string& interface)
{
  Config config;
  config.bitrate = env_u32("MOTORS_GCAN_BITRATE", config.bitrate);
  config.data_bitrate = env_u32("MOTORS_GCAN_DBITRATE", config.data_bitrate);

  std::string value = interface;
  constexpr const char* kGcanPrefix = "gcan:";
  constexpr const char* kGfcanPrefix = "gfcan:";
  if (value.rfind(kGcanPrefix, 0) == 0)
    {
      value.erase(0, std::strlen(kGcanPrefix));
    }
  else if (value.rfind(kGfcanPrefix, 0) == 0)
    {
      value.erase(0, std::strlen(kGfcanPrefix));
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
              "motors-win gcan: invalid bitrate in interface '" + interface +
              "'");
        }
      config.bitrate = abit;
      if (slash != std::string::npos)
        {
          uint32_t dbit = config.data_bitrate;
          if (!parse_u32(rates.substr(slash + 1), &dbit))
            {
              throw std::runtime_error(
                  "motors-win gcan: invalid data bitrate in interface '" +
                  interface + "'");
            }
          config.data_bitrate = dbit;
        }
    }

  const auto colon = value.find(':');
  if (colon == std::string::npos)
    {
      throw std::runtime_error(
          "motors-win gcan: invalid interface '" + interface +
          "' (expected gcan:<dev>:<ch>)");
    }
  const std::string dev_text = value.substr(0, colon);
  const std::string ch_text = value.substr(colon + 1);
  uint32_t device_index = 0;
  uint32_t channel = 0;
  if (!parse_u32(dev_text, &device_index) || !parse_u32(ch_text, &channel))
    {
      throw std::runtime_error(
          "motors-win gcan: invalid device/channel index in interface '" +
          interface + "'");
    }
  if (channel > 1)
    {
      throw std::runtime_error(
          "motors-win gcan: channel must be 0 or 1 (USBCANFD has 2 channels)");
    }
  config.device_index = device_index;
  config.channel = channel;
  return config;
}

struct Channel::Impl
{
  explicit Impl(const Config& config)
  {
    session = Session::get(config.device_index);
    channel = config.channel;
    std::string error;
    if (!session->configure_channel(channel, config, &error))
      {
        session->stop_channel(channel);
        throw std::runtime_error("motors-win gcan: " + error);
      }
  }

  ~Impl()
  {
    session->clear_callback(channel);
    session->stop_channel(channel);
    session.reset();
  }

  std::shared_ptr<Session> session;
  unsigned int channel{0};
};

Channel::Channel(const Config& config)
    : impl_(std::make_unique<Impl>(config))
{
}

Channel::~Channel() = default;

void Channel::set_rx_callback(RxCallback callback)
{
  impl_->session->set_callback(impl_->channel, std::move(callback));
}

bool Channel::transmit(const Frame& frame, std::string* error)
{
  return impl_->session->transmit(impl_->channel, frame, error);
}
}  // namespace motors_win::gcan
