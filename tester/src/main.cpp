// Hotkey Detective Plus - Multi-mode Test Fixture (x64 & x86)
// Original work: Copyright (C) 2021 Krzysztof "Itachi" Bąk (ITachiLab/hotkey-detective, GPL-3.0)
// Modified for Hotkey Detective Plus on 2026-12-14. Licensed under GPL-3.0.
// Supports real-machine verification of:
//   --mode=rhk_hwnd     : RegisterHotKey(hwnd, ...)
//   --mode=rhk_null     : RegisterHotKey(NULL, ...)  (reproduces Qt/PixPin behavior)
//   --mode=wm_sethotkey : WM_SETHOTKEY on top-level window
//   --mode=ll_swallow   : WH_KEYBOARD_LL hook swallowing the specified combo
// Options:
//   --mod=ctrl+alt+shift+win  --vk=0x78 (hex or single char)
//   --duration-ms=5000        --ready-event=<EventName>
// Licensed under GPL-3.0.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include <cstdlib>
#include <string>

#include "KeyUtils.h"
#include "ProcessUtils.h"
#include "SecurityUtils.h"

namespace {

enum class TestMode {
  RhkHwnd,
  RhkNull,
  WmSetHotKey,
  LlSwallow,
};

struct TesterConfig {
  TestMode mode = TestMode::RhkNull;
  uint32_t modifiers = MOD_CONTROL | MOD_ALT;
  uint32_t vk = VK_F9;
  DWORD durationMs = 0;  // 0 = stay open until closed
  std::wstring readyEventName;
  bool headless = false;
};

uint32_t parseModifiers(const std::wstring& s) {
  const std::wstring lower = hkd::toLowerCopy(s);
  uint32_t mods = 0;
  if (lower.find(L"ctrl") != std::wstring::npos || lower.find(L"control") != std::wstring::npos) {
    mods |= MOD_CONTROL;
  }
  if (lower.find(L"alt") != std::wstring::npos) {
    mods |= MOD_ALT;
  }
  if (lower.find(L"shift") != std::wstring::npos) {
    mods |= MOD_SHIFT;
  }
  if (lower.find(L"win") != std::wstring::npos) {
    mods |= MOD_WIN;
  }
  return mods;
}

uint32_t parseVk(const std::wstring& s) {
  if (s.empty()) return VK_F9;
  if (s.size() == 1) {
    wchar_t c = s[0];
    if (c >= L'a' && c <= L'z') c = static_cast<wchar_t>(c - L'a' + L'A');
    return static_cast<uint32_t>(c);
  }
  return static_cast<uint32_t>(wcstoul(s.c_str(), nullptr, 0));
}

TesterConfig parseConfig() {
  TesterConfig cfg;
  int argc = 0;
  LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (!argv) return cfg;

  for (int i = 1; i < argc; ++i) {
    const std::wstring arg = argv[i];
    if (arg == L"--mode" && i + 1 < argc) {
      const std::wstring m = hkd::toLowerCopy(argv[++i]);
      if (m == L"rhk_hwnd") cfg.mode = TestMode::RhkHwnd;
      else if (m == L"rhk_null") cfg.mode = TestMode::RhkNull;
      else if (m == L"wm_sethotkey") cfg.mode = TestMode::WmSetHotKey;
      else if (m == L"ll_swallow") cfg.mode = TestMode::LlSwallow;
    } else if (arg == L"--mod" && i + 1 < argc) {
      cfg.modifiers = parseModifiers(argv[++i]);
    } else if (arg == L"--vk" && i + 1 < argc) {
      cfg.vk = parseVk(argv[++i]);
    } else if (arg == L"--duration-ms" && i + 1 < argc) {
      cfg.durationMs = static_cast<DWORD>(wcstoul(argv[++i], nullptr, 10));
    } else if (arg == L"--ready-event" && i + 1 < argc) {
      cfg.readyEventName = argv[++i];
    } else if (arg == L"--headless") {
      cfg.headless = true;
    }
  }
  LocalFree(argv);
  return cfg;
}

uint32_t g_swallowMods = 0;
uint32_t g_swallowVk = 0;
HHOOK g_llHook = nullptr;

LRESULT CALLBACK swallowLlProc(int code, WPARAM wParam, LPARAM lParam) {
  if (code == HC_ACTION && (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN)) {
    const auto* kb = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
    if (kb && kb->vkCode == g_swallowVk) {
      const uint32_t currentMods = hkd::queryAsyncModifiers();
      if (currentMods == g_swallowMods) {
        // Deliberately swallow the keystroke without calling CallNextHookEx
        return 1;
      }
    }
  }
  return CallNextHookEx(g_llHook, code, wParam, lParam);
}

LRESULT CALLBACK testerWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  if (msg == WM_TIMER && wParam == 1) {
    DestroyWindow(hwnd);
    return 0;
  }
  if (msg == WM_DESTROY) {
    PostQuitMessage(0);
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/,
                    PWSTR /*lpCmdLine*/, int nShowCmd) {
  const TesterConfig cfg = parseConfig();

  const wchar_t* archTag =
#ifdef _WIN64
      L"x64";
#else
      L"x86";
#endif

  WNDCLASSW wc{};
  wc.lpfnWndProc = testerWndProc;
  wc.hInstance = hInstance;
  wc.lpszClassName = L"HkdPlusTesterWindow";
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
  RegisterClassW(&wc);

  const std::wstring title = std::wstring(L"HKD Tester (") + archTag + L") - " +
                             hkd::formatHotkey(cfg.modifiers, cfg.vk);

  HWND hwnd = CreateWindowExW(
      0, wc.lpszClassName, title.c_str(),
      WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
      CW_USEDEFAULT, CW_USEDEFAULT, 380, 140,
      nullptr, nullptr, hInstance, nullptr);
  if (!hwnd) {
    return 1;
  }

  if (!cfg.headless && cfg.mode != TestMode::WmSetHotKey) {
    ShowWindow(hwnd, nShowCmd);
  } else if (cfg.mode == TestMode::WmSetHotKey) {
    // WM_SETHOTKEY requires a visible or minimized top-level window to be activated
    ShowWindow(hwnd, cfg.headless ? SW_SHOWMINNOACTIVE : nShowCmd);
  }

  bool ok = false;
  switch (cfg.mode) {
    case TestMode::RhkHwnd:
      ok = RegisterHotKey(hwnd, 1001, cfg.modifiers | MOD_NOREPEAT, cfg.vk) != FALSE;
      break;
    case TestMode::RhkNull:
      ok = RegisterHotKey(nullptr, 1002, cfg.modifiers | MOD_NOREPEAT, cfg.vk) != FALSE;
      break;
    case TestMode::WmSetHotKey: {
      BYTE hf = 0;
      if (cfg.modifiers & MOD_ALT) hf |= HOTKEYF_ALT;
      if (cfg.modifiers & MOD_CONTROL) hf |= HOTKEYF_CONTROL;
      if (cfg.modifiers & MOD_SHIFT) hf |= HOTKEYF_SHIFT;
      const LRESULT r = SendMessageW(hwnd, WM_SETHOTKEY, MAKEWPARAM(MAKEWORD(cfg.vk, hf), 0), 0);
      ok = (r > 0);
      break;
    }
    case TestMode::LlSwallow:
      g_swallowMods = cfg.modifiers;
      g_swallowVk = cfg.vk;
      g_llHook = SetWindowsHookExW(WH_KEYBOARD_LL, swallowLlProc, hInstance, 0);
      ok = (g_llHook != nullptr);
      break;
  }

  if (!ok) {
    DestroyWindow(hwnd);
    return 2;
  }

  if (!cfg.readyEventName.empty()) {
    hkd::UniqueHandle ev(OpenEventW(EVENT_MODIFY_STATE, FALSE, cfg.readyEventName.c_str()));
    if (ev) {
      SetEvent(ev.get());
    }
  }

  if (cfg.durationMs > 0) {
    SetTimer(hwnd, 1, cfg.durationMs, nullptr);
  }

  MSG msg{};
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    if (msg.message == WM_HOTKEY && msg.hwnd == nullptr) {
      // Thread hotkey received (simulates Qt QAbstractNativeEventFilter / PixPin)
      continue;
    }
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }

  switch (cfg.mode) {
    case TestMode::RhkHwnd:
      UnregisterHotKey(hwnd, 1001);
      break;
    case TestMode::RhkNull:
      UnregisterHotKey(nullptr, 1002);
      break;
    case TestMode::WmSetHotKey:
      SendMessageW(hwnd, WM_SETHOTKEY, 0, 0);
      break;
    case TestMode::LlSwallow:
      if (g_llHook) {
        UnhookWindowsHookEx(g_llHook);
        g_llHook = nullptr;
      }
      break;
  }

  return 0;
}
