// Hotkey Detective Plus - Zero-side-effect Hotkey Prober UI panel
// Licensed under GPL-3.0.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

#include "HotkeyProber.h"

namespace hkd {

class ProberView final {
 public:
  bool create(HWND parent, HINSTANCE hInstance, HFONT font, int dpi);
  void resize(int x, int y, int width, int height, int dpi);
  void setFont(HFONT font);
  void show(bool visible);

  bool handleCommand(WORD ctrlId, WORD notifyCode, HWND parent);
  LRESULT handleNotify(LPARAM lParam);
  void handleContextMenu(HWND parent, int screenX, int screenY);

  // Programmatically load and probe a specific hotkey (e.g. from Monitor context menu)
  void probeSpecific(uint32_t modifiers, uint32_t vk);

  // Run batch scan using current preset selections
  void runBatchScan();

  [[nodiscard]] HWND listHwnd() const noexcept { return listHwnd_; }

 private:
  struct KeyChoice {
    uint32_t vk;
    std::wstring label;
  };

  void populateKeyChoices();
  void runSingleProbeFromControls();
  void applySingleProbeResult(uint32_t modifiers, uint32_t vk);
  void rebuildListView();
  void updateSummaryText();
  static void copyTextToClipboard(HWND owner, const std::wstring& text);

  HWND parent_ = nullptr;
  bool visible_ = false;
  std::vector<HWND> childControls_;

  HWND chkCtrl_ = nullptr;
  HWND chkAlt_ = nullptr;
  HWND chkShift_ = nullptr;
  HWND chkWin_ = nullptr;
  HWND comboKey_ = nullptr;
  HWND btnSingle_ = nullptr;
  HWND lblSingleResult_ = nullptr;

  HWND grpAlt_ = nullptr;
  HWND grpCtrlAlt_ = nullptr;
  HWND grpCtrlShift_ = nullptr;
  HWND grpAltShift_ = nullptr;
  HWND grpWinShift_ = nullptr;
  HWND grpFunc_ = nullptr;
  HWND grpSpecial_ = nullptr;
  HWND comboFilter_ = nullptr;
  HWND btnScan_ = nullptr;
  HWND lblSummary_ = nullptr;
  HWND listHwnd_ = nullptr;

  std::vector<KeyChoice> keyChoices_;
  std::vector<ProbeResult> allResults_;
  std::vector<size_t> visibleIndices_;
};

}  // namespace hkd
