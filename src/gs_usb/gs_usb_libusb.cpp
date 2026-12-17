// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty
//
// gs_usb transport over libusb/WinUSB.
//
// A gs_usb adapter exposes several CAN channels behind one USB interface and
// one bulk IN endpoint.  The RX endpoint multiplexes all channels, so a single
// DeviceSession owns the libusb handle and one RX reader thread, and fans
// frames out to per-channel subscribers.  GsUsbChannel is the per-channel
// facade returned to the CAN / CAN-FD backends.

#include "gs_usb_device.hpp"
#include "gs_usb_protocol.hpp"

#ifdef MOTORS_WIN_HAVE_LIBUSB
#include <libusb.h>
#endif

#include <array>
#include <chrono>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <vector>

namespace motors_win
{
namespace
{
uint32_t parse_rate(const char* name, uint32_t fallback)
{
  const char* value = std::getenv(name);
  if (value == nullptr || *value == '\0')
    {
      return fallback;
    }

  char* end = nullptr;
  const unsigned long parsed = std::strtoul(value, &end, 10);
  if (end == value || *end != '\0' || parsed == 0)
    {
      return fallback;
    }

  return static_cast<uint32_t>(parsed);
}

bool parse_one_shot()
{
  const char* value = std::getenv("MOTORS_GSUSB_ONE_SHOT");
  return value != nullptr && value[0] == '1';
}

void set_error(std::string* error, const std::string& message)
{
  if (error != nullptr)
    {
      *error = message;
    }
}
}  // namespace

bool parse_interface(const std::string& interface, GsUsbAddress* address)
{
  if (address == nullptr)
    {
      return false;
    }

  GsUsbAddress parsed;
  parsed.bitrate = parse_rate("MOTORS_GSUSB_BITRATE", parsed.bitrate);
  parsed.data_bitrate =
      parse_rate("MOTORS_GSUSB_DBITRATE", parsed.data_bitrate);

  if (interface.size() == 4 && interface.compare(0, 3, "can") == 0 &&
      std::isdigit(static_cast<unsigned char>(interface[3])) != 0)
    {
      const int channel = interface[3] - '0';
      if (channel < 0 || channel > 3)
        {
          return false;
        }
      parsed.device_index = 0;
      parsed.channel = static_cast<uint8_t>(channel);
      *address = parsed;
      return true;
    }

  if (interface.compare(0, 5, "gsusb") != 0)
    {
      return false;
    }

  const char* start = interface.c_str() + 5;
  char* end = nullptr;
  const long index = std::strtol(start, &end, 10);
  if (end == start || index < 0)
    {
      return false;
    }
  parsed.device_index = static_cast<int>(index);

  if (*end == '\0')
    {
      parsed.channel = 0;
      *address = parsed;
      return true;
    }

  if (std::strncmp(end, ":ch", 3) == 0 &&
      std::isdigit(static_cast<unsigned char>(end[3])) != 0 &&
      end[4] == '\0')
    {
      const int channel = end[3] - '0';
      if (channel < 0 || channel > 3)
        {
          return false;
        }
      parsed.channel = static_cast<uint8_t>(channel);
      *address = parsed;
      return true;
    }

  return false;
}

#ifdef MOTORS_WIN_HAVE_LIBUSB

namespace
{
bool calc_timing(const gs_usb::BtConst& caps, uint32_t bitrate,
                 double sample_point, gs_usb::BitTiming* out)
{
  if (caps.fclk_can == 0 || bitrate == 0 || out == nullptr)
    {
      return false;
    }

  const uint32_t brp_inc = caps.brp_inc == 0 ? 1 : caps.brp_inc;
  for (uint64_t brp = caps.brp_min; brp <= caps.brp_max; brp += brp_inc)
    {
      const uint64_t denom = brp * static_cast<uint64_t>(bitrate);
      if (denom == 0 || caps.fclk_can % denom != 0)
        {
          continue;
        }

      const uint64_t total = caps.fclk_can / denom;
      if (total < 8 || total > 25)
        {
          continue;
        }

      const uint64_t seg1_plus =
          static_cast<uint64_t>(sample_point * static_cast<double>(total) +
                                0.5);
      if (seg1_plus < 2 || seg1_plus >= total)
        {
          continue;
        }

      const uint64_t seg1 = seg1_plus - 1;
      const uint64_t seg2 = total - seg1_plus;
      if (seg1 < caps.tseg1_min || seg1 > caps.tseg1_max ||
          seg2 < caps.tseg2_min || seg2 > caps.tseg2_max ||
          caps.sjw_max < 1)
        {
          continue;
        }

      out->prop_seg = static_cast<uint32_t>(seg1);
      out->phase_seg1 = 0;
      out->phase_seg2 = static_cast<uint32_t>(seg2);
      out->sjw = 1;
      out->brp = static_cast<uint32_t>(brp);
      return true;
    }

  return false;
}

std::once_flag g_libusb_once;
libusb_context* g_libusb_ctx = nullptr;
bool g_libusb_ok = false;

bool ensure_libusb(std::string* error)
{
  std::call_once(g_libusb_once, []() {
    g_libusb_ok = libusb_init(&g_libusb_ctx) == 0;
  });

  if (!g_libusb_ok)
    {
      set_error(error, "libusb_init failed");
    }
  return g_libusb_ok;
}

class DeviceSession
{
 public:
  static std::shared_ptr<DeviceSession> create(int device_index,
                                               std::string* error);
  ~DeviceSession();

  DeviceSession(const DeviceSession&) = delete;
  DeviceSession& operator=(const DeviceSession&) = delete;

  bool configure(uint8_t channel, bool fd, const GsUsbAddress& address,
                 std::string* error);
  bool stop_channel(uint8_t channel);
  bool transmit(const gs_usb::HostFrame& frame, std::string* error);
  void subscribe(uint8_t channel, GsUsbRxCallback callback);
  void unsubscribe(uint8_t channel);

 private:
  explicit DeviceSession(libusb_device_handle* handle)
      : handle_(handle)
  {
  }

  bool control(bool in, uint8_t request, uint16_t value, void* data,
               uint16_t length, std::string* error);
  bool set_host_format(std::string* error);
  bool write_timing(uint8_t request, uint8_t channel,
                    const gs_usb::BitTiming& timing, std::string* error);
  void rx_loop();
  void dispatch(const gs_usb::HostFrame& frame);

  libusb_device_handle* handle_{nullptr};
  std::mutex control_mutex_;
  std::mutex host_format_mutex_;
  std::mutex tx_mutex_;
  std::mutex callback_mutex_;
  std::array<GsUsbRxCallback, 4> callbacks_{};
  std::thread rx_thread_;
  std::atomic<bool> running_{false};
  bool host_format_sent_{false};
  uint8_t channel_count_{4};
};

std::mutex g_registry_mutex;
std::unordered_map<int, std::weak_ptr<DeviceSession>> g_registry;

std::shared_ptr<DeviceSession> DeviceSession::create(int device_index,
                                                     std::string* error)
{
  if (!ensure_libusb(error))
    {
      return nullptr;
    }

  libusb_device** list = nullptr;
  const ssize_t count = libusb_get_device_list(g_libusb_ctx, &list);
  if (count < 0)
    {
      set_error(error, "libusb_get_device_list failed");
      return nullptr;
    }

  libusb_device* target = nullptr;
  int seen = 0;
  for (ssize_t i = 0; i < count; ++i)
    {
      libusb_device_descriptor descriptor{};
      if (libusb_get_device_descriptor(list[i], &descriptor) != 0)
        {
          continue;
        }
      if (descriptor.idVendor != gs_usb::kVID ||
          descriptor.idProduct != gs_usb::kPID)
        {
          continue;
        }
      if (seen == device_index)
        {
          target = list[i];
          break;
        }
      ++seen;
    }

  if (target == nullptr)
    {
      libusb_free_device_list(list, 1);
      set_error(error, "no gs_usb adapter at index " +
                           std::to_string(device_index));
      return nullptr;
    }

  libusb_device_handle* handle = nullptr;
  if (libusb_open(target, &handle) != 0)
    {
      libusb_free_device_list(list, 1);
      set_error(error, "libusb_open failed");
      return nullptr;
    }
  libusb_free_device_list(list, 1);

#if defined(LIBUSB_API_VERSION) && LIBUSB_API_VERSION >= 0x01000103
  libusb_set_auto_detach_kernel_driver(handle, 1);
#endif

  if (libusb_claim_interface(handle, 0) != 0)
    {
      libusb_close(handle);
      set_error(error, "libusb_claim_interface(0) failed");
      return nullptr;
    }

  auto session = std::shared_ptr<DeviceSession>(new DeviceSession(handle));

  if (!session->set_host_format(error))
    {
      return nullptr;
    }

  gs_usb::DeviceConfig config{};
  if (!session->control(true, gs_usb::kDeviceConfig, 0, &config,
                        sizeof(config), error))
    {
      return nullptr;
    }
  session->channel_count_ = static_cast<uint8_t>(config.icount + 1);
  if (session->channel_count_ == 0 || session->channel_count_ > 4)
    {
      session->channel_count_ = 4;
    }

  session->running_ = true;
  session->rx_thread_ = std::thread([ptr = session.get()]() { ptr->rx_loop(); });
  return session;
}

DeviceSession::~DeviceSession()
{
  running_ = false;
  if (rx_thread_.joinable())
    {
      rx_thread_.join();
    }
  if (handle_ != nullptr)
    {
      libusb_release_interface(handle_, 0);
      libusb_close(handle_);
    }
}

bool DeviceSession::control(bool in, uint8_t request, uint16_t value,
                            void* data, uint16_t length, std::string* error)
{
  std::lock_guard<std::mutex> lock(control_mutex_);
  const uint8_t type =
      (in ? LIBUSB_ENDPOINT_IN : LIBUSB_ENDPOINT_OUT) |
      LIBUSB_REQUEST_TYPE_VENDOR | LIBUSB_RECIPIENT_INTERFACE;
  const int rc = libusb_control_transfer(handle_, type, request, value, 0,
                                         static_cast<unsigned char*>(data),
                                         length, 1000);
  if (rc < 0)
    {
      set_error(error, "control request " + std::to_string(request) +
                           " failed: " + libusb_error_name(rc));
      return false;
    }
  if (in && rc != static_cast<int>(length))
    {
      set_error(error, "control request " + std::to_string(request) +
                           " short read");
      return false;
    }
  return true;
}

bool DeviceSession::set_host_format(std::string* error)
{
  std::lock_guard<std::mutex> lock(host_format_mutex_);
  if (host_format_sent_)
    {
      return true;
    }

  gs_usb::HostConfig config{0x0000beefu};
  if (!control(false, gs_usb::kHostFormat, 1, &config, sizeof(config), error))
    {
      return false;
    }

  host_format_sent_ = true;
  return true;
}

bool DeviceSession::write_timing(uint8_t request, uint8_t channel,
                                 const gs_usb::BitTiming& timing,
                                 std::string* error)
{
  return control(false, request, channel,
                 const_cast<gs_usb::BitTiming*>(&timing), sizeof(timing),
                 error);
}

bool DeviceSession::configure(uint8_t channel, bool fd,
                              const GsUsbAddress& address,
                              std::string* error)
{
  if (channel >= channel_count_)
    {
      set_error(error, "gs_usb channel out of range");
      return false;
    }

  if (!set_host_format(error))
    {
      return false;
    }

  gs_usb::BtConstExtended caps{};
  if (!control(true, gs_usb::kBtConstExt, channel, &caps, sizeof(caps), error))
    {
      return false;
    }

  if (fd && (caps.nominal.feature & gs_usb::kFeatureFd) == 0)
    {
      set_error(error, "gs_usb adapter does not advertise CAN-FD");
      return false;
    }

  gs_usb::BitTiming nominal{};
  if (!calc_timing(caps.nominal, address.bitrate, 0.875, &nominal))
    {
      set_error(error, "cannot derive nominal bit timing for " +
                           std::to_string(address.bitrate));
      return false;
    }
  if (!write_timing(gs_usb::kBittiming, channel, nominal, error))
    {
      return false;
    }

  if (fd)
    {
      gs_usb::BtConst data_caps{};
      data_caps.feature = caps.nominal.feature;
      data_caps.fclk_can = caps.nominal.fclk_can;
      data_caps.tseg1_min = caps.dtseg1_min;
      data_caps.tseg1_max = caps.dtseg1_max;
      data_caps.tseg2_min = caps.dtseg2_min;
      data_caps.tseg2_max = caps.dtseg2_max;
      data_caps.sjw_max = caps.dsjw_max;
      data_caps.brp_min = caps.dbrp_min;
      data_caps.brp_max = caps.dbrp_max;
      data_caps.brp_inc = caps.dbrp_inc;

      gs_usb::BitTiming data{};
      if (!calc_timing(data_caps, address.data_bitrate, 0.75, &data))
        {
          set_error(error, "cannot derive data bit timing for " +
                               std::to_string(address.data_bitrate));
          return false;
        }
      if (!write_timing(gs_usb::kDataBittiming, channel, data, error))
        {
          return false;
        }
    }

  gs_usb::DeviceMode mode{};
  mode.mode = 1;
  mode.flags = (fd ? gs_usb::kModeFd : 0) |
               (parse_one_shot() ? gs_usb::kModeOneShot : 0);
  return control(false, gs_usb::kMode, channel, &mode, sizeof(mode), error);
}

bool DeviceSession::stop_channel(uint8_t channel)
{
  gs_usb::DeviceMode mode{};
  mode.mode = 0;
  return control(false, gs_usb::kMode, channel, &mode, sizeof(mode), nullptr);
}

bool DeviceSession::transmit(const gs_usb::HostFrame& frame,
                             std::string* error)
{
  std::lock_guard<std::mutex> lock(tx_mutex_);
  const size_t length = (frame.flags & gs_usb::kFlagFd) != 0
                            ? gs_usb::kFdWireLen
                            : gs_usb::kClassicWireLen;
  int transferred = 0;
  const int rc = libusb_bulk_transfer(
      handle_, gs_usb::kEpOut,
      reinterpret_cast<unsigned char*>(const_cast<gs_usb::HostFrame*>(&frame)),
      static_cast<int>(length), &transferred, 1000);
  if (rc < 0)
    {
      set_error(error, std::string("bulk OUT failed: ") +
                           libusb_error_name(rc));
      return false;
    }
  if (static_cast<size_t>(transferred) != length)
    {
      set_error(error, "bulk OUT short write");
      return false;
    }
  return true;
}

void DeviceSession::subscribe(uint8_t channel, GsUsbRxCallback callback)
{
  if (channel >= callbacks_.size())
    {
      return;
    }
  std::lock_guard<std::mutex> lock(callback_mutex_);
  callbacks_[channel] = std::move(callback);
}

void DeviceSession::unsubscribe(uint8_t channel)
{
  if (channel >= callbacks_.size())
    {
      return;
    }
  std::lock_guard<std::mutex> lock(callback_mutex_);
  callbacks_[channel] = nullptr;
}

void DeviceSession::dispatch(const gs_usb::HostFrame& frame)
{
  if (frame.channel >= callbacks_.size())
    {
      return;
    }

  GsUsbRxCallback callback;
  {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    callback = callbacks_[frame.channel];
  }
  if (!callback)
    {
      return;
    }

  GsUsbFrame out;
  out.can_id = frame.can_id;
  out.dlc = frame.can_dlc;
  out.channel = frame.channel;
  out.flags = frame.flags;
  out.reserved = frame.reserved;
  std::memcpy(out.data, frame.data, sizeof(out.data));
  callback(out);
}

void DeviceSession::rx_loop()
{
  std::vector<uint8_t> pending;
  uint8_t buffer[4096];

  while (running_)
    {
      int transferred = 0;
      const int rc = libusb_bulk_transfer(handle_, gs_usb::kEpIn, buffer,
                                          sizeof(buffer), &transferred, 100);
      if (rc == LIBUSB_ERROR_TIMEOUT || rc == LIBUSB_ERROR_INTERRUPTED)
        {
          continue;
        }
      if (rc < 0)
        {
          if (!running_)
            {
              break;
            }
          std::this_thread::sleep_for(std::chrono::milliseconds(10));
          continue;
        }

      pending.insert(pending.end(), buffer, buffer + transferred);

      size_t offset = 0;
      while (pending.size() - offset >= 12)
        {
          const uint8_t flags = pending[offset + 10];
          const size_t wire = (flags & gs_usb::kFlagFd) != 0
                                  ? gs_usb::kFdWireLen
                                  : gs_usb::kClassicWireLen;
          if (pending.size() - offset < wire)
            {
              break;
            }

          gs_usb::HostFrame frame{};
          std::memcpy(&frame, pending.data() + offset, wire);
          offset += wire;

          // echo_id != 0xffffffff is a TX completion echo, not RX data.
          if (frame.echo_id == gs_usb::kEchoIdRx)
            {
              dispatch(frame);
            }
        }

      if (offset != 0)
        {
          pending.erase(pending.begin(), pending.begin() + offset);
        }
      if (pending.size() > 64 * 1024)
        {
          pending.clear();
        }
    }
}

class ChannelFacade final : public GsUsbChannel
{
 public:
  ChannelFacade(std::shared_ptr<DeviceSession> session, uint8_t channel)
      : session_(std::move(session)), channel_(channel)
  {
  }

  ~ChannelFacade() override { stop(); }

  void set_rx_callback(GsUsbRxCallback callback) override
  {
    callback_ = std::move(callback);
  }

  bool start(bool fd, const GsUsbAddress& address, std::string* error) override
  {
    stop();
    if (!callback_)
      {
        set_error(error, "gs_usb channel started without RX callback");
        return false;
      }
    if (!session_->configure(channel_, fd, address, error))
      {
        return false;
      }
    session_->subscribe(channel_, callback_);
    started_ = true;
    return true;
  }

  void stop() override
  {
    if (!started_)
      {
        return;
      }
    session_->unsubscribe(channel_);
    session_->stop_channel(channel_);
    started_ = false;
  }

  bool transmit(const GsUsbFrame& frame, std::string* error) override
  {
    gs_usb::HostFrame host{};
    host.echo_id = 0;
    host.can_id = frame.can_id;
    host.can_dlc = frame.dlc;
    host.channel = channel_;
    host.flags = frame.flags;
    host.reserved = frame.reserved;
    std::memcpy(host.data, frame.data, sizeof(host.data));
    return session_->transmit(host, error);
  }

 private:
  std::shared_ptr<DeviceSession> session_;
  uint8_t channel_{0};
  bool started_{false};
  GsUsbRxCallback callback_;
};
}  // namespace

std::unique_ptr<GsUsbChannel> open_channel(const GsUsbAddress& address,
                                           std::string* error)
{
  std::shared_ptr<DeviceSession> session;
  {
    std::lock_guard<std::mutex> lock(g_registry_mutex);
    auto it = g_registry.find(address.device_index);
    if (it != g_registry.end())
      {
        session = it->second.lock();
      }
    if (!session)
      {
        session = DeviceSession::create(address.device_index, error);
        if (!session)
          {
            return nullptr;
          }
        g_registry[address.device_index] = session;
      }
  }

  return std::make_unique<ChannelFacade>(session, address.channel);
}

#else  // !MOTORS_WIN_HAVE_LIBUSB

std::unique_ptr<GsUsbChannel> open_channel(const GsUsbAddress&, std::string* error)
{
  set_error(error, "motors-win was built without libusb");
  return nullptr;
}

#endif  // MOTORS_WIN_HAVE_LIBUSB
}  // namespace motors_win
