// Hotkey Detective Plus - 7-column filterable monitor ListView with context menu
// Original work: Copyright (C) 2021 Krzysztof "Itachi" Bąk (ITachiLab/hotkey-detective, GPL-3.0)
// Modified for Hotkey Detective Plus on 2026-12-14. Licensed under GPL-3.0.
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

struct MonitorRow {
  std::wstring timeText;
  std::wstring hotkeyText;
  uint32_t modifiers = 0;
  uint32_t vk = 0;
  DWORD pid = 0;
  std::wstring pidText;
  ProcessArch arch = ProcessArch::Unknown;
  std::wstring archText;
  TriggerMechanism mechanism = TriggerMechanism::Unknown;
  std::wstring mechanismText;
  std::wstring processName;
  std::wstring pathOrDetail;
  bool hasRealFilePath = false;
};

class HotkeyTable final {
 public:
  using ProbeRequestCallback = std::function<void(uint32_t modifiers, uint32_t vk)>;

  bool create(HWND parent, HINSTANCE hInstance, HFONT font, int dpi);
  void resize(int x, int y, int width, int height, int dpi);
  void setFont(HFONT font);
  void show(bool visible);

  void addRow(MonitorRow row);
  void clear();
  void setFilter(const std::wstring& query);

  void setProbeRequestCallback(ProbeRequestCallback cb) { onProbeRequest_ = std::move(cb); }

  LRESULT handleNotify(LPARAM lParam);
  void handleContextMenu(HWND parent, int screenX, int screenY);
  bool handleCommand(WORD cmdId, HWND parent);

  bool exportCsvToFile(const std::wstring& filePath) const;

  [[nodiscard]] HWND hwnd() const noexcept { return listHwnd_; }
  [[nodiscard]] bool hasSelection() const noexcept { return getSelectedRow() != nullptr; }
  [[nodiscard]] size_t totalCount() const noexcept { return allRows_.size(); }
  [[nodiscard]] size_t visibleCount() const noexcept { return visibleIndices_.size(); }

 private:
  bool matchesFilter(const MonitorRow& row) const;
  void rebuildView();
  void insertVisibleItem(size_t visibleIndex, const MonitorRow& row);
  int getSelectedVisibleIndex() const;
  const MonitorRow* getSelectedRow() const;
  static void copyTextToClipboard(HWND owner, const std::wstring& text);
  static std::wstring formatRowAsTsv(const MonitorRow& row);

  HWND listHwnd_ = nullptr;
  std::vector<MonitorRow> allRows_;
  std::vector<size_t> visibleIndices_;
  std::wstring filterLower_;
  ProbeRequestCallback onProbeRequest_;
};

}  // namespace hkd
