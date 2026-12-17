// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty
//
// gs_usb wire ABI shared with hex/EtherCANFD and the Linux gs_usb driver.
// Keep these packed structs byte-for-byte identical to the firmware in
// hex/EtherCANFD/src/gs_usb.c.

#pragma once

#include <cstddef>
#include <cstdint>

namespace motors_win::gs_usb
{
constexpr uint16_t kVID = 0x1209;
constexpr uint16_t kPID = 0x2323;

constexpr uint8_t kEpOut = 0x02;
constexpr uint8_t kEpIn = 0x81;

enum Breq : uint8_t
{
  kHostFormat = 0,
  kBittiming = 1,
  kMode = 2,
  kBtConst = 4,
  kDeviceConfig = 5,
  kTimestamp = 6,
  kIdentify = 7,
  kDataBittiming = 10,
  kBtConstExt = 11,
  kCounters = 0x10,
};

constexpr uint32_t kEchoIdRx = 0xFFFFFFFFu;

constexpr uint8_t kFlagOverflow = 1;
constexpr uint8_t kFlagFd = 2;
constexpr uint8_t kFlagBrs = 4;
constexpr uint8_t kFlagEsi = 8;

constexpr uint32_t kModeListenOnly = 0x0001;
constexpr uint32_t kModeLoopBack = 0x0002;
constexpr uint32_t kModeTripleSample = 0x0004;
constexpr uint32_t kModeOneShot = 0x0008;
constexpr uint32_t kModeFd = 0x0100;

constexpr uint32_t kFeatureFd = 1u << 8;

#pragma pack(push, 1)

struct HostConfig
{
  uint32_t byte_order;
};

struct DeviceConfig
{
  uint8_t reserved1;
  uint8_t reserved2;
  uint8_t reserved3;
  uint8_t icount;  // number of channels - 1
  uint32_t sw_version;
  uint32_t hw_version;
  uint32_t reserved[7];
};

struct BtConst
{
  uint32_t feature;
  uint32_t fclk_can;
  uint32_t tseg1_min;
  uint32_t tseg1_max;
  uint32_t tseg2_min;
  uint32_t tseg2_max;
  uint32_t sjw_max;
  uint32_t brp_min;
  uint32_t brp_max;
  uint32_t brp_inc;
};

struct BtConstExtended
{
  BtConst nominal;
  uint32_t dtseg1_min;
  uint32_t dtseg1_max;
  uint32_t dtseg2_min;
  uint32_t dtseg2_max;
  uint32_t dsjw_max;
  uint32_t dbrp_min;
  uint32_t dbrp_max;
  uint32_t dbrp_inc;
};

struct BitTiming
{
  uint32_t prop_seg;
  uint32_t phase_seg1;
  uint32_t phase_seg2;
  uint32_t sjw;
  uint32_t brp;
};

struct DeviceMode
{
  uint32_t mode;   // 0 = stop, 1 = start
  uint32_t flags;
};

/// Host and device share this frame.  Classic frames use the first 8 payload
/// bytes (20-byte wire size); FD frames use all 64 (76-byte wire size).
struct HostFrame
{
  uint32_t echo_id;
  uint32_t can_id;
  uint8_t can_dlc;
  uint8_t channel;
  uint8_t flags;
  uint8_t reserved;
  uint8_t data[64];
};

#pragma pack(pop)

constexpr size_t kClassicWireLen = 12 + 8;
constexpr size_t kFdWireLen = 12 + 64;

static_assert(sizeof(HostConfig) == 4, "gs_usb host config ABI");
static_assert(sizeof(DeviceConfig) == 40, "gs_usb device config ABI");
static_assert(sizeof(BtConst) == 40, "gs_usb bt const ABI");
static_assert(sizeof(BtConstExtended) == 72, "gs_usb bt const ext ABI");
static_assert(sizeof(BitTiming) == 20, "gs_usb bittiming ABI");
static_assert(sizeof(DeviceMode) == 8, "gs_usb mode ABI");
static_assert(sizeof(HostFrame) == 76, "gs_usb host frame ABI");

inline size_t dlc_to_len(uint8_t dlc, bool fd)
{
  if (!fd)
    {
      return dlc <= 8 ? dlc : 8;
    }

  switch (dlc)
    {
      case 0: case 1: case 2: case 3: case 4:
      case 5: case 6: case 7: case 8:
        return dlc;
      case 9:  return 12;
      case 10: return 16;
      case 11: return 20;
      case 12: return 24;
      case 13: return 32;
      case 14: return 48;
      case 15: return 64;
      default: return 8;
    }
}

inline uint8_t len_to_dlc(size_t len)
{
  if (len <= 8)
    {
      return static_cast<uint8_t>(len);
    }
  if (len <= 12) return 9;
  if (len <= 16) return 10;
  if (len <= 20) return 11;
  if (len <= 24) return 12;
  if (len <= 32) return 13;
  if (len <= 48) return 14;
  return 15;
}
}  // namespace motors_win::gs_usb
