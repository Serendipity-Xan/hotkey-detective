// Hotkey Detective Plus - Virtual key & modifier decoding and formatting
// Based on ITachiLab/hotkey-detective (GPL-3.0). Licensed under GPL-3.0.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>

#include <cstdint>
#include <cstdio>
#include <string>

namespace hkd {

struct HotkeyCombo {
  uint32_t modifiers = 0;  // MOD_ALT(1) | MOD_CONTROL(2) | MOD_SHIFT(4) | MOD_WIN(8)
  uint32_t vk = 0;

  bool operator==(const HotkeyCombo& other) const noexcept {
    return modifiers == other.modifiers && vk == other.vk;
  }
  bool operator!=(const HotkeyCombo& other) const noexcept {
    return !(*this == other);
  }
  [[nodiscard]] bool isValid() const noexcept { return vk != 0; }
};

inline bool isModifierVk(uint32_t vk) noexcept {
  switch (vk) {
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT:
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL:
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU:
    case VK_LWIN:
    case VK_RWIN:
      return true;
    default:
      return false;
  }
}

inline uint32_t vkToModifierBit(uint32_t vk) noexcept {
  switch (vk) {
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU:
      return MOD_ALT;
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL:
      return MOD_CONTROL;
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT:
      return MOD_SHIFT;
    case VK_LWIN:
    case VK_RWIN:
      return MOD_WIN;
    default:
      return 0;
  }
}

inline bool isExtendedVk(uint32_t vk) noexcept {
  switch (vk) {
    case VK_RMENU:
    case VK_RCONTROL:
    case VK_INSERT:
    case VK_DELETE:
    case VK_HOME:
    case VK_END:
    case VK_PRIOR:
    case VK_NEXT:
    case VK_LEFT:
    case VK_RIGHT:
    case VK_UP:
    case VK_DOWN:
    case VK_NUMLOCK:
    case VK_CANCEL:
    case VK_SNAPSHOT:
    case VK_DIVIDE:
    case VK_LWIN:
    case VK_RWIN:
    case VK_APPS:
      return true;
    default:
      return false;
  }
}

inline std::wstring vkToDisplayName(uint32_t vk) {
  if (vk == 0) {
    return L"None";
  }

  // Standard alphanumeric keys (layout-stable and clean)
  if (vk >= 'A' && vk <= 'Z') {
    return std::wstring(1, static_cast<wchar_t>(vk));
  }
  if (vk >= '0' && vk <= '9') {
    return std::wstring(1, static_cast<wchar_t>(vk));
  }
  if (vk >= VK_F1 && vk <= VK_F24) {
    return L"F" + std::to_wstring(vk - VK_F1 + 1);
  }
  if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
    return L"Num " + std::to_wstring(vk - VK_NUMPAD0);
  }

  switch (vk) {
    case VK_BACK: return L"Backspace";
    case VK_TAB: return L"Tab";
    case VK_RETURN: return L"Enter";
    case VK_PAUSE: return L"Pause";
    case VK_CAPITAL: return L"CapsLock";
    case VK_ESCAPE: return L"Esc";
    case VK_SPACE: return L"Space";
    case VK_PRIOR: return L"PageUp";
    case VK_NEXT: return L"PageDown";
    case VK_END: return L"End";
    case VK_HOME: return L"Home";
    case VK_LEFT: return L"Left";
    case VK_UP: return L"Up";
    case VK_RIGHT: return L"Right";
    case VK_DOWN: return L"Down";
    case VK_SNAPSHOT: return L"PrintScreen";
    case VK_INSERT: return L"Insert";
    case VK_DELETE: return L"Delete";
    case VK_LWIN:
    case VK_RWIN: return L"Win";
    case VK_APPS: return L"Menu";
    case VK_MULTIPLY: return L"Num *";
    case VK_ADD: return L"Num +";
    case VK_SUBTRACT: return L"Num -";
    case VK_DECIMAL: return L"Num .";
    case VK_DIVIDE: return L"Num /";
    case VK_NUMLOCK: return L"NumLock";
    case VK_SCROLL: return L"ScrollLock";
    case VK_OEM_1: return L";";
    case VK_OEM_PLUS: return L"=";
    case VK_OEM_COMMA: return L",";
    case VK_OEM_MINUS: return L"-";
    case VK_OEM_PERIOD: return L".";
    case VK_OEM_2: return L"/";
    case VK_OEM_3: return L"`";
    case VK_OEM_4: return L"[";
    case VK_OEM_5: return L"\\";
    case VK_OEM_6: return L"]";
    case VK_OEM_7: return L"'";
    case VK_VOLUME_MUTE: return L"VolumeMute";
    case VK_VOLUME_DOWN: return L"VolumeDown";
    case VK_VOLUME_UP: return L"VolumeUp";
    case VK_MEDIA_NEXT_TRACK: return L"MediaNext";
    case VK_MEDIA_PREV_TRACK: return L"MediaPrev";
    case VK_MEDIA_STOP: return L"MediaStop";
    case VK_MEDIA_PLAY_PAUSE: return L"MediaPlayPause";
    case VK_BROWSER_BACK: return L"BrowserBack";
    case VK_BROWSER_FORWARD: return L"BrowserForward";
    case VK_BROWSER_REFRESH: return L"BrowserRefresh";
    case VK_BROWSER_HOME: return L"BrowserHome";
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT: return L"Shift";
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL: return L"Ctrl";
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU: return L"Alt";
    default:
      break;
  }

  UINT scanCode = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
  if (scanCode != 0) {
    LONG lParam = static_cast<LONG>(scanCode << 16);
    if (isExtendedVk(vk)) {
      lParam |= (1 << 24);
    }
    wchar_t nameBuf[64] = {};
    if (GetKeyNameTextW(lParam, nameBuf, static_cast<int>(_countof(nameBuf))) > 0) {
      return nameBuf;
    }
  }

  wchar_t fallback[32] = {};
  swprintf_s(fallback, L"VK_0x%02X", vk);
  return fallback;
}

inline std::wstring formatModifiers(uint32_t modifiers) {
  std::wstring out;
  auto append = [&](const wchar_t* part) {
    if (!out.empty()) out += L" + ";
    out += part;
  };
  if (modifiers & MOD_CONTROL) append(L"Ctrl");
  if (modifiers & MOD_ALT) append(L"Alt");
  if (modifiers & MOD_SHIFT) append(L"Shift");
  if (modifiers & MOD_WIN) append(L"Win");
  return out;
}

inline std::wstring formatHotkey(uint32_t modifiers, uint32_t vk) {
  std::wstring out = formatModifiers(modifiers);
  if (vk != 0) {
    if (!out.empty()) out += L" + ";
    out += vkToDisplayName(vk);
  }
  return out.empty() ? L"(空)" : out;
}

inline HotkeyCombo decodeWmHotkeyLParam(LPARAM lParam) noexcept {
  HotkeyCombo combo;
  combo.modifiers = static_cast<uint32_t>(LOWORD(lParam)) & (MOD_ALT | MOD_CONTROL | MOD_SHIFT | MOD_WIN);
  combo.vk = static_cast<uint32_t>(HIWORD(lParam));
  return combo;
}

inline HotkeyCombo decodeWmGetHotkeyWord(WORD hotkeyWord) noexcept {
  HotkeyCombo combo;
  combo.vk = LOBYTE(hotkeyWord);
  const BYTE hf = HIBYTE(hotkeyWord);
  if (hf & HOTKEYF_ALT) combo.modifiers |= MOD_ALT;
  if (hf & HOTKEYF_CONTROL) combo.modifiers |= MOD_CONTROL;
  if (hf & HOTKEYF_SHIFT) combo.modifiers |= MOD_SHIFT;
  return combo;
}

inline uint32_t queryAsyncModifiers() noexcept {
  uint32_t mods = 0;
  if (GetAsyncKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
  if (GetAsyncKeyState(VK_MENU) & 0x8000) mods |= MOD_ALT;
  if (GetAsyncKeyState(VK_SHIFT) & 0x8000) mods |= MOD_SHIFT;
  if ((GetAsyncKeyState(VK_LWIN) & 0x8000) || (GetAsyncKeyState(VK_RWIN) & 0x8000)) {
    mods |= MOD_WIN;
  }
  return mods;
}

// Synchronous message-queue keyboard state (matches the exact moment WM_KEYDOWN was generated)
inline uint32_t querySyncModifiers() noexcept {
  uint32_t mods = 0;
  if (GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
  if (GetKeyState(VK_MENU) & 0x8000) mods |= MOD_ALT;
  if (GetKeyState(VK_SHIFT) & 0x8000) mods |= MOD_SHIFT;
  if ((GetKeyState(VK_LWIN) & 0x8000) || (GetKeyState(VK_RWIN) & 0x8000)) {
    mods |= MOD_WIN;
  }
  return mods;
}

}  // namespace hkd
