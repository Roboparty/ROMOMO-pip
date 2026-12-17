// SPDX-License-Identifier: GPL-3.0
// Copyright (C) 2026 wentywenty
//
// Thin Win32 replacements for the Linux realtime knobs used by the upstream
// SocketCAN transport (SCHED_FIFO, CPU_SET, pthread_setname_np).
// Declarations only; implementation is added when the gs_usb backend needs
// thread priority/affinity.

#pragma once

namespace motors_win
{
void set_realtime_thread(const char* name);
void pin_thread_to_cpu(int cpu);
}  // namespace motors_win
