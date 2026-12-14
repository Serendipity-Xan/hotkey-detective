// Hotkey Detective Plus - Observe-only WH_KEYBOARD_LL monitor & 3-way correlator
// Licensed under GPL-3.0.

#include "LlKeyboardMonitor.h"

#include <algorithm>

#include "HotkeyProber.h"
#include "KeyUtils.h"
#include "ProcessUtils.h"

namespace hkd {

LlKeyboardMonitor* LlKeyboardMonitor::s_instance_ = nullptr;

namespace {
constexpr ULONGLONG kCorrelateTimeoutMs = 220;
constexpr ULONGLONG kRepeatDebounceMs = 80;
}  // namespace

LlKeyboardMonitor::~LlKeyboardMonitor() {
  uninstall();
}

bool LlKeyboardMonitor::install(HWND targetHwnd, SyncKeyNotifyFn onSyncKeyObserved) {
  uninstall();
  targetHwnd_ = targetHwnd;
  onSyncKeyObserved_ = std::move(onSyncKeyObserved);
  s_instance_ = this;
  lCtrlDown_ = rCtrlDown_ = lAltDown_ = rAltDown_ = false;
  lShiftDown_ = rShiftDown_ = lWinDown_ = rWinDown_ = false;

  hookHandle_ = SetWindowsHookExW(WH_KEYBOARD_LL, lowLevelKeyboardProc, GetModuleHandleW(nullptr), 0);
  if (!hookHandle_) {
    s_instance_ = nullptr;
    return false;
  }
  return true;
}

void LlKeyboardMonitor::uninstall() {
  if (hookHandle_) {
    UnhookWindowsHookEx(hookHandle_);
    hookHandle_ = nullptr;
  }
  if (s_instance_ == this) {
    s_instance_ = nullptr;
  }
  pending_.clear();
}

bool LlKeyboardMonitor::reinstall() {
  HWND hwnd = targetHwnd_;
  if (!hwnd) return false;
  auto cb = onSyncKeyObserved_;
  return install(hwnd, std::move(cb));
}

bool LlKeyboardMonitor::isStandaloneMonitorKey(uint32_t vk) noexcept {
  if (vk >= VK_F1 && vk <= VK_F24) return true;
  switch (vk) {
    case VK_SNAPSHOT:
    case VK_PAUSE:
    case VK_SCROLL:
    case VK_MEDIA_PLAY_PAUSE:
    case VK_MEDIA_NEXT_TRACK:
    case VK_MEDIA_PREV_TRACK:
    case VK_MEDIA_STOP:
    case VK_VOLUME_MUTE:
      return true;
    default:
      return false;
  }
}

bool LlKeyboardMonitor::isSystemWindowNavCombo(uint32_t modifiers, uint32_t vk) noexcept {
  // Suppress noisy system window switching / system menu shortcuts when user leaves or controls app
  if (modifiers == MOD_ALT && (vk == VK_TAB || vk == VK_ESCAPE || vk == VK_SPACE || vk == VK_F4)) {
    return true;
  }
  if (modifiers == (MOD_ALT | MOD_SHIFT) && vk == VK_TAB) {
    return true;
  }
  return false;
}

LRESULT CALLBACK LlKeyboardMonitor::lowLevelKeyboardProc(int code, WPARAM wParam, LPARAM lParam) {
  LlKeyboardMonitor* self = s_instance_;
  if (code == HC_ACTION && self && lParam != 0) {
    const auto* kb = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
    const bool isDown = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
    const bool isUp = (wParam == WM_KEYUP || wParam == WM_SYSKEYUP);
    const uint32_t vk = kb->vkCode;
    const ULONGLONG now = GetTickCount64();

    auto updateMod = [&](bool down) -> bool {
      switch (vk) {
        case VK_LCONTROL: self->lCtrlDown_ = down; if (down) self->ctrlDownTick_ = now; return true;
        case VK_RCONTROL: self->rCtrlDown_ = down; if (down) self->ctrlDownTick_ = now; return true;
        case VK_CONTROL:  self->lCtrlDown_ = down; if (down) self->ctrlDownTick_ = now; return true;
        case VK_LMENU:    self->lAltDown_ = down; if (down) self->altDownTick_ = now; return true;
        case VK_RMENU:    self->rAltDown_ = down; if (down) self->altDownTick_ = now; return true;
        case VK_MENU:     self->lAltDown_ = down; if (down) self->altDownTick_ = now; return true;
        case VK_LSHIFT:   self->lShiftDown_ = down; if (down) self->shiftDownTick_ = now; return true;
        case VK_RSHIFT:   self->rShiftDown_ = down; if (down) self->shiftDownTick_ = now; return true;
        case VK_SHIFT:    self->lShiftDown_ = down; if (down) self->shiftDownTick_ = now; return true;
        case VK_LWIN:     self->lWinDown_ = down; if (down) self->winDownTick_ = now; return true;
        case VK_RWIN:     self->rWinDown_ = down; if (down) self->winDownTick_ = now; return true;
        default:          return false;
      }
    };

    if (isUp) {
      updateMod(false);
    } else if (isDown) {
      const bool wasMod = updateMod(true);
      if (!wasMod && !self->paused_ && self->targetHwnd_) {
        // Trust sequential LL-hook modifier state within 1500ms (accurate for rapid bursts/macros);
        // auto-clear stale modifiers after >1500ms (e.g., key-up lost during UAC/lock screen).
        auto resolveMod = [&](bool& lDown, bool& rDown, ULONGLONG downTick, bool asyncDown) -> bool {
          if (asyncDown) return true;
          if (lDown || rDown) {
            if ((now - downTick) <= 1500) {
              return true;
            }
            lDown = false;
            rDown = false;
          }
          return false;
        };

        uint32_t mods = 0;
        if (resolveMod(self->lCtrlDown_, self->rCtrlDown_, self->ctrlDownTick_,
                       (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0)) {
          mods |= MOD_CONTROL;
        }
        if (resolveMod(self->lAltDown_, self->rAltDown_, self->altDownTick_,
                       ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0) || ((kb->flags & LLKHF_ALTDOWN) != 0))) {
          mods |= MOD_ALT;
        }
        if (resolveMod(self->lShiftDown_, self->rShiftDown_, self->shiftDownTick_,
                       (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0)) {
          mods |= MOD_SHIFT;
        }
        if (resolveMod(self->lWinDown_, self->rWinDown_, self->winDownTick_,
                       ((GetAsyncKeyState(VK_LWIN) & 0x8000) != 0) ||
                       ((GetAsyncKeyState(VK_RWIN) & 0x8000) != 0))) {
          mods |= MOD_WIN;
        }

        if (mods != 0 || isStandaloneMonitorKey(vk)) {
          // Record timestamp synchronously (pure shared-memory write, nanoseconds) BEFORE
          // CallNextHookEx returns so WM_SETHOTKEY activation hooks see the exact key immediately.
          if (self->onSyncKeyObserved_) {
            self->onSyncKeyObserved_(mods, vk);
          }
          if (!isSystemWindowNavCombo(mods, vk)) {
            const HWND fg = GetForegroundWindow();
            const bool focused = (fg != nullptr) &&
                                 (fg == self->targetHwnd_ || IsChild(self->targetHwnd_, fg));
            // Never block inside WH_KEYBOARD_LL: post asynchronously to UI thread
            PostMessageW(self->targetHwnd_,
                         WM_APP_LL_KEY_EVENT,
                         MAKEWPARAM(static_cast<WORD>(vk), static_cast<WORD>(mods)),
                         focused ? 1 : 0);
          }
        }
      }
    }
  }
  return CallNextHookEx(self ? self->hookHandle_ : nullptr, code, wParam, lParam);
}

void LlKeyboardMonitor::onLlComboPressed(uint32_t modifiers, uint32_t vk, bool mainWindowFocused) {
  if (paused_ || vk == 0) {
    return;
  }
  const ULONGLONG now = GetTickCount64();

  for (auto& item : pending_) {
    if (item.modifiers == modifiers && item.vk == vk && (now - item.tickMs) <= kRepeatDebounceMs) {
      item.tickMs = now;
      item.mainWindowFocused = item.mainWindowFocused || mainWindowFocused;
      return;
    }
  }

  PendingStroke s{};
  s.modifiers = modifiers;
  s.vk = vk;
  s.tickMs = now;
  s.mainWindowFocused = mainWindowFocused;
  pending_.push_back(s);
}

void LlKeyboardMonitor::notifyHookCaptured(uint32_t modifiers, uint32_t vk) {
  const ULONGLONG now = GetTickCount64();
  for (auto& item : pending_) {
    if (item.vk == vk && item.modifiers == modifiers && (now - item.tickMs) <= 600) {
      item.matchedByHook = true;
    }
  }
}

bool LlKeyboardMonitor::notifyMainWindowKeyDown(uint32_t modifiers, uint32_t vk,
                                                CorrelatedHintEvent& outEvent) {
  if (paused_ || vk == 0 || isModifierVk(vk)) {
    return false;
  }
  if (isSystemWindowNavCombo(modifiers, vk)) {
    return false;
  }
  if (modifiers == 0 && !isStandaloneMonitorKey(vk)) {
    return false;
  }

  const ULONGLONG now = GetTickCount64();
  uint32_t resolvedMods = modifiers;
  for (auto& item : pending_) {
    if (item.vk == vk && (now - item.tickMs) <= 400 &&
        (item.modifiers == modifiers || (modifiers != 0 && (item.modifiers & modifiers) == modifiers))) {
      item.matchedByMainWindow = true;
      resolvedMods = item.modifiers;
      if (item.matchedByHook) {
        return false;
      }
    }
  }

  outEvent.modifiers = resolvedMods;
  outEvent.vk = vk;
  outEvent.mechanism = TriggerMechanism::Unassigned;
  outEvent.detail = L"按键直达主窗口，当前未被全局热键或低级钩子占用";
  return true;
}

void LlKeyboardMonitor::markMainWindowConsumed(uint32_t modifiers, uint32_t vk) {
  const ULONGLONG now = GetTickCount64();
  for (auto& item : pending_) {
    if (item.vk == vk && (now - item.tickMs) <= 400 &&
        (item.modifiers == modifiers || (modifiers != 0 && (item.modifiers & modifiers) == modifiers))) {
      item.matchedByMainWindow = true;
    }
  }
}

std::vector<CorrelatedHintEvent> LlKeyboardMonitor::pollExpired(bool currentProcessElevated) {
  std::vector<CorrelatedHintEvent> hints;
  if (pending_.empty()) {
    return hints;
  }

  const ULONGLONG now = GetTickCount64();
  std::vector<PendingStroke> remaining;
  remaining.reserve(pending_.size());

  for (const auto& item : pending_) {
    if (now - item.tickMs < kCorrelateTimeoutMs) {
      remaining.push_back(item);
      continue;
    }

    if (item.matchedByHook || item.matchedByMainWindow) {
      continue;
    }

    // Key disappeared before reaching main window and no hook DLL reported WM_HOTKEY/SC_HOTKEY.
    // Cross-check with zero-side-effect RegisterHotKey probe to classify accurately.
    const ProbeResult probe = HotkeyProber::probeSingle(item.modifiers, item.vk);

    if (probe.status == ProbeStatus::Occupied) {
      CorrelatedHintEvent ev{};
      ev.modifiers = item.modifiers;
      ev.vk = item.vk;
      ev.mechanism = TriggerMechanism::HighPrivOrSystemHotkey;
      if (!currentProcessElevated) {
        ev.detail = L"已被高权限或系统进程通过 RegisterHotKey 占用（当前未以管理员运行，请点击“以管理员重启”再测）";
      } else {
        ev.detail = L"已被系统保留进程（如 explorer/dwm/UIAccess/PPL）通过 RegisterHotKey 占用，纯用户态钩子无法注入";
      }
      hints.push_back(std::move(ev));
    } else if (item.mainWindowFocused) {
      // Only claim LL-hook swallow when our own window had foreground focus (prevents false positives
      // when user is typing shortcuts inside another active application).
      CorrelatedHintEvent ev{};
      ev.modifiers = item.modifiers;
      ev.vk = item.vk;
      ev.mechanism = TriggerMechanism::SuspectedLlHookSwallow;
      std::wstring msg = L"物理按键在到达主窗口前被拦截，且系统 RegisterHotKey 表空闲，疑似被低级键盘钩子 (WH_KEYBOARD_LL) 吞键";
      const auto suspects = findSuspectedLlHookProcesses();
      if (!suspects.empty()) {
        msg += L"；当前运行中常见挂钩进程参考（非确定归属）：";
        const size_t limit = std::min<size_t>(suspects.size(), 5);
        for (size_t i = 0; i < limit; ++i) {
          if (i > 0) msg += L", ";
          msg += suspects[i];
        }
      }
      ev.detail = std::move(msg);
      hints.push_back(std::move(ev));
    }
  }

  pending_.swap(remaining);
  return hints;
}

void LlKeyboardMonitor::clearPending() {
  pending_.clear();
}

}  // namespace hkd
