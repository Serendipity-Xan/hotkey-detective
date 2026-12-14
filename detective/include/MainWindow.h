// Hotkey Detective Plus - High-DPI Main Window
// Original work: Copyright (C) 2021 Krzysztof "Itachi" Bąk (ITachiLab/hotkey-detective, GPL-3.0)
// Modified for Hotkey Detective Plus on 2026-12-14. Licensed under GPL-3.0.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "HookEngine.h"
#include "HotkeyTable.h"
#include "LlKeyboardMonitor.h"
#include "ProberView.h"

namespace hkd {

struct VerifyRuntimeOptions {
  bool enabled = false;
  std::wstring outputPath;
  DWORD durationMs = 5000;
  std::wstring readyEventName;
};

class MainWindow final {
 public:
  explicit MainWindow(HINSTANCE hInstance, VerifyRuntimeOptions verifyOpts = {});
  ~MainWindow();

  MainWindow(const MainWindow&) = delete;
  MainWindow& operator=(const MainWindow&) = delete;

  bool create(int nShowCmd);
  int runMessageLoop();

  [[nodiscard]] HWND hwnd() const noexcept { return hwnd_; }

 private:
  static LRESULT CALLBACK wndProcThunk(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
  LRESULT wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

  void createControls();
  void layoutControls();
  void rebuildFont(int dpi);
  void applyTitleBarTheme();
  void switchTab(bool showProber);
  void updateStatusText();
  void handleCommand(WORD id, WORD notifyCode);
  bool handleDirectKeyDown(UINT msg, WPARAM wParam, LPARAM lParam);
  bool isFocusInTextInput() const;
  void onHookEventFromWorker(const HkdEventRecord& ev);
  void drainIncomingHookEvents();
  void appendRowAndRecord(MonitorRow row);
  void exportCsvDialog();
  void showAboutDialog();
  void bringToFront();
  void performShutdown(bool interactiveDialog);
  void writeVerifyReport(const UnloadProgress& beforeUnload, const UnloadProgress& afterUnload) const;

  static std::wstring currentTimeText();

  HINSTANCE hInstance_ = nullptr;
  HWND hwnd_ = nullptr;
  HICON appIcon_ = nullptr;
  HFONT uiFont_ = nullptr;
  HFONT uiFontBold_ = nullptr;
  int dpi_ = 96;
  bool isElevated_ = false;
  bool paused_ = false;
  bool topmost_ = false;
  bool proberActive_ = false;
  bool engineDegraded_ = false;
  bool shutdownDone_ = false;
  bool relaunchingElevated_ = false;

  // Top bar controls
  HWND btnTabMonitor_ = nullptr;
  HWND btnTabProber_ = nullptr;
  HWND btnPause_ = nullptr;
  HWND btnClear_ = nullptr;
  HWND btnRehook_ = nullptr;
  HWND chkTopmost_ = nullptr;
  HWND lblPriv_ = nullptr;
  HWND btnElevate_ = nullptr;
  HWND btnAbout_ = nullptr;

  // Second bar (Monitor view)
  HWND lblFilter_ = nullptr;
  HWND editFilter_ = nullptr;
  HWND btnClearFilter_ = nullptr;
  HWND btnExportCsv_ = nullptr;
  HWND lblEngine_ = nullptr;

  HWND statusBar_ = nullptr;

  HotkeyTable table_;
  ProberView proberView_;
  HookEngine engine_;
  LlKeyboardMonitor llMonitor_;
  SecurityAttributesGuard wakeSecAttr_;
  UniqueHandle wakeEvent_;

  std::mutex incomingMutex_;
  std::vector<HkdEventRecord> incomingEvents_;

  struct RecentDedup {
    ULONGLONG tickMs = 0;
    DWORD pid = 0;
    uint32_t modifiers = 0;
    uint32_t vk = 0;
    TriggerMechanism mechanism = TriggerMechanism::Unknown;
  };
  RecentDedup lastHookRow_{};

  VerifyRuntimeOptions verifyOpts_;
  std::vector<MonitorRow> verifyCapturedRows_;
  bool verifyInitialProbed_ = false;
};

}  // namespace hkd
