// Hotkey Detective Plus - Safe global hook DLL (x64 & x86)
// Original work: Copyright (C) 2021 Krzysztof "Itachi" Bąk (ITachiLab/hotkey-detective, GPL-3.0)
// Modified for Hotkey Detective Plus on 2026-12-14. Licensed under GPL-3.0.
//
// Key improvements over upstream 1.2.0-alpha:
// 1. Minimal DllMain (no CreateThread, no user32/shlwapi calls under Loader Lock).
// 2. Lazy one-time initialization via InitOnceExecuteOnce.
// 3. Reports GetCurrentProcessId(), GetCurrentThreadId(), raw HWND and cached
//    process image path directly into a fixed-ABI lock-free shared ring buffer,
//    fixing RegisterHotKey(NULL, ...) (e.g. Qt/QxtGlobalShortcut/PixPin) empty path.
// 4. Immune to UIPI (uses cross-integrity shared memory + named notify event).
// 5. Proper code < 0 checks, PM_REMOVE filtering, re-entrancy guard, and
//    cross-hook same-thread deduplication; removes false-positive WM_ACTIVATE trigger.

#include "HkdHook.h"

#include <cstring>

#include "HkdProtocol.h"
#include "KeyUtils.h"

namespace {

HINSTANCE g_dllInstance = nullptr;
INIT_ONCE g_initOnce = INIT_ONCE_STATIC_INIT;

HANDLE g_sharedMapping = nullptr;
hkd::HkdSharedData* g_sharedData = nullptr;
HANDLE g_notifyEvent = nullptr;

bool g_initOk = false;
bool g_isSelfProcess = false;
volatile LONG g_counted = 0;
volatile LONG g_boundSessionId = 0;
DWORD g_currentPid = 0;
bool g_hasCachedPath = false;
wchar_t g_cachedPath[hkd::HKD_MAX_PATH_CHARS] = {};

constexpr uint8_t kCurrentArch =
#ifdef _WIN64
    static_cast<uint8_t>(hkd::ProcessArch::X64);
#else
    static_cast<uint8_t>(hkd::ProcessArch::X86);
#endif

struct ThreadDedupState {
  ULONGLONG lastTick = 0;
  uint32_t lastVk = 0;
  uint32_t lastMods = 0;
  uint8_t lastMech = 0;
  uint8_t lastSource = 0;
  bool inHook = false;
};

thread_local ThreadDedupState t_state{};

constexpr uint8_t kSourceGetMessage = 1;
constexpr uint8_t kSourceCallWndProc = 2;
constexpr uint8_t kSourceSysMsgFilter = 3;

BOOL CALLBACK initHookContext(PINIT_ONCE /*initOnce*/, PVOID /*param*/, PVOID* /*ctx*/) {
  g_currentPid = GetCurrentProcessId();

  g_sharedMapping = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, hkd::HKD_MMF_NAME);
  if (!g_sharedMapping) {
    return TRUE;
  }

  g_sharedData = static_cast<hkd::HkdSharedData*>(
      MapViewOfFile(g_sharedMapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(hkd::HkdSharedData)));
  if (!g_sharedData) {
    CloseHandle(g_sharedMapping);
    g_sharedMapping = nullptr;
    return TRUE;
  }

  if (g_sharedData->magic != hkd::HKD_PROTOCOL_MAGIC ||
      g_sharedData->version != hkd::HKD_PROTOCOL_VERSION) {
    UnmapViewOfFile(g_sharedData);
    g_sharedData = nullptr;
    CloseHandle(g_sharedMapping);
    g_sharedMapping = nullptr;
    return TRUE;
  }

  if (g_currentPid == g_sharedData->mainPid ||
      (g_sharedData->helperPid != 0 && g_currentPid == g_sharedData->helperPid)) {
    g_isSelfProcess = true;
    UnmapViewOfFile(g_sharedData);
    g_sharedData = nullptr;
    CloseHandle(g_sharedMapping);
    g_sharedMapping = nullptr;
    return TRUE;
  }

  if (InterlockedCompareExchange(&g_sharedData->shuttingDown, 0, 0) != 0) {
    UnmapViewOfFile(g_sharedData);
    g_sharedData = nullptr;
    CloseHandle(g_sharedMapping);
    g_sharedMapping = nullptr;
    return TRUE;
  }

  g_notifyEvent = OpenEventW(EVENT_MODIFY_STATE, FALSE, hkd::HKD_NOTIFY_EVENT_NAME);

  const DWORD pathLen = GetModuleFileNameW(nullptr, g_cachedPath, hkd::HKD_MAX_PATH_CHARS);
  if (pathLen > 0 && pathLen < hkd::HKD_MAX_PATH_CHARS) {
    g_cachedPath[pathLen] = L'\0';
    g_hasCachedPath = true;
  } else {
    g_cachedPath[0] = L'\0';
    g_hasCachedPath = false;
  }

#ifdef _WIN64
  InterlockedIncrement(&g_sharedData->injectCount64);
#else
  InterlockedIncrement(&g_sharedData->injectCount32);
#endif
  const LONG curSid = InterlockedCompareExchange(&g_sharedData->sessionId, 0, 0);
  InterlockedExchange(&g_boundSessionId, curSid);
  InterlockedExchange(&g_counted, 1);
  g_initOk = true;
  return TRUE;
}

inline bool ensureReady() {
  InitOnceExecuteOnce(&g_initOnce, initHookContext, nullptr, nullptr);
  if (!g_initOk || g_isSelfProcess || !g_sharedData) {
    return false;
  }
  if (InterlockedCompareExchange(&g_sharedData->shuttingDown, 0, 0) != 0) {
    return false;
  }
  if (InterlockedCompareExchange(&g_sharedData->active, 0, 0) != 1) {
    return false;
  }

  const LONG curSid = InterlockedCompareExchange(&g_sharedData->sessionId, 0, 0);
  if (curSid == 0) {
    return false;
  }
  const LONG boundSid = InterlockedCompareExchange(&g_boundSessionId, 0, 0);
  if (curSid != boundSid) {
    // Support safe atomic session rebinding if a fixed staging slot was reused while
    // a lingering process still held this DLL mapped from an earlier session.
    if (g_currentPid == g_sharedData->mainPid ||
        (g_sharedData->helperPid != 0 && g_currentPid == g_sharedData->helperPid)) {
      return false;
    }
    if (InterlockedCompareExchange(&g_boundSessionId, curSid, boundSid) == boundSid) {
#ifdef _WIN64
      InterlockedIncrement(&g_sharedData->injectCount64);
#else
      InterlockedIncrement(&g_sharedData->injectCount32);
#endif
      InterlockedExchange(&g_counted, 1);
      if (!g_notifyEvent) {
        g_notifyEvent = OpenEventW(EVENT_MODIFY_STATE, FALSE, hkd::HKD_NOTIFY_EVENT_NAME);
      }
    }
  }
  return true;
}

void emitEvent(HWND hwnd, DWORD overridePid, uint32_t vk, uint32_t modifiers, int32_t hotkeyId,
               hkd::TriggerMechanism mechanism, uint8_t source) {
  if (!g_sharedData || vk == 0) {
    return;
  }

  const DWORD reportPid = (overridePid != 0) ? overridePid : g_currentPid;
  const bool isSelfTarget = (reportPid == g_currentPid);

  const ULONGLONG now = GetTickCount64();
  const uint8_t mechVal = static_cast<uint8_t>(mechanism);

  // Deduplicate:
  // - For WM_HOTKEY: deduplicate across WH_GETMESSAGE -> WH_CALLWNDPROC (25ms)
  // - For WM_SETHOTKEY: deduplicate duplicate WM_ACTIVATE / SC_HOTKEY bursts (150ms)
  const bool isWmSetHotkey = (mechanism == hkd::TriggerMechanism::WmSetHotKey);
  const ULONGLONG dedupWindow = isWmSetHotkey ? 150 : 25;
  if ((isWmSetHotkey || t_state.lastSource != source) &&
      t_state.lastVk == vk &&
      t_state.lastMods == modifiers &&
      t_state.lastMech == mechVal &&
      (now - t_state.lastTick) <= dedupWindow) {
    return;
  }

  t_state.lastTick = now;
  t_state.lastVk = vk;
  t_state.lastMods = modifiers;
  t_state.lastMech = mechVal;
  t_state.lastSource = source;

  const LONG seq = InterlockedIncrement(&g_sharedData->writeIndex) - 1;
  const uint32_t idx = static_cast<uint32_t>(seq) & hkd::HKD_RING_MASK;
  hkd::HkdEventRecord& slot = g_sharedData->ring[idx];

  if (InterlockedCompareExchange(&slot.state, hkd::SLOT_WRITING, hkd::SLOT_EMPTY) != hkd::SLOT_EMPTY) {
    InterlockedIncrement(&g_sharedData->droppedEvents);
    return;
  }

  slot.seq = static_cast<uint32_t>(seq);
  slot.pid = reportPid;
  slot.tid = isSelfTarget ? GetCurrentThreadId() : 0;
  slot.hwnd = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(hwnd));
  slot.timestampMs = now;
  slot.vk = vk;
  slot.modifiers = modifiers;
  slot.hotkeyId = hotkeyId;
  slot.mechanism = mechVal;
  slot.arch = isSelfTarget ? kCurrentArch : static_cast<uint8_t>(hkd::ProcessArch::Unknown);

  uint16_t flags = 0;
  if (isSelfTarget && g_hasCachedPath) flags |= hkd::HKD_FLAG_HAS_PATH;
  if (source == kSourceCallWndProc) flags |= hkd::HKD_FLAG_FROM_CALLWNDPROC;
  if (source == kSourceSysMsgFilter) flags |= hkd::HKD_FLAG_FROM_SYSMSGFILTER;
  slot.flags = flags;

  if (isSelfTarget && g_hasCachedPath) {
    wcsncpy_s(slot.processPath, hkd::HKD_MAX_PATH_CHARS, g_cachedPath, _TRUNCATE);
  } else {
    slot.processPath[0] = L'\0';
  }

  InterlockedExchange(&slot.state, hkd::SLOT_READY);

  if (g_notifyEvent) {
    SetEvent(g_notifyEvent);
  }
}

void handleWmHotkey(HWND hwnd, WPARAM wParam, LPARAM lParam, uint8_t source) {
  const hkd::HotkeyCombo combo = hkd::decodeWmHotkeyLParam(lParam);
  const hkd::TriggerMechanism mech =
      (hwnd == nullptr) ? hkd::TriggerMechanism::RegisterHotKeyThread
                        : hkd::TriggerMechanism::RegisterHotKeyHwnd;
  emitEvent(hwnd, 0, combo.vk, combo.modifiers, static_cast<int32_t>(wParam), mech, source);
}

void handleScHotkey(HWND hwnd, LPARAM lParam, uint8_t source) {
  HWND target = (lParam != 0 && IsWindow(reinterpret_cast<HWND>(lParam)))
                    ? reinterpret_cast<HWND>(lParam)
                    : hwnd;
  if (!target || t_state.inHook) {
    return;
  }
  DWORD targetPid = 0;
  GetWindowThreadProcessId(target, &targetPid);
  // Skip self host/helper
  if (g_sharedData && (targetPid == g_sharedData->mainPid ||
                       (g_sharedData->helperPid != 0 && targetPid == g_sharedData->helperPid))) {
    return;
  }

  t_state.inHook = true;
  DWORD_PTR rawHotkey = 0;
  const LRESULT ok = SendMessageTimeoutW(
      target, WM_GETHOTKEY, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 50, &rawHotkey);
  t_state.inHook = false;

  if (ok != 0 && rawHotkey != 0) {
    const hkd::HotkeyCombo combo = hkd::decodeWmGetHotkeyWord(LOWORD(rawHotkey));
    emitEvent(target, targetPid, combo.vk, combo.modifiers, 0, hkd::TriggerMechanism::WmSetHotKey, source);
  }
}

void handleWmActivateHotkey(HWND hwnd, WPARAM wParam, uint8_t source) {
  if (!hwnd || LOWORD(wParam) != WA_ACTIVE || t_state.inHook || !g_sharedData) {
    return;
  }
  // Only query WM_GETHOTKEY if a real hotkey combo was observed by WH_KEYBOARD_LL within 350ms,
  // completely eliminating false positives when switching windows by mouse or Alt+Tab.
  const DWORD lastTick =
      static_cast<DWORD>(InterlockedCompareExchange(&g_sharedData->lastLlTick32, 0, 0));
  if (lastTick == 0 || (GetTickCount() - lastTick) > 350) {
    return;
  }

  t_state.inHook = true;
  DWORD_PTR rawHotkey = 0;
  const LRESULT ok = SendMessageTimeoutW(
      hwnd, WM_GETHOTKEY, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 50, &rawHotkey);
  t_state.inHook = false;

  if (ok != 0 && rawHotkey != 0) {
    const hkd::HotkeyCombo combo = hkd::decodeWmGetHotkeyWord(LOWORD(rawHotkey));
    const LONG packedLl = InterlockedCompareExchange(&g_sharedData->lastLlKeyPacked, 0, 0);
    if (combo.vk != 0 &&
        combo.vk == hkd::unpackLlVk(packedLl) &&
        combo.modifiers == hkd::unpackLlMods(packedLl)) {
      emitEvent(hwnd, 0, combo.vk, combo.modifiers, 0, hkd::TriggerMechanism::WmSetHotKey, source);
    }
  }
}

LRESULT CALLBACK hookGetMessage(int code, WPARAM wParam, LPARAM lParam) {
  if (code >= 0 && wParam == PM_REMOVE && lParam != 0) {
    if (ensureReady()) {
      const auto* msg = reinterpret_cast<const MSG*>(lParam);
      if (msg->message == WM_HOTKEY) {
        handleWmHotkey(msg->hwnd, msg->wParam, msg->lParam, kSourceGetMessage);
      } else if (msg->message == WM_SYSCOMMAND && ((msg->wParam & 0xFFF0) == SC_HOTKEY)) {
        handleScHotkey(msg->hwnd, msg->lParam, kSourceGetMessage);
      } else if (msg->message == WM_ACTIVATE) {
        handleWmActivateHotkey(msg->hwnd, msg->wParam, kSourceGetMessage);
      }
    }
  }
  return CallNextHookEx(nullptr, code, wParam, lParam);
}

LRESULT CALLBACK hookCallWndProc(int code, WPARAM wParam, LPARAM lParam) {
  if (code >= 0 && lParam != 0) {
    if (ensureReady()) {
      const auto* cwp = reinterpret_cast<const CWPSTRUCT*>(lParam);
      if (cwp->message == WM_HOTKEY) {
        handleWmHotkey(cwp->hwnd, cwp->wParam, cwp->lParam, kSourceCallWndProc);
      } else if (cwp->message == WM_SYSCOMMAND && ((cwp->wParam & 0xFFF0) == SC_HOTKEY)) {
        handleScHotkey(cwp->hwnd, cwp->lParam, kSourceCallWndProc);
      } else if (cwp->message == WM_ACTIVATE) {
        handleWmActivateHotkey(cwp->hwnd, cwp->wParam, kSourceCallWndProc);
      }
    }
  }
  return CallNextHookEx(nullptr, code, wParam, lParam);
}

LRESULT CALLBACK hookSysMsgFilter(int code, WPARAM wParam, LPARAM lParam) {
  if (code >= 0 && lParam != 0) {
    if (ensureReady()) {
      const auto* msg = reinterpret_cast<const MSG*>(lParam);
      if (msg->message == WM_SYSCOMMAND && ((msg->wParam & 0xFFF0) == SC_HOTKEY)) {
        handleScHotkey(msg->hwnd, msg->lParam, kSourceSysMsgFilter);
      }
    }
  }
  return CallNextHookEx(nullptr, code, wParam, lParam);
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID reserved) {
  if (reason == DLL_PROCESS_ATTACH) {
    g_dllInstance = hInst;
    DisableThreadLibraryCalls(hInst);
    return TRUE;
  }

  if (reason == DLL_PROCESS_DETACH) {
    if (InterlockedCompareExchange(&g_counted, 0, 0) != 0 && g_sharedData != nullptr &&
        InterlockedCompareExchange(&g_sharedData->sessionId, 0, 0) ==
            InterlockedCompareExchange(&g_boundSessionId, 0, 0)) {
#ifdef _WIN64
      InterlockedDecrement(&g_sharedData->injectCount64);
#else
      InterlockedDecrement(&g_sharedData->injectCount32);
#endif
      InterlockedExchange(&g_counted, 0);
    }

    if (reserved == nullptr) {
      if (g_notifyEvent) {
        CloseHandle(g_notifyEvent);
        g_notifyEvent = nullptr;
      }
      if (g_sharedData) {
        UnmapViewOfFile(g_sharedData);
        g_sharedData = nullptr;
      }
      if (g_sharedMapping) {
        CloseHandle(g_sharedMapping);
        g_sharedMapping = nullptr;
      }
    }
  }
  return TRUE;
}

extern "C" {

HHOOK __cdecl hkdSetupHook(int hookType) {
  HOOKPROC proc = nullptr;
  switch (hookType) {
    case WH_GETMESSAGE:
      proc = hookGetMessage;
      break;
    case WH_CALLWNDPROC:
      proc = hookCallWndProc;
      break;
    case WH_SYSMSGFILTER:
      proc = hookSysMsgFilter;
      break;
    default:
      return nullptr;
  }
  return SetWindowsHookExW(hookType, proc, g_dllInstance, 0);
}

BOOL __cdecl hkdRemoveHook(HHOOK hookHandle) {
  if (!hookHandle) {
    return TRUE;
  }
  return UnhookWindowsHookEx(hookHandle);
}

uint32_t __cdecl hkdGetHookArch(void) {
  return kCurrentArch;
}

}  // extern "C"
