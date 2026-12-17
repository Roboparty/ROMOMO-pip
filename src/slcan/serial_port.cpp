// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty

#include "serial_port.hpp"

#include <cerrno>
#include <cstring>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace motors_win::slcan
{
namespace
{
std::string last_error_string()
{
#ifdef _WIN32
  return "Windows error " + std::to_string(GetLastError());
#else
  return std::strerror(errno);
#endif
}

#ifndef _WIN32
speed_t to_termios_speed(uint32_t baud_rate)
{
  switch (baud_rate)
    {
    case 9600:
      return B9600;
    case 19200:
      return B19200;
    case 38400:
      return B38400;
    case 57600:
      return B57600;
    case 115200:
      return B115200;
#ifdef B230400
    case 230400:
      return B230400;
#endif
#ifdef B460800
    case 460800:
      return B460800;
#endif
#ifdef B500000
    case 500000:
      return B500000;
#endif
#ifdef B921600
    case 921600:
      return B921600;
#endif
    default:
      return static_cast<speed_t>(-1);
    }
}
#endif

void set_error(std::string* error, const std::string& message)
{
  if (error != nullptr)
    {
      *error = message;
    }
}
}  // namespace

SerialPort::~SerialPort()
{
  close();
}

bool SerialPort::open(const std::string& port, uint32_t baud_rate,
                      std::string* error)
{
  close();
  if (port.empty())
    {
      set_error(error, "empty serial port name");
      return false;
    }

#ifdef _WIN32
  std::string device = port;
  if (device.size() >= 3 &&
      (device[0] == 'C' || device[0] == 'c') &&
      (device[1] == 'O' || device[1] == 'o') &&
      (device[2] == 'M' || device[2] == 'm') &&
      device.rfind("\\\\.\\", 0) != 0)
    {
      device = "\\\\.\\" + device;
    }

  HANDLE handle = CreateFileA(device.c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                              nullptr);
  if (handle == INVALID_HANDLE_VALUE)
    {
      set_error(error, "failed to open " + port + ": " + last_error_string());
      return false;
    }

  DCB dcb{};
  dcb.DCBlength = sizeof(DCB);
  if (!GetCommState(handle, &dcb))
    {
      set_error(error, "GetCommState failed on " + port + ": " +
                           last_error_string());
      CloseHandle(handle);
      return false;
    }

  dcb.BaudRate = baud_rate;
  dcb.ByteSize = 8;
  dcb.Parity = NOPARITY;
  dcb.StopBits = ONESTOPBIT;
  dcb.fBinary = TRUE;
  dcb.fParity = FALSE;
  dcb.fOutxCtsFlow = FALSE;
  dcb.fOutxDsrFlow = FALSE;
  dcb.fDtrControl = DTR_CONTROL_ENABLE;
  dcb.fRtsControl = RTS_CONTROL_ENABLE;
  dcb.fOutX = FALSE;
  dcb.fInX = FALSE;
  dcb.fAbortOnError = FALSE;

  if (!SetCommState(handle, &dcb))
    {
      set_error(error, "SetCommState failed on " + port + ": " +
                           last_error_string());
      CloseHandle(handle);
      return false;
    }

  COMMTIMEOUTS timeouts{};
  timeouts.ReadIntervalTimeout = MAXDWORD;
  timeouts.ReadTotalTimeoutMultiplier = 0;
  timeouts.ReadTotalTimeoutConstant = 20;
  timeouts.WriteTotalTimeoutMultiplier = 0;
  timeouts.WriteTotalTimeoutConstant = 200;
  if (!SetCommTimeouts(handle, &timeouts))
    {
      set_error(error, "SetCommTimeouts failed on " + port + ": " +
                           last_error_string());
      CloseHandle(handle);
      return false;
    }

  PurgeComm(handle, PURGE_RXCLEAR | PURGE_TXCLEAR);
  handle_ = handle;
  return true;
#else
  const int fd = ::open(port.c_str(), O_RDWR | O_NOCTTY);
  if (fd < 0)
    {
      set_error(error, "failed to open " + port + ": " + last_error_string());
      return false;
    }

  termios tty{};
  if (tcgetattr(fd, &tty) != 0)
    {
      set_error(error, "tcgetattr failed on " + port + ": " +
                           last_error_string());
      ::close(fd);
      return false;
    }

  const speed_t speed = to_termios_speed(baud_rate);
  if (speed == static_cast<speed_t>(-1))
    {
      set_error(error, "unsupported serial baud rate " +
                           std::to_string(baud_rate) + " on " + port);
      ::close(fd);
      return false;
    }

  cfmakeraw(&tty);
  tty.c_cflag &= ~(PARENB | CSTOPB | CSIZE);
  tty.c_cflag |= CS8 | CLOCAL | CREAD;
  tty.c_cflag &= ~CRTSCTS;
  tty.c_iflag &= ~(IXON | IXOFF | IXANY);
  tty.c_cc[VMIN] = 0;
  tty.c_cc[VTIME] = 0;
  cfsetispeed(&tty, speed);
  cfsetospeed(&tty, speed);

  if (tcsetattr(fd, TCSANOW, &tty) != 0)
    {
      set_error(error, "tcsetattr failed on " + port + ": " +
                           last_error_string());
      ::close(fd);
      return false;
    }

  tcflush(fd, TCIOFLUSH);
  fd_ = fd;
  return true;
#endif
}

void SerialPort::close()
{
#ifdef _WIN32
  if (handle_ != nullptr)
    {
      CloseHandle(static_cast<HANDLE>(handle_));
      handle_ = nullptr;
    }
#else
  if (fd_ >= 0)
    {
      ::close(fd_);
      fd_ = -1;
    }
#endif
}

bool SerialPort::is_open() const
{
#ifdef _WIN32
  return handle_ != nullptr;
#else
  return fd_ >= 0;
#endif
}

int SerialPort::read(uint8_t* buffer, std::size_t capacity, int timeout_ms,
                     std::string* error)
{
#ifdef _WIN32
  if (handle_ == nullptr)
    {
      set_error(error, "serial port is not open");
      return -1;
    }
  (void)timeout_ms;
  DWORD count = 0;
  if (!ReadFile(static_cast<HANDLE>(handle_), buffer,
                static_cast<DWORD>(capacity), &count, nullptr))
    {
      set_error(error, "serial read failed: " + last_error_string());
      return -1;
    }
  return static_cast<int>(count);
#else
  if (fd_ < 0)
    {
      set_error(error, "serial port is not open");
      return -1;
    }

  pollfd pfd{};
  pfd.fd = fd_;
  pfd.events = POLLIN;
  const int ready = ::poll(&pfd, 1, timeout_ms);
  if (ready < 0)
    {
      if (errno == EINTR)
        {
          return 0;
        }
      set_error(error, "serial poll failed: " + last_error_string());
      return -1;
    }
  if (ready == 0)
    {
      return 0;
    }

  const ssize_t n = ::read(fd_, buffer, capacity);
  if (n < 0)
    {
      if (errno == EINTR || errno == EAGAIN)
        {
          return 0;
        }
      set_error(error, "serial read failed: " + last_error_string());
      return -1;
    }
  return static_cast<int>(n);
#endif
}

bool SerialPort::write(const uint8_t* data, std::size_t size,
                       std::string* error)
{
#ifdef _WIN32
  if (handle_ == nullptr)
    {
      set_error(error, "serial port is not open");
      return false;
    }
  std::size_t sent = 0;
  while (sent < size)
    {
      DWORD written = 0;
      const DWORD chunk = static_cast<DWORD>(size - sent);
      if (!WriteFile(static_cast<HANDLE>(handle_), data + sent, chunk,
                     &written, nullptr))
        {
          set_error(error, "serial write failed: " + last_error_string());
          return false;
        }
      if (written == 0)
        {
          set_error(error, "serial write returned 0 bytes");
          return false;
        }
      sent += written;
    }
  return true;
#else
  if (fd_ < 0)
    {
      set_error(error, "serial port is not open");
      return false;
    }
  std::size_t sent = 0;
  while (sent < size)
    {
      const ssize_t n = ::write(fd_, data + sent, size - sent);
      if (n < 0)
        {
          if (errno == EINTR)
            {
              continue;
            }
          set_error(error, "serial write failed: " + last_error_string());
          return false;
        }
      sent += static_cast<std::size_t>(n);
    }
  return true;
#endif
}
}  // namespace motors_win::slcan
