// Hotkey Detective Plus - Application Entry Point
// Original work: Copyright (C) 2021 Krzysztof "Itachi" Bąk (ITachiLab/hotkey-detective, GPL-3.0)
// Modified for Hotkey Detective Plus on 2026-12-14. Licensed under GPL-3.0.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>

#include <cstdlib>
#include <string>

#include "HkdProtocol.h"
#include "MainWindow.h"
#include "SecurityUtils.h"

namespace {

struct StartupOptions {
  bool elevatedRelaunch = false;
  DWORD waitPid = 0;
  hkd::VerifyRuntimeOptions verify;
};

struct ComScopeGuard {
  bool ok = false;
  ComScopeGuard() {
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    ok = SUCCEEDED(hr);
  }
  ~ComScopeGuard() {
    if (ok) {
      CoUninitialize();
    }
  }
};

StartupOptions parseStartupOptions() {
  StartupOptions opts;
  int argc = 0;
  LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (!argv) return opts;

  for (int i = 1; i < argc; ++i) {
    const std::wstring arg = argv[i];
    if (arg == L"--elevated-relaunch") {
      opts.elevatedRelaunch = true;
    } else if (arg == L"--wait-pid" && i + 1 < argc) {
      opts.waitPid = static_cast<DWORD>(wcstoul(argv[++i], nullptr, 10));
    } else if (arg == L"--verify-runtime" && i + 1 < argc) {
      opts.verify.enabled = true;
      opts.verify.outputPath = argv[++i];
    } else if (arg == L"--duration-ms" && i + 1 < argc) {
      opts.verify.durationMs = static_cast<DWORD>(wcstoul(argv[++i], nullptr, 10));
    } else if (arg == L"--ready-event" && i + 1 < argc) {
      opts.verify.readyEventName = argv[++i];
    }
  }
  LocalFree(argv);
  return opts;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/,
                    PWSTR /*lpCmdLine*/, int nShowCmd) {
  ComScopeGuard comGuard;
  const StartupOptions opts = parseStartupOptions();

  // When relaunching as admin, wait deterministically until the previous non-elevated process
  // has completely exited and released all hooks, helper processes, and named kernel objects.
  if (opts.waitPid != 0) {
    hkd::UniqueHandle prevProc(OpenProcess(SYNCHRONIZE, FALSE, opts.waitPid));
    if (prevProc) {
      WaitForSingleObject(prevProc.get(), 15000);
    }
  }

  hkd::SecurityAttributesGuard mutexSec;
  mutexSec.initCrossIntegrity();

  // Acquire single-instance mutex with retry during handoff
  hkd::UniqueHandle instanceMutex;
  const int maxAttempts = (opts.elevatedRelaunch || opts.waitPid != 0) ? 40 : 1;
  bool acquired = false;
  for (int attempt = 0; attempt < maxAttempts; ++attempt) {
    SetLastError(0);
    instanceMutex.reset(CreateMutexW(mutexSec.get(), TRUE, hkd::HKD_SINGLE_INSTANCE_MUTEX));
    const DWORD err = GetLastError();
    if (instanceMutex && err != ERROR_ALREADY_EXISTS) {
      acquired = true;
      break;
    }
    instanceMutex.reset();
    if (attempt + 1 < maxAttempts) {
      Sleep(150);
    }
  }

  if (!acquired) {
    if (!opts.verify.enabled) {
      HWND existing = FindWindowW(L"HotkeyDetectivePlusMainWindow", nullptr);
      if (existing) {
        DWORD existingPid = 0;
        GetWindowThreadProcessId(existing, &existingPid);
        if (existingPid != 0) {
          AllowSetForegroundWindow(existingPid);
        }
      }

      // Signal cross-integrity wake event first so a Medium-IL launch can restore
      // and foreground an already-running Elevated (High-IL) instance across UIPI.
      hkd::UniqueHandle wakeEvent(
          OpenEventW(EVENT_MODIFY_STATE, FALSE, hkd::HKD_WAKE_EVENT_NAME));
      if (wakeEvent) {
        SetEvent(wakeEvent.get());
      } else if (existing) {
        ShowWindow(existing, SW_RESTORE);
        SetForegroundWindow(existing);
      } else {
        MessageBoxW(nullptr, L"Hotkey Detective Plus 已在运行中。", L"Hotkey Detective Plus",
                    MB_OK | MB_ICONINFORMATION);
      }
    }
    return 0;
  }

  hkd::MainWindow mainWindow(hInstance, opts.verify);
  if (!mainWindow.create(nShowCmd)) {
    return 1;
  }

  return mainWindow.runMessageLoop();
}
