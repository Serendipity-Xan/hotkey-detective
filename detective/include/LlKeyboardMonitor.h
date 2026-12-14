// Hotkey Detective Plus - Observe-only WH_KEYBOARD_LL monitor & 3-way correlator
// Licensed under GPL-3.0.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "HkdProtocol.h"

namespace hkd {

constexpr UINT WM_APP_LL_KEY_EVENT = WM_APP + 101;
constexpr UINT WM_APP_HOOK_EVENT = WM_APP + 102;
constexpr UINT WM_APP_REFRESH_STATUS = WM_APP + 103;

struct CorrelatedHintEvent {
  uint32_t modifiers = 0;
  uint32_t vk = 0;
  TriggerMechanism mechanism = TriggerMechanism::Unknown;
  std::wstring detail;
};

class LlKeyboardMonitor final {
 public:
  LlKeyboardMonitor() = default;
  ~LlKeyboardMonitor();

  LlKeyboardMonitor(const LlKeyboardMonitor&) = delete;
  LlKeyboardMonitor& operator=(const LlKeyboardMonitor&) = delete;

  using SyncKeyNotifyFn = std::function<void(uint32_t modifiers, uint32_t vk)>;

  bool install(HWND targetHwnd, SyncKeyNotifyFn onSyncKeyObserved = {});
  void uninstall();
  bool reinstall();

  [[nodiscard]] bool isInstalled() const noexcept { return hookHandle_ != nullptr; }
  void setPaused(bool paused) noexcept { paused_ = paused; }

  // Called on UI thread when WM_APP_LL_KEY_EVENT arrives from LL hook callback
  void onLlComboPressed(uint32_t modifiers, uint32_t vk, bool mainWindowFocused);

  // Called on UI thread when HookEngine delivers a captured WM_HOTKEY / SC_HOTKEY event
  void notifyHookCaptured(uint32_t modifiers, uint32_t vk);

  // Called on UI thread when the main window itself receives WM_KEYDOWN / WM_SYSKEYDOWN
  // Returns true if a corresponding unassigned event should be emitted.
  bool notifyMainWindowKeyDown(uint32_t modifiers, uint32_t vk, CorrelatedHintEvent& outEvent);

  // Marks a pending combo as handled by the main window (e.g. Ctrl+C copy row)
  // without emitting an Unassigned or SuspectedLlHookSwallow event.
  void markMainWindowConsumed(uint32_t modifiers, uint32_t vk);

  // Returns true for standard Windows window-navigation / system menu combos
  // (Alt+Tab, Alt+Shift+Tab, Alt+Esc, Alt+Space, Alt+F4) that should pass through untouched.
  static bool isSystemWindowNavCombo(uint32_t modifiers, uint32_t vk) noexcept;

  // Called periodically on UI thread (e.g. every 60ms) to resolve timed-out pending combos
  std::vector<CorrelatedHintEvent> pollExpired(bool currentProcessElevated);

  void clearPending();

 private:
  struct PendingStroke {
    uint32_t modifiers = 0;
    uint32_t vk = 0;
    ULONGLONG tickMs = 0;
    bool mainWindowFocused = false;
    bool matchedByHook = false;
    bool matchedByMainWindow = false;
  };

  static LRESULT CALLBACK lowLevelKeyboardProc(int code, WPARAM wParam, LPARAM lParam);
  static bool isStandaloneMonitorKey(uint32_t vk) noexcept;

  static LlKeyboardMonitor* s_instance_;

  HWND targetHwnd_ = nullptr;
  HHOOK hookHandle_ = nullptr;
  bool paused_ = false;
  SyncKeyNotifyFn onSyncKeyObserved_;

  // Modifier tracking strictly updated on the UI/LL-hook thread
  bool lCtrlDown_ = false;
  bool rCtrlDown_ = false;
  bool lAltDown_ = false;
  bool rAltDown_ = false;
  bool lShiftDown_ = false;
  bool rShiftDown_ = false;
  bool lWinDown_ = false;
  bool rWinDown_ = false;
  ULONGLONG ctrlDownTick_ = 0;
  ULONGLONG altDownTick_ = 0;
  ULONGLONG shiftDownTick_ = 0;
  ULONGLONG winDownTick_ = 0;

  std::vector<PendingStroke> pending_;
};

}  // namespace hkd
