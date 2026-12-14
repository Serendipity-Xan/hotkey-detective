// Hotkey Detective Plus - Safe Shutdown & Unload Progress Dialog implementation
// Licensed under GPL-3.0.

#include "CloseDialog.h"

#include <commctrl.h>

#include <string>

#include "resource.h"

namespace hkd {

namespace {

constexpr UINT kPollIntervalMs = 200;
constexpr int kMaxSteps = 12;  // Up to ~2.4 seconds graceful wake-up

struct CloseDialogState {
  HookEngine* engine = nullptr;
  int step = 0;
};

INT_PTR CALLBACK closeDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  auto* state = reinterpret_cast<CloseDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

  switch (msg) {
    case WM_INITDIALOG: {
      state = reinterpret_cast<CloseDialogState*>(lParam);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));

      const HWND bar = GetDlgItem(hwnd, IDC_CLOSE_PROGRESS);
      SendMessageW(bar, PBM_SETRANGE, 0, MAKELPARAM(0, kMaxSteps));
      SendMessageW(bar, PBM_SETPOS, 0, 0);

      SetTimer(hwnd, IDT_CLOSE_TIMER, kPollIntervalMs, nullptr);
      // Immediately perform the first gentle wake-up tick
      PostMessageW(hwnd, WM_TIMER, IDT_CLOSE_TIMER, 0);
      return TRUE;
    }

    case WM_TIMER:
      if (wParam == IDT_CLOSE_TIMER && state && state->engine) {
        ++state->step;
        const bool doDeepScan = (state->step == 2 || state->step == 6);
        const UnloadProgress prog = state->engine->pumpUnloadWakeup(doDeepScan);
        const LONG totalRemaining = prog.injectCount64 + prog.injectCount32;

        const HWND bar = GetDlgItem(hwnd, IDC_CLOSE_PROGRESS);
        SendMessageW(bar, PBM_SETPOS, static_cast<WPARAM>(state->step), 0);

        std::wstring statusText = L"剩余已注入进程：x64 = " + std::to_wstring(prog.injectCount64) +
                                  L"，x86 = " + std::to_wstring(prog.injectCount32);
        if (totalRemaining == 0) {
          statusText = L"所有目标进程已释放钩子 DLL，正在完成清理...";
        }
        SetDlgItemTextW(hwnd, IDC_CLOSE_STATUS, statusText.c_str());

        if (totalRemaining == 0 || state->step >= kMaxSteps) {
          KillTimer(hwnd, IDT_CLOSE_TIMER);
          EndDialog(hwnd, 0);
        }
        return TRUE;
      }
      break;

    case WM_COMMAND:
      if (LOWORD(wParam) == IDC_BTN_SKIP_CLOSE || LOWORD(wParam) == IDCANCEL) {
        KillTimer(hwnd, IDT_CLOSE_TIMER);
        EndDialog(hwnd, 1);
        return TRUE;
      }
      break;

    default:
      break;
  }
  return FALSE;
}

}  // namespace

void CloseDialog::showAndUnload(HINSTANCE hInstance, HWND owner, HookEngine& engine) {
  CloseDialogState state{};
  state.engine = &engine;
  state.step = 0;

  DialogBoxParamW(
      hInstance,
      MAKEINTRESOURCEW(IDD_ON_CLOSE),
      owner,
      closeDlgProc,
      reinterpret_cast<LPARAM>(&state));
}

}  // namespace hkd
