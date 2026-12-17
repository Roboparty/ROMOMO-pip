// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty
//
// Minimal cross-platform serial port wrapper used by the slcan backend.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace motors_win::slcan
{
class SerialPort
{
 public:
  SerialPort() = default;
  ~SerialPort();

  SerialPort(const SerialPort&) = delete;
  SerialPort& operator=(const SerialPort&) = delete;

  /// Open a serial port (e.g. "COM3" on Windows, "/dev/ttyUSB0" on Linux).
  bool open(const std::string& port, uint32_t baud_rate, std::string* error);
  void close();

  bool is_open() const;

  /// Read up to `capacity` bytes, waiting up to `timeout_ms` milliseconds.
  /// Returns number of bytes read (0 on timeout), or -1 on error.
  int read(uint8_t* buffer, std::size_t capacity, int timeout_ms,
           std::string* error);

  /// Write all bytes. Returns false and fills *error on failure.
  bool write(const uint8_t* data, std::size_t size, std::string* error);

 private:
#ifdef _WIN32
  void* handle_ = nullptr;
#else
  int fd_ = -1;
#endif
};
}  // namespace motors_win::slcan
