// Hotkey Detective Plus - Zero-side-effect Hotkey Prober UI panel implementation
// Licensed under GPL-3.0.

#include "ProberView.h"

#include <commctrl.h>

#include <algorithm>

#include "KeyUtils.h"
#include "resource.h"

namespace hkd {

namespace {

int s(int px, int dpi) {
  return MulDiv(px, dpi, 96);
}

bool isChecked(HWND chk) {
  return chk && SendMessageW(chk, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

void setChecked(HWND chk, bool checked) {
  if (chk) {
    SendMessageW(chk, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
  }
}

}  // namespace

bool ProberView::create(HWND parent, HINSTANCE hInstance, HFONT font, int dpi) {
  parent_ = parent;

  auto addCtrl = [&](HWND h) {
    if (h) {
      childControls_.push_back(h);
      if (font) {
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
      }
    }
    return h;
  };

  // Row 1: Single hotkey probe controls
  chkCtrl_ = addCtrl(CreateWindowExW(
      0, L"BUTTON", L"Ctrl", WS_CHILD | BS_AUTOCHECKBOX | WS_TABSTOP,
      0, 0, 50, 22, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_CHK_CTRL)), hInstance, nullptr));
  chkAlt_ = addCtrl(CreateWindowExW(
      0, L"BUTTON", L"Alt", WS_CHILD | BS_AUTOCHECKBOX | WS_TABSTOP,
      0, 0, 48, 22, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_CHK_ALT)), hInstance, nullptr));
  chkShift_ = addCtrl(CreateWindowExW(
      0, L"BUTTON", L"Shift", WS_CHILD | BS_AUTOCHECKBOX | WS_TABSTOP,
      0, 0, 56, 22, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_CHK_SHIFT)), hInstance, nullptr));
  chkWin_ = addCtrl(CreateWindowExW(
      0, L"BUTTON", L"Win", WS_CHILD | BS_AUTOCHECKBOX | WS_TABSTOP,
      0, 0, 50, 22, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_CHK_WIN)), hInstance, nullptr));

  comboKey_ = addCtrl(CreateWindowExW(
      0, L"COMBOBOX", L"", WS_CHILD | WS_VSCROLL | CBS_DROPDOWNLIST | WS_TABSTOP,
      0, 0, 110, 260, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_COMBO_KEY)), hInstance, nullptr));
  btnSingle_ = addCtrl(CreateWindowExW(
      0, L"BUTTON", L"探测单个热键", WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP,
      0, 0, 108, 26, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_BTN_SINGLE)), hInstance, nullptr));
  lblSingleResult_ = addCtrl(CreateWindowExW(
      0, L"STATIC", L"选择组合键点击“探测单个热键”（零副作用，不触发目标软件，若被占将自动推荐空闲组合）",
      WS_CHILD | SS_LEFT | SS_ENDELLIPSIS,
      0, 0, 400, 22, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_STATIC_SINGLE_RES)), hInstance, nullptr));

  // Row 2: Batch preset checkboxes + filter + scan button
  grpAlt_ = addCtrl(CreateWindowExW(
      0, L"BUTTON", L"Alt+A~Z", WS_CHILD | BS_AUTOCHECKBOX | WS_TABSTOP,
      0, 0, 74, 22, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_GRP_ALT)), hInstance, nullptr));
  grpCtrlAlt_ = addCtrl(CreateWindowExW(
      0, L"BUTTON", L"Ctrl+Alt+A~Z", WS_CHILD | BS_AUTOCHECKBOX | WS_TABSTOP,
      0, 0, 100, 22, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_GRP_CTRL_ALT)), hInstance, nullptr));
  grpCtrlShift_ = addCtrl(CreateWindowExW(
      0, L"BUTTON", L"Ctrl+Shift+A~Z", WS_CHILD | BS_AUTOCHECKBOX | WS_TABSTOP,
      0, 0, 110, 22, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_GRP_CTRL_SHIFT)), hInstance, nullptr));
  grpAltShift_ = addCtrl(CreateWindowExW(
      0, L"BUTTON", L"Alt+Shift+A~Z", WS_CHILD | BS_AUTOCHECKBOX | WS_TABSTOP,
      0, 0, 104, 22, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_GRP_ALT_SHIFT)), hInstance, nullptr));
  grpWinShift_ = addCtrl(CreateWindowExW(
      0, L"BUTTON", L"Win+Shift+A~Z", WS_CHILD | BS_AUTOCHECKBOX | WS_TABSTOP,
      0, 0, 110, 22, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_GRP_WIN_SHIFT)), hInstance, nullptr));
  grpFunc_ = addCtrl(CreateWindowExW(
      0, L"BUTTON", L"F1~F12 组合", WS_CHILD | BS_AUTOCHECKBOX | WS_TABSTOP,
      0, 0, 96, 22, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_GRP_FUNC)), hInstance, nullptr));
  grpSpecial_ = addCtrl(CreateWindowExW(
      0, L"BUTTON", L"特殊键", WS_CHILD | BS_AUTOCHECKBOX | WS_TABSTOP,
      0, 0, 68, 22, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_GRP_SPECIAL)), hInstance, nullptr));

  comboFilter_ = addCtrl(CreateWindowExW(
      0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP,
      0, 0, 106, 120, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_COMBO_FILTER)), hInstance, nullptr));
  btnScan_ = addCtrl(CreateWindowExW(
      0, L"BUTTON", L"批量空闲扫描", WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP,
      0, 0, 104, 26, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_BTN_SCAN)), hInstance, nullptr));
  lblSummary_ = addCtrl(CreateWindowExW(
      0, L"STATIC", L"点击“批量空闲扫描”检测常见全局热键占用情况（仅探测系统 RegisterHotKey 表，零副作用）",
      WS_CHILD | SS_LEFT | SS_ENDELLIPSIS,
      0, 0, 500, 20, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_STATIC_SUMMARY)), hInstance, nullptr));

  // Result ListView
  listHwnd_ = addCtrl(CreateWindowExW(
      WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
      WS_CHILD | WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL,
      0, 0, 100, 100, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PRB_LIST)), hInstance, nullptr));

  if (!listHwnd_) {
    return false;
  }

  ListView_SetExtendedListViewStyle(
      listHwnd_, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);

  LVCOLUMNW col{};
  col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT | LVCF_SUBITEM;

  col.iSubItem = 0; col.fmt = LVCFMT_LEFT; col.cx = s(170, dpi); col.pszText = const_cast<LPWSTR>(L"热键组合");
  ListView_InsertColumn(listHwnd_, 0, &col);
  col.iSubItem = 1; col.fmt = LVCFMT_CENTER; col.cx = s(86, dpi); col.pszText = const_cast<LPWSTR>(L"占用状态");
  ListView_InsertColumn(listHwnd_, 1, &col);
  col.iSubItem = 2; col.fmt = LVCFMT_LEFT; col.cx = s(520, dpi); col.pszText = const_cast<LPWSTR>(L"探测说明");
  ListView_InsertColumn(listHwnd_, 2, &col);

  // Default selections
  setChecked(chkAlt_, true);
  setChecked(grpAlt_, true);
  setChecked(grpCtrlAlt_, true);
  setChecked(grpCtrlShift_, true);
  setChecked(grpFunc_, true);
  setChecked(grpSpecial_, true);

  SendMessageW(comboFilter_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"全部状态"));
  SendMessageW(comboFilter_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"仅看已占用"));
  SendMessageW(comboFilter_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"仅看空闲"));
  SendMessageW(comboFilter_, CB_SETCURSEL, 0, 0);

  populateKeyChoices();
  show(false);
  return true;
}

void ProberView::populateKeyChoices() {
  keyChoices_.clear();
  SendMessageW(comboKey_, CB_RESETCONTENT, 0, 0);

  for (uint32_t vk = 'A'; vk <= 'Z'; ++vk) {
    keyChoices_.push_back({vk, vkToDisplayName(vk)});
  }
  for (uint32_t vk = '0'; vk <= '9'; ++vk) {
    keyChoices_.push_back({vk, vkToDisplayName(vk)});
  }
  for (uint32_t vk = VK_F1; vk <= VK_F12; ++vk) {
    keyChoices_.push_back({vk, vkToDisplayName(vk)});
  }
  constexpr uint32_t kExtras[] = {
      VK_SPACE, VK_SNAPSHOT, VK_INSERT, VK_DELETE, VK_HOME, VK_END,
      VK_PRIOR, VK_NEXT, VK_PAUSE, VK_OEM_3, VK_TAB, VK_ESCAPE,
  };
  for (uint32_t vk : kExtras) {
    keyChoices_.push_back({vk, vkToDisplayName(vk)});
  }

  for (const auto& kc : keyChoices_) {
    SendMessageW(comboKey_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(kc.label.c_str()));
  }
  SendMessageW(comboKey_, CB_SETCURSEL, 0, 0);  // Default 'A'
}

void ProberView::resize(int x, int y, int width, int height, int dpi) {
  if (!listHwnd_) return;

  const int pad = s(6, dpi);
  const int rowH = s(26, dpi);

  // Row 1: Single hotkey probe bar
  int cx = x;
  int cy = y;
  MoveWindow(chkCtrl_, cx, cy + s(2, dpi), s(46, dpi), s(22, dpi), TRUE); cx += s(48, dpi);
  MoveWindow(chkAlt_, cx, cy + s(2, dpi), s(44, dpi), s(22, dpi), TRUE); cx += s(46, dpi);
  MoveWindow(chkShift_, cx, cy + s(2, dpi), s(52, dpi), s(22, dpi), TRUE); cx += s(54, dpi);
  MoveWindow(chkWin_, cx, cy + s(2, dpi), s(48, dpi), s(22, dpi), TRUE); cx += s(52, dpi);
  MoveWindow(comboKey_, cx, cy + s(1, dpi), s(108, dpi), s(240, dpi), TRUE); cx += s(114, dpi);
  MoveWindow(btnSingle_, cx, cy, s(106, dpi), rowH, TRUE); cx += s(114, dpi);
  const int rem1 = std::max(s(120, dpi), x + width - cx);
  MoveWindow(lblSingleResult_, cx, cy + s(4, dpi), rem1, s(20, dpi), TRUE);

  // Row 2: Batch scan group checkboxes
  cy += rowH + pad;
  cx = x;
  MoveWindow(grpAlt_, cx, cy + s(2, dpi), s(74, dpi), s(22, dpi), TRUE); cx += s(78, dpi);
  MoveWindow(grpCtrlAlt_, cx, cy + s(2, dpi), s(102, dpi), s(22, dpi), TRUE); cx += s(106, dpi);
  MoveWindow(grpCtrlShift_, cx, cy + s(2, dpi), s(110, dpi), s(22, dpi), TRUE); cx += s(114, dpi);
  MoveWindow(grpAltShift_, cx, cy + s(2, dpi), s(104, dpi), s(22, dpi), TRUE); cx += s(108, dpi);
  MoveWindow(grpWinShift_, cx, cy + s(2, dpi), s(110, dpi), s(22, dpi), TRUE); cx += s(114, dpi);
  MoveWindow(grpFunc_, cx, cy + s(2, dpi), s(94, dpi), s(22, dpi), TRUE); cx += s(98, dpi);
  MoveWindow(grpSpecial_, cx, cy + s(2, dpi), s(68, dpi), s(22, dpi), TRUE);

  // Row 3: Filter + Scan button + summary
  cy += rowH + s(2, dpi);
  cx = x;
  MoveWindow(comboFilter_, cx, cy + s(1, dpi), s(106, dpi), s(140, dpi), TRUE); cx += s(114, dpi);
  MoveWindow(btnScan_, cx, cy, s(108, dpi), rowH, TRUE); cx += s(116, dpi);
  const int rem3 = std::max(s(120, dpi), x + width - cx);
  MoveWindow(lblSummary_, cx, cy + s(4, dpi), rem3, s(20, dpi), TRUE);

  // Row 4: ListView fills remaining height
  cy += rowH + pad;
  const int listH = std::max(s(100, dpi), y + height - cy);
  MoveWindow(listHwnd_, x, cy, width, listH, TRUE);

  const int col0 = ListView_GetColumnWidth(listHwnd_, 0);
  const int col1 = ListView_GetColumnWidth(listHwnd_, 1);
  const int scrollMargin = GetSystemMetrics(SM_CXVSCROLL) + s(8, dpi);
  const int col2 = std::max(s(220, dpi), width - col0 - col1 - scrollMargin);
  ListView_SetColumnWidth(listHwnd_, 2, col2);
}

void ProberView::setFont(HFONT font) {
  if (!font) return;
  for (HWND h : childControls_) {
    SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  }
}

void ProberView::show(bool visible) {
  visible_ = visible;
  const int cmd = visible ? SW_SHOW : SW_HIDE;
  for (HWND h : childControls_) {
    ShowWindow(h, cmd);
  }
}

void ProberView::probeSpecific(uint32_t modifiers, uint32_t vk) {
  setChecked(chkCtrl_, (modifiers & MOD_CONTROL) != 0);
  setChecked(chkAlt_, (modifiers & MOD_ALT) != 0);
  setChecked(chkShift_, (modifiers & MOD_SHIFT) != 0);
  setChecked(chkWin_, (modifiers & MOD_WIN) != 0);

  bool found = false;
  for (size_t i = 0; i < keyChoices_.size(); ++i) {
    if (keyChoices_[i].vk == vk) {
      SendMessageW(comboKey_, CB_SETCURSEL, static_cast<WPARAM>(i), 0);
      found = true;
      break;
    }
  }
  if (!found && vk != 0) {
    const std::wstring label = vkToDisplayName(vk);
    keyChoices_.push_back({vk, label});
    const LRESULT newIdx =
        SendMessageW(comboKey_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    if (newIdx >= 0) {
      SendMessageW(comboKey_, CB_SETCURSEL, static_cast<WPARAM>(newIdx), 0);
    }
  }
  applySingleProbeResult(modifiers, vk);
}

void ProberView::runSingleProbeFromControls() {
  uint32_t mods = 0;
  if (isChecked(chkCtrl_)) mods |= MOD_CONTROL;
  if (isChecked(chkAlt_)) mods |= MOD_ALT;
  if (isChecked(chkShift_)) mods |= MOD_SHIFT;
  if (isChecked(chkWin_)) mods |= MOD_WIN;

  const LRESULT sel = SendMessageW(comboKey_, CB_GETCURSEL, 0, 0);
  if (sel < 0 || static_cast<size_t>(sel) >= keyChoices_.size()) {
    return;
  }
  applySingleProbeResult(mods, keyChoices_[static_cast<size_t>(sel)].vk);
}

void ProberView::applySingleProbeResult(uint32_t modifiers, uint32_t vk) {
  const ProbeResult r = HotkeyProber::probeSingle(modifiers, vk);
  std::wstring text = L"[" + r.hotkeyText + L"] -> ";
  if (r.status == ProbeStatus::Free) {
    text += L"空闲（未被 RegisterHotKey 占用）";
  } else if (r.status == ProbeStatus::Occupied) {
    text += L"已被占用 (" + std::to_wstring(r.win32Error) + L")";
    const auto alts = HotkeyProber::suggestFreeAlternatives(vk, modifiers);
    if (!alts.empty()) {
      text += L" | 推荐空闲组合：";
      const size_t limit = std::min<size_t>(alts.size(), 4);
      for (size_t i = 0; i < limit; ++i) {
        if (i > 0) text += L"、";
        text += alts[i].hotkeyText;
      }
    }
  } else {
    text += r.detail;
  }
  SetWindowTextW(lblSingleResult_, text.c_str());
}

void ProberView::runBatchScan() {
  ProbeGroupOptions opt{};
  opt.altLetters = isChecked(grpAlt_);
  opt.ctrlAltLetters = isChecked(grpCtrlAlt_);
  opt.ctrlShiftLetters = isChecked(grpCtrlShift_);
  opt.altShiftLetters = isChecked(grpAltShift_);
  opt.winShiftLetters = isChecked(grpWinShift_);
  opt.functionKeys = isChecked(grpFunc_);
  opt.specialKeys = isChecked(grpSpecial_);

  const ULONGLONG t0 = GetTickCount64();
  allResults_ = HotkeyProber::scanPresets(opt);
  const ULONGLONG elapsed = GetTickCount64() - t0;

  rebuildListView();

  size_t occupied = 0;
  size_t freeCount = 0;
  for (const auto& r : allResults_) {
    if (r.status == ProbeStatus::Occupied) ++occupied;
    else if (r.status == ProbeStatus::Free) ++freeCount;
  }

  std::wstring summary = L"扫描完成（耗时 " + std::to_wstring(elapsed) + L" ms）：共 " +
                         std::to_wstring(allResults_.size()) + L" 项 | 已占用 " +
                         std::to_wstring(occupied) + L" 项 | 空闲 " +
                         std::to_wstring(freeCount) + L" 项（提示：切换到“实时监测”按下已占用热键可抓出对应进程）";
  SetWindowTextW(lblSummary_, summary.c_str());
}

void ProberView::rebuildListView() {
  if (!listHwnd_) return;
  const LRESULT filterMode = SendMessageW(comboFilter_, CB_GETCURSEL, 0, 0);

  SendMessageW(listHwnd_, WM_SETREDRAW, FALSE, 0);
  ListView_DeleteAllItems(listHwnd_);
  visibleIndices_.clear();

  for (size_t i = 0; i < allResults_.size(); ++i) {
    const auto& r = allResults_[i];
    if (filterMode == 1 && r.status != ProbeStatus::Occupied) continue;
    if (filterMode == 2 && r.status != ProbeStatus::Free) continue;

    const int visIdx = static_cast<int>(visibleIndices_.size());
    visibleIndices_.push_back(i);

    LVITEMW lvi{};
    lvi.mask = LVIF_TEXT;
    lvi.iItem = visIdx;
    lvi.iSubItem = 0;
    lvi.pszText = const_cast<LPWSTR>(r.hotkeyText.c_str());
    const int inserted = ListView_InsertItem(listHwnd_, &lvi);
    if (inserted >= 0) {
      ListView_SetItemText(
          listHwnd_, inserted, 1, const_cast<LPWSTR>(HotkeyProber::statusDisplayName(r.status)));
      ListView_SetItemText(
          listHwnd_, inserted, 2, const_cast<LPWSTR>(r.detail.c_str()));
    }
  }

  SendMessageW(listHwnd_, WM_SETREDRAW, TRUE, 0);
  InvalidateRect(listHwnd_, nullptr, TRUE);
}

bool ProberView::handleCommand(WORD ctrlId, WORD notifyCode, HWND /*parent*/) {
  if (ctrlId == IDC_PRB_BTN_SINGLE && notifyCode == BN_CLICKED) {
    runSingleProbeFromControls();
    return true;
  }
  if (ctrlId == IDC_PRB_BTN_SCAN && notifyCode == BN_CLICKED) {
    runBatchScan();
    return true;
  }
  if (ctrlId == IDC_PRB_COMBO_FILTER && notifyCode == CBN_SELCHANGE) {
    rebuildListView();
    return true;
  }
  return false;
}

LRESULT ProberView::handleNotify(LPARAM lParam) {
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
        const ProbeResult& r = allResults_[visibleIndices_[visIdx]];
        if (r.status == ProbeStatus::Occupied) {
          cd->clrText = RGB(180, 28, 28);
          cd->clrTextBk = RGB(255, 243, 243);
        } else if (r.status == ProbeStatus::Free) {
          cd->clrText = RGB(15, 118, 52);
        } else {
          cd->clrText = RGB(150, 90, 0);
        }
      }
      return CDRF_NEWFONT;
    }
  }
  return 0;
}

void ProberView::handleContextMenu(HWND parent, int screenX, int screenY) {
  if (!listHwnd_ || !visible_) return;

  POINT pt{screenX, screenY};
  if (screenX == -1 && screenY == -1) {
    pt.x = 20;
    pt.y = 20;
    ClientToScreen(listHwnd_, &pt);
  } else {
    LVHITTESTINFO hti{};
    hti.pt = pt;
    ScreenToClient(listHwnd_, &hti.pt);
    const int hit = ListView_HitTest(listHwnd_, &hti);
    if (hit >= 0) {
      ListView_SetItemState(listHwnd_, hit, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    }
  }

  const int sel = ListView_GetNextItem(listHwnd_, -1, LVNI_SELECTED);
  const ProbeResult* selected =
      (sel >= 0 && static_cast<size_t>(sel) < visibleIndices_.size())
          ? &allResults_[visibleIndices_[static_cast<size_t>(sel)]]
          : nullptr;

  HMENU menu = CreatePopupMenu();
  if (!menu) return;

  const UINT selFlags = selected ? MF_STRING : (MF_STRING | MF_GRAYED);
  AppendMenuW(menu, selFlags, IDM_PRB_COPY_HOTKEY, L"复制选中热键名(&C)");
  AppendMenuW(menu, selFlags, IDM_PRB_SUGGEST_FREE, L"推荐该主键的空闲替代组合(&S)");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, allResults_.empty() ? (MF_STRING | MF_GRAYED) : MF_STRING,
              IDM_PRB_COPY_ALL_OCCUPIED, L"复制全部已占用热键(&O)");
  AppendMenuW(menu, allResults_.empty() ? (MF_STRING | MF_GRAYED) : MF_STRING,
              IDM_PRB_COPY_ALL_FREE, L"复制全部空闲热键(&F)");

  const UINT cmd = TrackPopupMenu(
      menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, parent, nullptr);
  DestroyMenu(menu);

  if (cmd == IDM_PRB_COPY_HOTKEY && selected) {
    copyTextToClipboard(parent, selected->hotkeyText);
  } else if (cmd == IDM_PRB_SUGGEST_FREE && selected) {
    probeSpecific(selected->modifiers, selected->vk);
  } else if (cmd == IDM_PRB_COPY_ALL_OCCUPIED) {
    std::wstring buf;
    for (const auto& r : allResults_) {
      if (r.status == ProbeStatus::Occupied) {
        buf += r.hotkeyText + L"\r\n";
      }
    }
    copyTextToClipboard(parent, buf);
  } else if (cmd == IDM_PRB_COPY_ALL_FREE) {
    std::wstring buf;
    for (const auto& r : allResults_) {
      if (r.status == ProbeStatus::Free) {
        buf += r.hotkeyText + L"\r\n";
      }
    }
    copyTextToClipboard(parent, buf);
  }
}

void ProberView::copyTextToClipboard(HWND owner, const std::wstring& text) {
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

}  // namespace hkd
