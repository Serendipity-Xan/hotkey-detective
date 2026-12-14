// Hotkey Detective Plus - Cross-architecture IPC protocol
// Based on ITachiLab/hotkey-detective (GPL-3.0). Licensed under GPL-3.0.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstddef>
#include <cstdint>

namespace hkd {

constexpr uint32_t HKD_PROTOCOL_MAGIC = 0x484B4450u;  // 'HKDP'
constexpr uint32_t HKD_PROTOCOL_VERSION = 1u;
constexpr uint32_t HKD_RING_CAPACITY = 256u;  // Must be power of two
constexpr uint32_t HKD_RING_MASK = HKD_RING_CAPACITY - 1u;
constexpr uint32_t HKD_MAX_PATH_CHARS = 520u;

inline constexpr wchar_t HKD_SINGLE_INSTANCE_MUTEX[] = L"Local\\HkdPlus_SingleInstance_v1";
inline constexpr wchar_t HKD_MMF_NAME[] = L"Local\\HkdPlus_SharedMem_v1";
inline constexpr wchar_t HKD_NOTIFY_EVENT_NAME[] = L"Local\\HkdPlus_NotifyEvent_v1";
inline constexpr wchar_t HKD_HELPER_READY_EVENT[] = L"Local\\HkdPlus_HelperReady_v1";
inline constexpr wchar_t HKD_HELPER_STOP_EVENT[] = L"Local\\HkdPlus_HelperStop_v1";
inline constexpr wchar_t HKD_WAKE_EVENT_NAME[] = L"Local\\HkdPlus_WakeWindow_v1";

enum class TriggerMechanism : uint8_t {
  Unknown = 0,
  RegisterHotKeyHwnd = 1,      // WM_HOTKEY with non-null HWND
  RegisterHotKeyThread = 2,    // WM_HOTKEY with NULL HWND (e.g. Qt/QxtGlobalShortcut/PixPin)
  WmSetHotKey = 3,             // WM_SYSCOMMAND(SC_HOTKEY) + WM_GETHOTKEY
  Unassigned = 4,              // Key reached main window directly
  HighPrivOrSystemHotkey = 5,  // Swallowed + RegisterHotKey probe returned 1409
  SuspectedLlHookSwallow = 6,  // Swallowed + RegisterHotKey probe reported free
};

enum class ProcessArch : uint8_t {
  Unknown = 0,
  X64 = 1,
  X86 = 2,
};

enum SlotState : LONG {
  SLOT_EMPTY = 0,
  SLOT_WRITING = 1,
  SLOT_READY = 2,
};

constexpr uint16_t HKD_FLAG_HAS_PATH = 0x0001u;
constexpr uint16_t HKD_FLAG_FROM_CALLWNDPROC = 0x0002u;
constexpr uint16_t HKD_FLAG_FROM_SYSMSGFILTER = 0x0004u;

#pragma pack(push, 8)
struct HkdEventRecord {
  volatile LONG state;
  uint32_t seq;
  uint32_t pid;
  uint32_t tid;
  uint64_t hwnd;
  uint64_t timestampMs;
  uint32_t vk;
  uint32_t modifiers;  // MOD_ALT(1) | MOD_CONTROL(2) | MOD_SHIFT(4) | MOD_WIN(8)
  int32_t hotkeyId;
  uint8_t mechanism;   // TriggerMechanism
  uint8_t arch;        // ProcessArch
  uint16_t flags;
  wchar_t processPath[HKD_MAX_PATH_CHARS];
};

struct HkdSharedData {
  uint32_t magic;
  uint32_t version;
  volatile LONG active;         // 1 = active capture, 0 = paused/stopping
  volatile LONG shuttingDown;   // 1 = shutting down
  uint32_t mainPid;             // x64 main process PID
  uint32_t helperPid;           // x86 helper process PID
  volatile LONG injectCount64;  // Active injected x64 process count
  volatile LONG injectCount32;  // Active injected x86 process count
  volatile LONG droppedEvents;  // Ring overflow count
  volatile LONG writeIndex;     // Atomic monotonic write counter
  volatile LONG helperState;     // 0 = not started, 1 = running, 2 = failed, 3 = stopped
  uint32_t helperLastError;
  volatile LONG lastLlKeyPacked; // Atomic (modifiers << 16) | (vk & 0xFFFF) for WM_SETHOTKEY correlation
  uint32_t reserved0;            // Reserved padding to keep ring at offset 64
  volatile LONG lastLlTick32;    // GetTickCount() timestamp of last LL key event
  volatile LONG sessionId;       // Monotonic/unique session id to isolate relaunch handoff
  HkdEventRecord ring[HKD_RING_CAPACITY];
};
#pragma pack(pop)

// Compile-time ABI assertions guaranteeing identical layout across x64 and x86 builds
static_assert(sizeof(LONG) == 4, "LONG must be 4 bytes");
static_assert(sizeof(wchar_t) == 2, "wchar_t must be 2 bytes on Windows");
static_assert(offsetof(HkdEventRecord, hwnd) == 16, "HkdEventRecord::hwnd offset mismatch");
static_assert(offsetof(HkdEventRecord, processPath) == 48, "HkdEventRecord::processPath offset mismatch");
static_assert(sizeof(HkdEventRecord) == 48 + HKD_MAX_PATH_CHARS * 2, "HkdEventRecord size mismatch");
static_assert(offsetof(HkdSharedData, lastLlKeyPacked) == 48, "HkdSharedData::lastLlKeyPacked offset mismatch");
static_assert(offsetof(HkdSharedData, ring) == 64, "HkdSharedData::ring offset mismatch");

inline constexpr LONG packLlKey(uint32_t modifiers, uint32_t vk) noexcept {
  return static_cast<LONG>(((modifiers & 0xFFFFu) << 16) | (vk & 0xFFFFu));
}

inline constexpr uint32_t unpackLlVk(LONG packed) noexcept {
  return static_cast<uint32_t>(packed) & 0xFFFFu;
}

inline constexpr uint32_t unpackLlMods(LONG packed) noexcept {
  return (static_cast<uint32_t>(packed) >> 16) & 0xFFFFu;
}

inline const wchar_t* mechanismDisplayName(TriggerMechanism m) {
  switch (m) {
    case TriggerMechanism::RegisterHotKeyHwnd:
      return L"RegisterHotKey (HWND)";
    case TriggerMechanism::RegisterHotKeyThread:
      return L"RegisterHotKey (Thread/NULL)";
    case TriggerMechanism::WmSetHotKey:
      return L"WM_SETHOTKEY";
    case TriggerMechanism::Unassigned:
      return L"未占用 (Unassigned)";
    case TriggerMechanism::HighPrivOrSystemHotkey:
      return L"高权限/系统 RegisterHotKey";
    case TriggerMechanism::SuspectedLlHookSwallow:
      return L"疑似 WH_KEYBOARD_LL 吞键";
    default:
      return L"未知";
  }
}

inline const wchar_t* archDisplayName(ProcessArch a) {
  switch (a) {
    case ProcessArch::X64:
      return L"x64";
    case ProcessArch::X86:
      return L"x86";
    default:
      return L"-";
  }
}

}  // namespace hkd
