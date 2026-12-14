// Hotkey Detective Plus - Background x86 Hook Helper
// Coordinates 32-bit global hooks for WOW64 processes alongside the x64 main host.
// Licensed under GPL-3.0.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

#include <cstdlib>
#include <string>

#include "HkdHook.h"
#include "HkdProtocol.h"
#include "SecurityUtils.h"

namespace {

struct HelperOptions {
  std::wstring dllPath;
  DWORD parentPid = 0;
};

std::wstring getSelfDirectory() {
  wchar_t buf[32768] = {};
  const DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(_countof(buf)));
  if (len == 0 || len >= _countof(buf)) return L".";
  std::wstring path(buf, len);
  const size_t pos = path.find_last_of(L"\\/");
  return (pos == std::wstring::npos) ? L"." : path.substr(0, pos);
}

HelperOptions parseArgs() {
  HelperOptions opts;
  int argc = 0;
  LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (argv) {
    for (int i = 1; i < argc; ++i) {
      const std::wstring arg = argv[i];
      if (arg == L"--dll" && i + 1 < argc) {
        opts.dllPath = argv[++i];
      } else if (arg == L"--parent-pid" && i + 1 < argc) {
        opts.parentPid = static_cast<DWORD>(wcstoul(argv[++i], nullptr, 10));
      }
    }
    LocalFree(argv);
  }
  if (opts.dllPath.empty()) {
    opts.dllPath = getSelfDirectory() + L"\\hkd_hook_x86.dll";
  }
  return opts;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/,
                    PWSTR /*lpCmdLine*/, int /*nShowCmd*/) {
  const HelperOptions opts = parseArgs();

  hkd::UniqueHandle mapping(
      OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, hkd::HKD_MMF_NAME));
  if (!mapping) {
    return 10;
  }

  auto* shared = static_cast<hkd::HkdSharedData*>(
      MapViewOfFile(mapping.get(), FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(hkd::HkdSharedData)));
  if (!shared) {
    return 11;
  }

  auto cleanupMapping = [&]() {
    UnmapViewOfFile(shared);
    shared = nullptr;
  };

  if (shared->magic != hkd::HKD_PROTOCOL_MAGIC ||
      shared->version != hkd::HKD_PROTOCOL_VERSION) {
    cleanupMapping();
    return 12;
  }

  shared->helperPid = GetCurrentProcessId();

  hkd::UniqueHandle readyEvent(OpenEventW(EVENT_MODIFY_STATE, FALSE, hkd::HKD_HELPER_READY_EVENT));
  hkd::UniqueHandle stopEvent(OpenEventW(SYNCHRONIZE, FALSE, hkd::HKD_HELPER_STOP_EVENT));

  auto reportFailure = [&](DWORD err, int exitCode) -> int {
    shared->helperLastError = err;
    InterlockedExchange(&shared->helperState, 2);
    if (readyEvent) {
      SetEvent(readyEvent.get());
    }
    cleanupMapping();
    return exitCode;
  };

  HMODULE hookMod = LoadLibraryW(opts.dllPath.c_str());
  if (!hookMod) {
    return reportFailure(GetLastError(), 20);
  }

  const auto pSetupHook =
      reinterpret_cast<HkdSetupHookFn>(GetProcAddress(hookMod, "hkdSetupHook"));
  const auto pRemoveHook =
      reinterpret_cast<HkdRemoveHookFn>(GetProcAddress(hookMod, "hkdRemoveHook"));
  if (!pSetupHook || !pRemoveHook) {
    const DWORD err = GetLastError();
    FreeLibrary(hookMod);
    return reportFailure(err, 21);
  }

  // Ensure this thread owns a message queue
  MSG initMsg{};
  PeekMessageW(&initMsg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

  WNDCLASSW wc{};
  wc.lpfnWndProc = DefWindowProcW;
  wc.hInstance = hInstance;
  wc.lpszClassName = L"HkdHelperX86HiddenWnd";
  RegisterClassW(&wc);
  HWND hiddenWnd = CreateWindowExW(
      0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, hInstance, nullptr);

  DWORD hookErr = 0;
  HHOOK hGetMsg = pSetupHook(WH_GETMESSAGE);
  HHOOK hCallWnd = nullptr;
  HHOOK hSysMsg = nullptr;
  if (!hGetMsg) {
    hookErr = GetLastError();
  } else {
    hCallWnd = pSetupHook(WH_CALLWNDPROC);
    if (!hCallWnd) {
      hookErr = GetLastError();
    } else {
      hSysMsg = pSetupHook(WH_SYSMSGFILTER);
      if (!hSysMsg) {
        hookErr = GetLastError();
      }
    }
  }

  if (!hGetMsg || !hCallWnd || !hSysMsg) {
    if (hGetMsg) pRemoveHook(hGetMsg);
    if (hCallWnd) pRemoveHook(hCallWnd);
    if (hSysMsg) pRemoveHook(hSysMsg);
    if (hiddenWnd) DestroyWindow(hiddenWnd);
    FreeLibrary(hookMod);
    return reportFailure(hookErr, 22);
  }

  shared->helperLastError = 0;
  InterlockedExchange(&shared->helperState, 1);
  if (readyEvent) {
    SetEvent(readyEvent.get());
  }

  hkd::UniqueHandle parentProc;
  if (opts.parentPid != 0) {
    parentProc.reset(OpenProcess(SYNCHRONIZE, FALSE, opts.parentPid));
  }

  HANDLE waitHandles[2] = {};
  DWORD waitCount = 0;
  if (stopEvent) waitHandles[waitCount++] = stopEvent.get();
  if (parentProc) waitHandles[waitCount++] = parentProc.get();

  bool running = true;
  while (running) {
    DWORD waitResult = WAIT_TIMEOUT;
    if (waitCount > 0) {
      waitResult = MsgWaitForMultipleObjects(waitCount, waitHandles, FALSE, 250, QS_ALLINPUT);
    } else {
      waitResult = MsgWaitForMultipleObjects(0, nullptr, FALSE, 250, QS_ALLINPUT);
    }

    if (waitCount > 0 && waitResult < WAIT_OBJECT_0 + waitCount) {
      running = false;
      break;
    }

    if (InterlockedCompareExchange(&shared->shuttingDown, 0, 0) != 0) {
      running = false;
      break;
    }

    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      if (msg.message == WM_QUIT) {
        running = false;
        break;
      }
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }

  pRemoveHook(hGetMsg);
  pRemoveHook(hCallWnd);
  pRemoveHook(hSysMsg);

  // Gently nudge message loops to drop the 32-bit hook DLL cleanly
  DWORD_PTR broadcastRes = 0;
  SendMessageTimeoutW(
      HWND_BROADCAST, WM_NULL, 0, 0, SMTO_ABORTIFHUNG | SMTO_NOTIMEOUTIFNOTHUNG, 80, &broadcastRes);

  if (hiddenWnd) {
    DestroyWindow(hiddenWnd);
  }
  FreeLibrary(hookMod);

  InterlockedExchange(&shared->helperState, 3);
  cleanupMapping();
  return 0;
}
