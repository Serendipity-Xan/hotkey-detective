// Hotkey Detective Plus - Monitor ListView implementation
// Original work: Copyright (C) 2021 Krzysztof "Itachi" Bąk (ITachiLab/hotkey-detective, GPL-3.0)
// Modified for Hotkey Detective Plus on 2026-12-14. Licensed under GPL-3.0.

#include "HotkeyTable.h"

#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <fstream>

#include "ProcessUtils.h"
#include "resource.h"

namespace hkd {

namespace {

int scaleDpi(int px, int dpi) {
  return MulDiv(px, dpi, 96);
}

struct ColDef {
  const wchar_t* title;
  int baseWidth;
  int align;
};

constexpr ColDef kColumns[] = {
    {L"时间", 74, LVCFMT_LEFT},
    {L"热键", 142, LVCFMT_LEFT},
    {L"PID", 66, LVCFMT_RIGHT},
    {L"架构", 52, LVCFMT_CENTER},
    {L"触发机制", 196, LVCFMT_LEFT},
    {L"进程名", 140, LVCFMT_LEFT},
    {L"进程路径 / 诊断说明", 340, LVCFMT_LEFT},
};

std::string wideToUtf8(const std::wstring& ws) {
  if (ws.empty()) return {};
  const int needed = WideCharToMultiByte(
      CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
  if (needed <= 0) return {};
  std::string out(static_cast<size_t>(needed), '\0');
  WideCharToMultiByte(
      CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), needed, nullptr, nullptr);
  return out;
}

std::string csvEscape(const std::string& field) {
  bool needQuote = false;
  for (char c : field) {
    if (c == ',' || c == '"' || c == '\r' || c == '\n') {
      needQuote = true;
      break;
    }
  }
  if (!needQuote) return field;
  std::string out = "\"";
  for (char c : field) {
    if (c == '"') out += "\"\"";
    else out.push_back(c);
  }
  out.push_back('"');
  return out;
}

}  // namespace

bool HotkeyTable::create(HWND parent, HINSTANCE hInstance, HFONT font, int dpi) {
  listHwnd_ = CreateWindowExW(
      WS_EX_CLIENTEDGE,
      WC_LISTVIEWW,
      L"",
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL,
      0, 0, 100, 100,
      parent,
      reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LIST_MONITOR)),
      hInstance,
      nullptr);
  if (!listHwnd_) {
    return false;
  }

  ListView_SetExtendedListViewStyle(
      listHwnd_, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP | LVS_EX_HEADERDRAGDROP);

  if (font) {
    SendMessageW(listHwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
  }

  LVCOLUMNW col{};
  col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT | LVCF_SUBITEM;
  for (int i = 0; i < static_cast<int>(_countof(kColumns)); ++i) {
    col.iSubItem = i;
    col.fmt = kColumns[i].align;
    col.cx = scaleDpi(kColumns[i].baseWidth, dpi);
    col.pszText = const_cast<LPWSTR>(kColumns[i].title);
    ListView_InsertColumn(listHwnd_, i, &col);
  }

  return true;
}

void HotkeyTable::resize(int x, int y, int width, int height, int dpi) {
  if (!listHwnd_) return;
  MoveWindow(listHwnd_, x, y, width, height, TRUE);

  // Auto-expand the last column ("Process Path / Diagnostic") to fill remaining width cleanly
  int usedWidth = 0;
  constexpr int lastCol = static_cast<int>(_countof(kColumns)) - 1;
  for (int i = 0; i < lastCol; ++i) {
    usedWidth += ListView_GetColumnWidth(listHwnd_, i);
  }
  const int scrollMargin = GetSystemMetrics(SM_CXVSCROLL) + scaleDpi(8, dpi);
  const int remain = std::max(scaleDpi(260, dpi), width - usedWidth - scrollMargin);
  ListView_SetColumnWidth(listHwnd_, lastCol, remain);
}

void HotkeyTable::setFont(HFONT font) {
  if (listHwnd_ && font) {
    SendMessageW(listHwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  }
}

void HotkeyTable::show(bool visible) {
  if (listHwnd_) {
    ShowWindow(listHwnd_, visible ? SW_SHOW : SW_HIDE);
  }
}

bool HotkeyTable::matchesFilter(const MonitorRow& row) const {
  if (filterLower_.empty()) {
    return true;
  }
  auto contains = [&](const std::wstring& s) {
    return toLowerCopy(s).find(filterLower_) != std::wstring::npos;
  };
  return contains(row.hotkeyText) ||
         contains(row.pidText) ||
         contains(row.archText) ||
         contains(row.mechanismText) ||
         contains(row.processName) ||
         contains(row.pathOrDetail);
}

void HotkeyTable::insertVisibleItem(size_t visibleIndex, const MonitorRow& row) {
  LVITEMW lvi{};
  lvi.mask = LVIF_TEXT;
  lvi.iItem = static_cast<int>(visibleIndex);
  lvi.iSubItem = 0;
  lvi.pszText = const_cast<LPWSTR>(row.timeText.c_str());
  const int idx = ListView_InsertItem(listHwnd_, &lvi);
  if (idx < 0) return;

  ListView_SetItemText(listHwnd_, idx, 1, const_cast<LPWSTR>(row.hotkeyText.c_str()));
  ListView_SetItemText(listHwnd_, idx, 2, const_cast<LPWSTR>(row.pidText.c_str()));
  ListView_SetItemText(listHwnd_, idx, 3, const_cast<LPWSTR>(row.archText.c_str()));
  ListView_SetItemText(listHwnd_, idx, 4, const_cast<LPWSTR>(row.mechanismText.c_str()));
  ListView_SetItemText(listHwnd_, idx, 5, const_cast<LPWSTR>(row.processName.c_str()));
  ListView_SetItemText(listHwnd_, idx, 6, const_cast<LPWSTR>(row.pathOrDetail.c_str()));
}

void HotkeyTable::addRow(MonitorRow row) {
  const size_t newIndex = allRows_.size();
  allRows_.push_back(std::move(row));
  const MonitorRow& stored = allRows_.back();

  if (matchesFilter(stored)) {
    const size_t visIdx = visibleIndices_.size();
    visibleIndices_.push_back(newIndex);
    insertVisibleItem(visIdx, stored);
    ListView_EnsureVisible(listHwnd_, static_cast<int>(visIdx), FALSE);
  }
}

void HotkeyTable::clear() {
  allRows_.clear();
  visibleIndices_.clear();
  if (listHwnd_) {
    ListView_DeleteAllItems(listHwnd_);
  }
}

void HotkeyTable::setFilter(const std::wstring& query) {
  const std::wstring nextLower = toLowerCopy(query);
  if (nextLower == filterLower_) {
    return;
  }
  filterLower_ = nextLower;
  rebuildView();
}

void HotkeyTable::rebuildView() {
  if (!listHwnd_) return;
  SendMessageW(listHwnd_, WM_SETREDRAW, FALSE, 0);
  ListView_DeleteAllItems(listHwnd_);
  visibleIndices_.clear();

  for (size_t i = 0; i < allRows_.size(); ++i) {
    if (matchesFilter(allRows_[i])) {
      const size_t visIdx = visibleIndices_.size();
      visibleIndices_.push_back(i);
      insertVisibleItem(visIdx, allRows_[i]);
    }
  }

  SendMessageW(listHwnd_, WM_SETREDRAW, TRUE, 0);
  InvalidateRect(listHwnd_, nullptr, TRUE);
}

LRESULT HotkeyTable::handleNotify(LPARAM lParam) {
  const auto* hdr = reinterpret_cast<const NMHDR*>(lParam);
  if (!hdr || hdr->hwndFrom != listHwnd_) {
    return 0;
  }

  if (hdr->code == NM_CUSTOMDRAW) {
    auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(lParam);
    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) {
      return CDRF_NOTIFYITEMDRAW;
    }
    if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
      const size_t visIdx = static_cast<size_t>(cd->nmcd.dwItemSpec);
      if (visIdx < visibleIndices_.size()) {
        const MonitorRow& row = allRows_[visibleIndices_[visIdx]];
        switch (row.mechanism) {
          case TriggerMechanism::Unassigned:
            cd->clrText = RGB(110, 118, 129);
            break;
          case TriggerMechanism::HighPrivOrSystemHotkey:
            cd->clrText = RGB(166, 86, 0);
            cd->clrTextBk = RGB(255, 249, 238);
            break;
          case TriggerMechanism::SuspectedLlHookSwallow:
            cd->clrText = RGB(180, 28, 28);
            cd->clrTextBk = RGB(255, 242, 242);
            break;
          case TriggerMechanism::RegisterHotKeyThread:
          case TriggerMechanism::RegisterHotKeyHwnd:
          case TriggerMechanism::WmSetHotKey:
            cd->clrText = RGB(20, 48, 92);
            if (visIdx % 2 == 1) {
              cd->clrTextBk = RGB(247, 250, 253);
            }
            break;
          default:
            break;
        }
      }
      return CDRF_NEWFONT;
    }
  } else if (hdr->code == NM_DBLCLK) {
    // Double-clicking a row with a valid path opens file location directly
    if (const MonitorRow* row = getSelectedRow()) {
      if (row->hasRealFilePath) {
        const std::wstring arg = L"/select,\"" + row->pathOrDetail + L"\"";
        ShellExecuteW(GetParent(listHwnd_), L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
      }
    }
  }
  return 0;
}

int HotkeyTable::getSelectedVisibleIndex() const {
  if (!listHwnd_) return -1;
  return ListView_GetNextItem(listHwnd_, -1, LVNI_SELECTED);
}

const MonitorRow* HotkeyTable::getSelectedRow() const {
  const int visIdx = getSelectedVisibleIndex();
  if (visIdx < 0 || static_cast<size_t>(visIdx) >= visibleIndices_.size()) {
    return nullptr;
  }
  return &allRows_[visibleIndices_[static_cast<size_t>(visIdx)]];
}

void HotkeyTable::handleContextMenu(HWND parent, int screenX, int screenY) {
  if (!listHwnd_) return;

  POINT pt{screenX, screenY};
  if (screenX == -1 && screenY == -1) {
    // Invoked via keyboard (Menu key / Shift+F10)
    RECT rc{};
    const int sel = getSelectedVisibleIndex();
    if (sel >= 0 && ListView_GetItemRect(listHwnd_, sel, &rc, LVIR_BOUNDS)) {
      pt.x = rc.left + 16;
      pt.y = rc.bottom;
    } else {
      pt.x = 16;
      pt.y = 16;
    }
    ClientToScreen(listHwnd_, &pt);
  } else {
    // Hit-test and select clicked item if not already selected
    LVHITTESTINFO hti{};
    hti.pt = pt;
    ScreenToClient(listHwnd_, &hti.pt);
    const int hit = ListView_HitTest(listHwnd_, &hti);
    if (hit >= 0) {
      ListView_SetItemState(listHwnd_, hit, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    } else {
      const int prev = getSelectedVisibleIndex();
      if (prev >= 0) {
        ListView_SetItemState(listHwnd_, prev, 0, LVIS_SELECTED | LVIS_FOCUSED);
      }
    }
  }

  const MonitorRow* row = getSelectedRow();
  HMENU menu = CreatePopupMenu();
  if (!menu) return;

  const UINT pathFlags = (row && row->hasRealFilePath) ? MF_STRING : (MF_STRING | MF_GRAYED);
  const UINT rowFlags = row ? MF_STRING : (MF_STRING | MF_GRAYED);
  const UINT pidFlags = (row && row->pid != 0) ? MF_STRING : (MF_STRING | MF_GRAYED);
  const UINT probeFlags = (row && row->vk != 0) ? MF_STRING : (MF_STRING | MF_GRAYED);

  AppendMenuW(menu, pathFlags, IDM_CTX_OPEN_LOCATION, L"打开文件位置(&O)");
  AppendMenuW(menu, pathFlags, IDM_CTX_COPY_PATH, L"复制进程路径(&P)");
  AppendMenuW(menu, rowFlags, IDM_CTX_COPY_ROW, L"复制整行信息(&R)");
  AppendMenuW(menu, rowFlags, IDM_CTX_COPY_HOTKEY, L"复制热键名(&K)");
  AppendMenuW(menu, pidFlags, IDM_CTX_COPY_PID, L"复制 PID(&I)");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, probeFlags, IDM_CTX_PROBE_HOTKEY, L"在空闲探测器中检验此热键(&T)");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, IDM_CTX_CLEAR_ALL, L"清空列表(&C)");

  const UINT cmd = TrackPopupMenu(
      menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, parent, nullptr);
  DestroyMenu(menu);

  if (cmd != 0) {
    handleCommand(static_cast<WORD>(cmd), parent);
  }
}

bool HotkeyTable::handleCommand(WORD cmdId, HWND parent) {
  const MonitorRow* row = getSelectedRow();
  switch (cmdId) {
    case IDM_CTX_OPEN_LOCATION:
      if (row && row->hasRealFilePath) {
        const std::wstring arg = L"/select,\"" + row->pathOrDetail + L"\"";
        ShellExecuteW(parent, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
      }
      return true;
    case IDM_CTX_COPY_PATH:
      if (row && row->hasRealFilePath) {
        copyTextToClipboard(parent, row->pathOrDetail);
      }
      return true;
    case IDM_CTX_COPY_ROW:
      if (row) {
        copyTextToClipboard(parent, formatRowAsTsv(*row));
      }
      return true;
    case IDM_CTX_COPY_HOTKEY:
      if (row) {
        copyTextToClipboard(parent, row->hotkeyText);
      }
      return true;
    case IDM_CTX_COPY_PID:
      if (row && row->pid != 0) {
        copyTextToClipboard(parent, row->pidText);
      }
      return true;
    case IDM_CTX_PROBE_HOTKEY:
      if (row && row->vk != 0 && onProbeRequest_) {
        onProbeRequest_(row->modifiers, row->vk);
      }
      return true;
    case IDM_CTX_CLEAR_ALL:
      clear();
      return true;
    default:
      return false;
  }
}

void HotkeyTable::copyTextToClipboard(HWND owner, const std::wstring& text) {
  if (!OpenClipboard(owner)) return;
  EmptyClipboard();
  const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
  HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
  if (hMem) {
    void* ptr = GlobalLock(hMem);
    if (ptr) {
      memcpy(ptr, text.c_str(), bytes);
      GlobalUnlock(hMem);
      if (!SetClipboardData(CF_UNICODETEXT, hMem)) {
        GlobalFree(hMem);
      }
    } else {
      GlobalFree(hMem);
    }
  }
  CloseClipboard();
}

std::wstring HotkeyTable::formatRowAsTsv(const MonitorRow& row) {
  return row.timeText + L"\t" + row.hotkeyText + L"\t" + row.pidText + L"\t" +
         row.archText + L"\t" + row.mechanismText + L"\t" + row.processName + L"\t" +
         row.pathOrDetail;
}

bool HotkeyTable::exportCsvToFile(const std::wstring& filePath) const {
  std::ofstream ofs(filePath, std::ios::binary | std::ios::trunc);
  if (!ofs.is_open()) {
    return false;
  }
  // UTF-8 BOM so Excel opens Chinese columns cleanly
  const unsigned char bom[3] = {0xEF, 0xBB, 0xBF};
  ofs.write(reinterpret_cast<const char*>(bom), 3);

  ofs << "Time,Hotkey,PID,Arch,Mechanism,ProcessName,PathOrDetail\r\n";
  for (size_t idx : visibleIndices_) {
    const MonitorRow& r = allRows_[idx];
    ofs << csvEscape(wideToUtf8(r.timeText)) << ","
        << csvEscape(wideToUtf8(r.hotkeyText)) << ","
        << csvEscape(wideToUtf8(r.pidText)) << ","
        << csvEscape(wideToUtf8(r.archText)) << ","
        << csvEscape(wideToUtf8(r.mechanismText)) << ","
        << csvEscape(wideToUtf8(r.processName)) << ","
        << csvEscape(wideToUtf8(r.pathOrDetail)) << "\r\n";
  }
  return ofs.good();
}

}  // namespace hkd
