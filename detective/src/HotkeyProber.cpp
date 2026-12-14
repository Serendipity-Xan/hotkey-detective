// Hotkey Detective Plus - Zero-side-effect hotkey availability prober implementation
// Licensed under GPL-3.0.

#include "HotkeyProber.h"

#include "KeyUtils.h"

namespace hkd {

namespace {
constexpr int kProbeHotkeyId = 0x5A3F;
}  // namespace

ProbeResult HotkeyProber::probeSingle(uint32_t modifiers, uint32_t vk) {
  ProbeResult res{};
  res.modifiers = modifiers & (MOD_ALT | MOD_CONTROL | MOD_SHIFT | MOD_WIN);
  res.vk = vk;
  res.hotkeyText = formatHotkey(res.modifiers, res.vk);

  if (vk == 0) {
    res.status = ProbeStatus::Error;
    res.win32Error = ERROR_INVALID_PARAMETER;
    res.detail = L"无效的虚拟键码";
    return res;
  }

  SetLastError(0);
  const BOOL ok = RegisterHotKey(nullptr, kProbeHotkeyId, res.modifiers | MOD_NOREPEAT, res.vk);
  if (ok) {
    UnregisterHotKey(nullptr, kProbeHotkeyId);
    res.status = ProbeStatus::Free;
    res.win32Error = 0;
    res.detail = L"空闲（系统 RegisterHotKey 表未占用；注：无法探测纯 WH_KEYBOARD_LL 拦截）";
  } else {
    const DWORD err = GetLastError();
    res.win32Error = err;
    if (err == ERROR_HOTKEY_ALREADY_REGISTERED) {
      res.status = ProbeStatus::Occupied;
      res.detail = L"已被占用 (ERROR_HOTKEY_ALREADY_REGISTERED / 1409)";
    } else if (err == ERROR_ACCESS_DENIED) {
      res.status = ProbeStatus::Occupied;
      res.detail = L"系统保留或拒绝注册 (ERROR_ACCESS_DENIED / 5)";
    } else {
      res.status = ProbeStatus::Error;
      res.detail = L"探测返回系统错误码 " + std::to_wstring(err);
    }
  }
  return res;
}

std::vector<ProbeResult> HotkeyProber::scanPresets(const ProbeGroupOptions& options) {
  std::vector<ProbeResult> results;
  results.reserve(256);

  auto scanLetterGroup = [&](uint32_t mods) {
    for (uint32_t vk = 'A'; vk <= 'Z'; ++vk) {
      results.push_back(probeSingle(mods, vk));
    }
  };

  if (options.altLetters) {
    scanLetterGroup(MOD_ALT);
  }
  if (options.ctrlAltLetters) {
    scanLetterGroup(MOD_CONTROL | MOD_ALT);
  }
  if (options.ctrlShiftLetters) {
    scanLetterGroup(MOD_CONTROL | MOD_SHIFT);
  }
  if (options.altShiftLetters) {
    scanLetterGroup(MOD_ALT | MOD_SHIFT);
  }
  if (options.winShiftLetters) {
    scanLetterGroup(MOD_WIN | MOD_SHIFT);
  }

  if (options.functionKeys) {
    constexpr uint32_t kFuncMods[] = {
        0,
        MOD_ALT,
        MOD_CONTROL,
        MOD_CONTROL | MOD_ALT,
        MOD_CONTROL | MOD_SHIFT,
    };
    for (uint32_t mods : kFuncMods) {
      for (uint32_t vk = VK_F1; vk <= VK_F12; ++vk) {
        results.push_back(probeSingle(mods, vk));
      }
    }
  }

  if (options.specialKeys) {
    struct Pair {
      uint32_t mods;
      uint32_t vk;
    };
    constexpr Pair kSpecials[] = {
        {0, VK_SNAPSHOT},
        {MOD_ALT, VK_SNAPSHOT},
        {MOD_CONTROL, VK_SNAPSHOT},
        {MOD_SHIFT, VK_SNAPSHOT},
        {MOD_ALT, VK_SPACE},
        {MOD_CONTROL, VK_SPACE},
        {MOD_CONTROL | MOD_ALT, VK_SPACE},
        {MOD_ALT, VK_OEM_3},           // Alt + `
        {MOD_CONTROL, VK_OEM_3},       // Ctrl + `
        {MOD_CONTROL | MOD_ALT, VK_INSERT},
        {MOD_CONTROL | MOD_ALT, VK_PAUSE},
        {MOD_WIN, 'V'},
        {MOD_WIN | MOD_SHIFT, 'S'},
    };
    for (const auto& p : kSpecials) {
      results.push_back(probeSingle(p.mods, p.vk));
    }
  }

  return results;
}

std::vector<ProbeResult> HotkeyProber::suggestFreeAlternatives(uint32_t vk,
                                                               uint32_t excludeModifiers) {
  std::vector<ProbeResult> freeList;
  if (vk == 0) return freeList;

  constexpr uint32_t kCandidateMods[] = {
      MOD_ALT,
      MOD_CONTROL | MOD_ALT,
      MOD_ALT | MOD_SHIFT,
      MOD_CONTROL | MOD_SHIFT,
      MOD_CONTROL | MOD_ALT | MOD_SHIFT,
      MOD_WIN | MOD_ALT,
      MOD_WIN | MOD_SHIFT,
  };

  for (uint32_t mods : kCandidateMods) {
    if (mods == excludeModifiers) {
      continue;
    }
    ProbeResult r = probeSingle(mods, vk);
    if (r.status == ProbeStatus::Free) {
      freeList.push_back(std::move(r));
    }
  }
  return freeList;
}

const wchar_t* HotkeyProber::statusDisplayName(ProbeStatus status) {
  switch (status) {
    case ProbeStatus::Free:
      return L"空闲";
    case ProbeStatus::Occupied:
      return L"已占用";
    default:
      return L"异常";
  }
}

}  // namespace hkd
