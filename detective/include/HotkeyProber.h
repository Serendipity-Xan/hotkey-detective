// Hotkey Detective Plus - Zero-side-effect hotkey availability prober
// Licensed under GPL-3.0.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace hkd {

enum class ProbeStatus : uint8_t {
  Free = 0,
  Occupied = 1,
  Error = 2,
};

struct ProbeResult {
  uint32_t modifiers = 0;
  uint32_t vk = 0;
  std::wstring hotkeyText;
  ProbeStatus status = ProbeStatus::Free;
  DWORD win32Error = 0;
  std::wstring detail;
};

struct ProbeGroupOptions {
  bool altLetters = true;
  bool ctrlAltLetters = true;
  bool ctrlShiftLetters = true;
  bool altShiftLetters = false;
  bool winShiftLetters = false;
  bool functionKeys = true;
  bool specialKeys = true;
};

class HotkeyProber final {
 public:
  // Zero-side-effect probe via RegisterHotKey(NULL, ...) followed immediately by UnregisterHotKey.
  static ProbeResult probeSingle(uint32_t modifiers, uint32_t vk);

  // Batch scan common hotkey combinations based on selected groups.
  static std::vector<ProbeResult> scanPresets(const ProbeGroupOptions& options);

  // Given a target virtual key, suggests nearby free modifier combinations.
  static std::vector<ProbeResult> suggestFreeAlternatives(uint32_t vk, uint32_t excludeModifiers = 0);

  static const wchar_t* statusDisplayName(ProbeStatus status);
};

}  // namespace hkd
