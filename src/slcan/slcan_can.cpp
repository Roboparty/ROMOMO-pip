// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty
//
// slcan (serial ASCII CAN) implementation of MotorsCAN.
//
// Interface syntax: "slcan:<port>" or "slcan:<port>@<bitrate>"
// Examples: "slcan:COM3", "slcan:COM3@1000000", "slcan:/dev/ttyUSB0@500000".
//
// The standard slcan protocol supports classic CAN only; CAN-FD requests are
// rejected by the CAN-FD factory with a clear error.

#include "can_iso.hpp"
#include "motors_win_backend.hpp"
#include "serial_port.hpp"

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
#include <unordered_map>
#include <utility>
#include <vector>

namespace motors_win
{
namespace
{
struct SlcanConfig
{
  std::string port;
  uint32_t bitrate{1000000};
  uint32_t uart_baud{115200};
};

bool parse_u32(const std::string& text, uint32_t* value)
{
  if (text.empty() || value == nullptr)
    {
      return false;
    }
  char* end = nullptr;
  const unsigned long parsed = std::strtoul(text.c_str(), &end, 10);
  if (end == text.c_str() || *end != '\0' || parsed == 0 ||
      parsed > 0xFFFFFFFFul)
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

SlcanConfig parse_slcan_interface(const std::string& interface)
{
  SlcanConfig config;
  config.bitrate = env_u32("MOTORS_SLCAN_BITRATE", config.bitrate);
  config.uart_baud = env_u32("MOTORS_SLCAN_BAUD", config.uart_baud);

  std::string value = interface;
  constexpr const char* kPrefix = "slcan:";
  if (value.rfind(kPrefix, 0) == 0)
    {
      value.erase(0, std::strlen(kPrefix));
    }

  const auto at = value.rfind('@');
  if (at != std::string::npos)
    {
      const std::string rate = value.substr(at + 1);
      value.erase(at);
      if (!parse_u32(rate, &config.bitrate))
        {
          throw std::runtime_error(
              "motors-win slcan: invalid bitrate in interface '" + interface +
              "'");
        }
    }

  if (value.empty())
    {
      throw std::runtime_error(
          "motors-win slcan: missing serial port name in interface '" +
          interface + "'");
    }

  config.port = value;
  return config;
}

const char* slcan_bitrate_command(uint32_t bitrate)
{
  switch (bitrate)
    {
    case 10000:
      return "S0";
    case 20000:
      return "S1";
    case 50000:
      return "S2";
    case 100000:
      return "S3";
    case 125000:
      return "S4";
    case 250000:
      return "S5";
    case 500000:
      return "S6";
    case 800000:
      return "S7";
    case 1000000:
      return "S8";
    default:
      return nullptr;
    }
}

int hex_value(char c)
{
  if (c >= '0' && c <= '9')
    {
      return c - '0';
    }
  if (c >= 'a' && c <= 'f')
    {
      return c - 'a' + 10;
    }
  if (c >= 'A' && c <= 'F')
    {
      return c - 'A' + 10;
    }
  return -1;
}

bool parse_hex(const std::string& text, std::size_t offset, std::size_t digits,
               uint32_t* value)
{
  if (text.size() < offset + digits || value == nullptr)
    {
      return false;
    }
  uint32_t result = 0;
  for (std::size_t i = 0; i < digits; ++i)
    {
      const int digit = hex_value(text[offset + i]);
      if (digit < 0)
        {
          return false;
        }
      result = (result << 4) | static_cast<uint32_t>(digit);
    }
  *value = result;
  return true;
}

char hex_digit(unsigned int value)
{
  static constexpr char kDigits[] = "0123456789ABCDEF";
  return kDigits[value & 0xFu];
}

class SlcanCAN final : public MotorsCAN
{
 public:
  explicit SlcanCAN(const std::string& interface)
  {
    ensure_logger();
    const SlcanConfig config = parse_slcan_interface(interface);
    interface_ = interface;

    std::string error;
    if (!port_.open(config.port, config.uart_baud, &error))
      {
        throw std::runtime_error("motors-win slcan: " + error);
      }

    const char* bitrate_cmd = slcan_bitrate_command(config.bitrate);
    if (bitrate_cmd == nullptr)
      {
        port_.close();
        throw std::runtime_error(
            "motors-win slcan: unsupported CAN bitrate " +
            std::to_string(config.bitrate) + " (supported: 10k, 20k, 50k, "
            "100k, 125k, 250k, 500k, 800k, 1M)");
      }

    // Standard slcan startup sequence: close, set bitrate, open channel.
    if (!send_command("C\r", &error) ||
        !send_command(std::string(bitrate_cmd) + "\r", &error) ||
        !send_command("O\r", &error))
      {
        port_.close();
        throw std::runtime_error("motors-win slcan: init failed: " + error);
      }

    running_ = true;
    rx_thread_ = std::thread([this]() { rx_loop(); });
  }

  ~SlcanCAN() override
  {
    running_ = false;
    if (rx_thread_.joinable())
      {
        rx_thread_.join();
      }
    if (port_.is_open())
      {
        std::string ignored;
        send_command("C\r", &ignored);
        port_.close();
      }
  }

  void transmit(const can_frame& frame) override
  {
    const bool extended = (frame.can_id & CAN_EFF_FLAG) != 0;
    const bool rtr = (frame.can_id & CAN_RTR_FLAG) != 0;
    const uint32_t id = extended ? (frame.can_id & CAN_EFF_MASK)
                                 : (frame.can_id & CAN_SFF_MASK);
    const std::size_t dlc = std::min<std::size_t>(frame.can_dlc, 8);

    std::string line;
    line.reserve(1 + (extended ? 8 : 3) + 1 + (rtr ? 0 : 2 * dlc) + 1);
    if (rtr)
      {
        line.push_back(extended ? 'R' : 'r');
      }
    else
      {
        line.push_back(extended ? 'T' : 't');
      }

    if (extended)
      {
        for (int shift = 28; shift >= 0; shift -= 4)
          {
            line.push_back(hex_digit(id >> shift));
          }
      }
    else
      {
        for (int shift = 8; shift >= 0; shift -= 4)
          {
            line.push_back(hex_digit(id >> shift));
          }
      }

    line.push_back(hex_digit(static_cast<unsigned int>(dlc)));
    if (!rtr)
      {
        for (std::size_t i = 0; i < dlc; ++i)
          {
            line.push_back(hex_digit(frame.data[i] >> 4));
            line.push_back(hex_digit(frame.data[i]));
          }
      }
    line.push_back('\r');

    std::string error;
    std::lock_guard<std::mutex> lock(write_mutex_);
    if (!port_.write(reinterpret_cast<const uint8_t*>(line.data()),
                     line.size(), &error))
      {
        logger_->error("motors-win slcan TX failed on {}: {}", interface_,
                       error);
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
  bool send_command(const std::string& command, std::string* error)
  {
    std::lock_guard<std::mutex> lock(write_mutex_);
    if (!port_.write(reinterpret_cast<const uint8_t*>(command.data()),
                     command.size(), error))
      {
        return false;
      }
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    return true;
  }

  void rx_loop()
  {
    std::string line;
    line.reserve(128);
    uint8_t buffer[128];

    while (running_)
      {
        std::string error;
        const int count = port_.read(buffer, sizeof(buffer), 50, &error);
        if (count < 0)
          {
            if (running_)
              {
                logger_->error("motors-win slcan RX failed on {}: {}",
                               interface_, error);
              }
            break;
          }
        for (int i = 0; i < count; ++i)
          {
            const char ch = static_cast<char>(buffer[i]);
            if (ch == '\r' || ch == '\n')
              {
                if (!line.empty())
                  {
                    process_line(line);
                    line.clear();
                  }
                continue;
              }
            if (ch >= 0x20 && ch <= 0x7e)
              {
                if (line.size() < 256)
                  {
                    line.push_back(ch);
                  }
                else
                  {
                    line.clear();
                  }
              }
          }
      }
  }

  void process_line(const std::string& raw)
  {
    std::size_t begin = 0;
    std::size_t end = raw.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(raw[begin])))
      {
        ++begin;
      }
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(raw[end - 1])))
      {
        --end;
      }
    if (begin >= end)
      {
        return;
      }

    const std::string line = raw.substr(begin, end - begin);
    const char type = line[0];
    const bool is_extended = (type == 'T' || type == 'R');
    const bool is_remote = (type == 'r' || type == 'R');
    if (type != 't' && type != 'T' && type != 'r' && type != 'R')
      {
        return;
      }

    const std::size_t id_offset = 1;
    const std::size_t id_digits = is_extended ? 8 : 3;
    const std::size_t dlc_offset = id_offset + id_digits;
    const std::size_t data_offset = dlc_offset + 1;
    if (line.size() < data_offset)
      {
        return;
      }

    uint32_t id = 0;
    if (!parse_hex(line, id_offset, id_digits, &id))
      {
        return;
      }
    const int dlc_digit = hex_value(line[dlc_offset]);
    if (dlc_digit < 0 || dlc_digit > 8)
      {
        return;
      }
    const std::size_t dlc = static_cast<std::size_t>(dlc_digit);
    if (!is_remote && line.size() < data_offset + 2 * dlc)
      {
        return;
      }

    can_frame frame{};
    frame.can_id = id;
    if (is_extended)
      {
        frame.can_id |= CAN_EFF_FLAG;
      }
    if (is_remote)
      {
        frame.can_id |= CAN_RTR_FLAG;
      }
    frame.can_dlc = static_cast<uint8_t>(dlc);
    if (!is_remote)
      {
        for (std::size_t i = 0; i < dlc; ++i)
          {
            uint32_t byte = 0;
            if (!parse_hex(line, data_offset + 2 * i, 2, &byte))
              {
                return;
              }
            frame.data[i] = static_cast<uint8_t>(byte);
          }
      }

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
  slcan::SerialPort port_;
  std::atomic<bool> running_{false};
  std::thread rx_thread_;
  std::mutex write_mutex_;
  std::mutex callback_mutex_;
  std::unordered_map<CanCbkId, CanCbkFunc> callbacks_;
  CanCbkKeyExtractor key_extractor_ = [](const can_frame& frame) -> CanCbkId {
    return static_cast<CanCbkId>(frame.can_id);
  };
};
}  // namespace

std::shared_ptr<MotorsCAN> create_slcan_can(const std::string& interface)
{
  return std::make_shared<SlcanCAN>(interface);
}
}  // namespace motors_win
