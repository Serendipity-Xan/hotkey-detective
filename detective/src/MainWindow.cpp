// Hotkey Detective Plus - High-DPI Main Window implementation
// Original work: Copyright (C) 2021 Krzysztof "Itachi" Bąk (ITachiLab/hotkey-detective, GPL-3.0)
// Modified for Hotkey Detective Plus on 2026-12-14. Licensed under GPL-3.0.

#include "MainWindow.h"

#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdio>
#include <fstream>

#include "CloseDialog.h"
#include "HotkeyProber.h"
#include "KeyUtils.h"
#include "ProcessUtils.h"
#include "SecurityUtils.h"
#include "resource.h"

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

#ifndef BCM_SETSHIELD
#define BCM_SETSHIELD 0x160C
#endif

namespace hkd {

namespace {

constexpr wchar_t kWindowClassName[] = L"HotkeyDetectivePlusMainWindow";
constexpr wchar_t kAppTitle[] = L"Hotkey Detective Plus";
constexpr UINT_PTR kVerifyFinishTimerId = 1199;

int s(int px, int dpi) {
  return MulDiv(px, dpi, 96);
}

bool systemUsesDarkMode() {
  DWORD value = 1;
  DWORD size = sizeof(value);
  const LSTATUS st = RegGetValueW(
      HKEY_CURRENT_USER,
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
      L"AppsUseLightTheme",
      RRF_RT_REG_DWORD,
      nullptr,
      &value,
      &size);
  return (st == ERROR_SUCCESS && value == 0);
}

int queryWindowDpi(HWND hwnd) {
  using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
  static const auto pGetDpiForWindow = reinterpret_cast<GetDpiForWindowFn>(
      GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
  if (pGetDpiForWindow && hwnd) {
    const UINT dpi = pGetDpiForWindow(hwnd);
    if (dpi >= 72) return static_cast<int>(dpi);
  }
  HDC hdc = GetDC(hwnd);
  const int dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSX) : 96;
  if (hdc) ReleaseDC(hwnd, hdc);
  return dpi;
}

std::string wideToUtf8Simple(const std::wstring& ws) {
  if (ws.empty()) return {};
  const int n = WideCharToMultiByte(
      CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
  if (n <= 0) return {};
  std::string out(static_cast<size_t>(n), '\0');
  WideCharToMultiByte(
      CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), n, nullptr, nullptr);
  return out;
}

}  // namespace

MainWindow::MainWindow(HINSTANCE hInstance, VerifyRuntimeOptions verifyOpts)
    : hInstance_(hInstance),
      isElevated_(isCurrentProcessElevated()),
      verifyOpts_(std::move(verifyOpts)) {}

MainWindow::~MainWindow() {
  if (!shutdownDone_) {
    performShutdown(false);
  }
  if (uiFont_) DeleteObject(uiFont_);
  if (uiFontBold_) DeleteObject(uiFontBold_);
  if (appIcon_) DestroyIcon(appIcon_);
}

std::wstring MainWindow::currentTimeText() {
  SYSTEMTIME st{};
  GetLocalTime(&st);
  wchar_t buf[16] = {};
  swprintf_s(buf, L"%02u:%02u:%02u", st.wHour, st.wMinute, st.wSecond);
  return buf;
}

bool MainWindow::create(int nShowCmd) {
  INITCOMMONCONTROLSEX icex{};
  icex.dwSize = sizeof(icex);
  icex.dwICC = ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES | ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES;
  InitCommonControlsEx(&icex);

  appIcon_ = LoadIconW(hInstance_, MAKEINTRESOURCEW(IDI_MAIN));

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = wndProcThunk;
  wc.hInstance = hInstance_;
  wc.hIcon = appIcon_;
  wc.hIconSm = appIcon_;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
  wc.lpszClassName = kWindowClassName;
  RegisterClassExW(&wc);

  std::wstring title = kAppTitle;
  if (isElevated_) {
    title += L" [管理员]";
  }

  hwnd_ = CreateWindowExW(
      0,
      kWindowClassName,
      title.c_str(),
      WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
      CW_USEDEFAULT,
      CW_USEDEFAULT,
      1100,
      620,
      nullptr,
      nullptr,
      hInstance_,
      this);

  if (!hwnd_) {
    return false;
  }

  dpi_ = queryWindowDpi(hwnd_);
  rebuildFont(dpi_);

  // Scale initial window size according to actual monitor DPI
  RECT rc{0, 0, s(1080, dpi_), s(610, dpi_)};
  AdjustWindowRectEx(&rc, GetWindowLongW(hwnd_, GWL_STYLE), FALSE, GetWindowLongW(hwnd_, GWL_EXSTYLE));
  SetWindowPos(hwnd_, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top,
               SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);

  createControls();
  applyTitleBarTheme();
  layoutControls();

  if (HMENU sysMenu = GetSystemMenu(hwnd_, FALSE)) {
    AppendMenuW(sysMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(sysMenu, MF_STRING, IDM_SYS_ABOUT, L"关于 Hotkey Detective Plus (&A)...");
  }

  wakeSecAttr_.initCrossIntegrity();
  wakeEvent_.reset(CreateEventW(wakeSecAttr_.get(), FALSE, FALSE, HKD_WAKE_EVENT_NAME));
  if (wakeEvent_) {
    ResetEvent(wakeEvent_.get());
  }

  std::wstring engineErr;
  engineDegraded_ = !engine_.start(
      [this](const HkdEventRecord& ev) { onHookEventFromWorker(ev); }, engineErr);

  llMonitor_.install(hwnd_, [this](uint32_t mods, uint32_t vk) {
    engine_.recordLastLlKey(mods, vk);
  });

  SetTimer(hwnd_, IDT_CORRELATE_TIMER, 60, nullptr);
  SetTimer(hwnd_, IDT_STATUS_TIMER, 1000, nullptr);

  if (verifyOpts_.enabled) {
    SetTimer(hwnd_, kVerifyFinishTimerId, verifyOpts_.durationMs, nullptr);
  }

  updateStatusText();
  ShowWindow(hwnd_, nShowCmd);
  UpdateWindow(hwnd_);

  if (verifyOpts_.enabled && !verifyOpts_.readyEventName.empty()) {
    UniqueHandle ev(OpenEventW(EVENT_MODIFY_STATE, FALSE, verifyOpts_.readyEventName.c_str()));
    if (ev) {
      SetEvent(ev.get());
    }
  }

  if (engineDegraded_ && !verifyOpts_.enabled) {
    std::wstring msg = engineErr +
        L"\n\n程序已以降级模式启动：仍可使用“空闲探测”和低级键盘钩子 (WH_KEYBOARD_LL) 吞键提示，"
        L"您也可随时点击“重挂钩子”重试全局消息钩子。";
    if (engineErr.find(L"126") != std::wstring::npos) {
      msg += L"\n\n提示：错误码 126 通常意味着当前 Windows 登录会话的全局钩子表（32 槽位）已被占满，注销或重启系统后可恢复。";
    }
    MessageBoxW(hwnd_, msg.c_str(), kAppTitle, MB_OK | MB_ICONWARNING);
  }

  return true;
}

void MainWindow::rebuildFont(int dpi) {
  if (uiFont_) {
    DeleteObject(uiFont_);
    uiFont_ = nullptr;
  }
  if (uiFontBold_) {
    DeleteObject(uiFontBold_);
    uiFontBold_ = nullptr;
  }

  const int height = -MulDiv(9, dpi, 72);
  uiFont_ = CreateFontW(
      height, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
      CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
  uiFontBold_ = CreateFontW(
      height, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
      CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
}

void MainWindow::applyTitleBarTheme() {
  if (!hwnd_) return;
  const BOOL dark = systemUsesDarkMode() ? TRUE : FALSE;
  DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
}

void MainWindow::createControls() {
  auto makeCtrl = [&](DWORD exStyle, const wchar_t* cls, const wchar_t* text, DWORD style, int id, bool bold = false) {
    HWND h = CreateWindowExW(
        exStyle, cls, text, WS_CHILD | WS_VISIBLE | style,
        0, 0, 80, 26, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInstance_, nullptr);
    if (h) {
      SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(bold ? uiFontBold_ : uiFont_), FALSE);
    }
    return h;
  };

  // Row 1: Tabs & primary actions
  btnTabMonitor_ = makeCtrl(0, L"BUTTON", L"● 实时监测", BS_PUSHBUTTON | WS_TABSTOP, IDC_BTN_TAB_MONITOR, true);
  btnTabProber_ = makeCtrl(0, L"BUTTON", L"空闲探测", BS_PUSHBUTTON | WS_TABSTOP, IDC_BTN_TAB_PROBER);
  btnPause_ = makeCtrl(0, L"BUTTON", L"暂停监测", BS_PUSHBUTTON | WS_TABSTOP, IDC_BTN_PAUSE);
  btnClear_ = makeCtrl(0, L"BUTTON", L"清空列表", BS_PUSHBUTTON | WS_TABSTOP, IDC_BTN_CLEAR);
  btnRehook_ = makeCtrl(0, L"BUTTON", L"重挂钩子", BS_PUSHBUTTON | WS_TABSTOP, IDC_BTN_REHOOK);
  chkTopmost_ = makeCtrl(0, L"BUTTON", L"窗口置顶", BS_AUTOCHECKBOX | WS_TABSTOP, IDC_CHK_TOPMOST);

  const wchar_t* privLabel = isElevated_ ? L"权限：管理员 (已提权)" : L"权限：普通用户";
  lblPriv_ = makeCtrl(0, L"STATIC", privLabel, SS_RIGHT | SS_CENTERIMAGE, IDC_STATIC_PRIV);

  if (!isElevated_) {
    btnElevate_ = makeCtrl(0, L"BUTTON", L"以管理员重启", BS_PUSHBUTTON | WS_TABSTOP, IDC_BTN_ELEVATE);
    SendMessageW(btnElevate_, BCM_SETSHIELD, 0, TRUE);
  }
  btnAbout_ = makeCtrl(0, L"BUTTON", L"关于", BS_PUSHBUTTON | WS_TABSTOP, IDC_BTN_ABOUT);

  // Row 2: Filter & export (Monitor tab)
  lblFilter_ = makeCtrl(0, L"STATIC", L"过滤：", SS_LEFT | SS_CENTERIMAGE, IDC_STATIC_FILTER);
  editFilter_ = makeCtrl(WS_EX_CLIENTEDGE, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, IDC_EDIT_FILTER);
  SendMessageW(editFilter_, EM_SETCUEBANNER, TRUE,
               reinterpret_cast<LPARAM>(L"输入热键、进程名、PID、架构、路径或机制快速筛选..."));
  btnClearFilter_ = makeCtrl(0, L"BUTTON", L"清除", BS_PUSHBUTTON | WS_TABSTOP, IDC_BTN_CLEAR_FILTER);
  btnExportCsv_ = makeCtrl(0, L"BUTTON", L"导出 CSV", BS_PUSHBUTTON | WS_TABSTOP, IDC_BTN_EXPORT_CSV);
  lblEngine_ = makeCtrl(0, L"STATIC", L"", SS_RIGHT | SS_CENTERIMAGE | SS_ENDELLIPSIS, IDC_STATIC_ENGINE);

  // Tables / Panels
  table_.create(hwnd_, hInstance_, uiFont_, dpi_);
  table_.setProbeRequestCallback([this](uint32_t mods, uint32_t vk) {
    switchTab(true);
    proberView_.probeSpecific(mods, vk);
  });

  proberView_.create(hwnd_, hInstance_, uiFont_, dpi_);

  // Bottom Status Bar
  statusBar_ = CreateWindowExW(
      0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
      0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATUSBAR)), hInstance_, nullptr);
  if (statusBar_) {
    SendMessageW(statusBar_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), FALSE);
  }
}

void MainWindow::layoutControls() {
  if (!hwnd_) return;

  RECT rc{};
  GetClientRect(hwnd_, &rc);
  const int W = rc.right - rc.left;
  const int H = rc.bottom - rc.top;

  SendMessageW(statusBar_, WM_SIZE, 0, 0);
  RECT sbRc{};
  GetWindowRect(statusBar_, &sbRc);
  const int sbH = sbRc.bottom - sbRc.top;

  int parts[2] = {std::max(s(320, dpi_), W - s(330, dpi_)), -1};
  SendMessageW(statusBar_, SB_SETPARTS, 2, reinterpret_cast<LPARAM>(parts));

  const int margin = s(8, dpi_);
  const int gap = s(6, dpi_);
  const int rowH = s(27, dpi_);

  // Row 1
  int x = margin;
  int y = margin;
  MoveWindow(btnTabMonitor_, x, y, s(98, dpi_), rowH, TRUE); x += s(98, dpi_) + gap;
  MoveWindow(btnTabProber_, x, y, s(98, dpi_), rowH, TRUE); x += s(98, dpi_) + gap * 2;
  MoveWindow(btnPause_, x, y, s(82, dpi_), rowH, TRUE); x += s(82, dpi_) + gap;
  MoveWindow(btnClear_, x, y, s(76, dpi_), rowH, TRUE); x += s(76, dpi_) + gap;
  MoveWindow(btnRehook_, x, y, s(76, dpi_), rowH, TRUE); x += s(76, dpi_) + gap;
  MoveWindow(chkTopmost_, x, y + s(2, dpi_), s(80, dpi_), s(23, dpi_), TRUE);
  const int leftEnd = x + s(80, dpi_) + gap;

  // Right aligned privilege & about section (clamped so it never overlaps left controls)
  int rightX = W - margin;
  if (btnAbout_) {
    const int aboutW = s(48, dpi_);
    rightX -= aboutW;
    MoveWindow(btnAbout_, rightX, y, aboutW, rowH, TRUE);
    rightX -= gap;
  }
  if (btnElevate_) {
    const int elevW = s(132, dpi_);
    rightX -= elevW;
    MoveWindow(btnElevate_, rightX, y, elevW, rowH, TRUE);
    rightX -= gap;
  }
  const int privW = std::max(0, std::min(s(146, dpi_), rightX - leftEnd));
  MoveWindow(lblPriv_, rightX - privW, y + s(2, dpi_), privW, s(23, dpi_), TRUE);

  // Content area below Row 1
  y += rowH + gap;
  const int contentW = std::max(s(200, dpi_), W - margin * 2);

  if (!proberActive_) {
    // Row 2: Filter bar
    int fx = margin;
    MoveWindow(lblFilter_, fx, y + s(2, dpi_), s(42, dpi_), s(23, dpi_), TRUE); fx += s(44, dpi_);
    const int editW = std::clamp(W - s(560, dpi_), s(180, dpi_), s(380, dpi_));
    MoveWindow(editFilter_, fx, y + s(1, dpi_), editW, s(24, dpi_), TRUE); fx += editW + gap;
    MoveWindow(btnClearFilter_, fx, y, s(54, dpi_), rowH, TRUE); fx += s(54, dpi_) + gap;
    MoveWindow(btnExportCsv_, fx, y, s(78, dpi_), rowH, TRUE); fx += s(78, dpi_) + gap;

    const int engW = std::max(s(120, dpi_), W - margin - fx);
    MoveWindow(lblEngine_, fx, y + s(2, dpi_), engW, s(23, dpi_), TRUE);

    const int tableTop = y + rowH + gap;
    const int tableH = std::max(s(120, dpi_), H - sbH - tableTop - margin);
    table_.resize(margin, tableTop, contentW, tableH, dpi_);
  } else {
    const int panelH = std::max(s(160, dpi_), H - sbH - y - margin);
    proberView_.resize(margin, y, contentW, panelH, dpi_);
  }
}

void MainWindow::switchTab(bool showProber) {
  proberActive_ = showProber;

  SetWindowTextW(btnTabMonitor_, showProber ? L"实时监测" : L"● 实时监测");
  SetWindowTextW(btnTabProber_, showProber ? L"● 空闲探测" : L"空闲探测");
  SendMessageW(btnTabMonitor_, WM_SETFONT, reinterpret_cast<WPARAM>(showProber ? uiFont_ : uiFontBold_), TRUE);
  SendMessageW(btnTabProber_, WM_SETFONT, reinterpret_cast<WPARAM>(showProber ? uiFontBold_ : uiFont_), TRUE);

  const int monCmd = showProber ? SW_HIDE : SW_SHOW;
  ShowWindow(lblFilter_, monCmd);
  ShowWindow(editFilter_, monCmd);
  ShowWindow(btnClearFilter_, monCmd);
  ShowWindow(btnExportCsv_, monCmd);
  ShowWindow(lblEngine_, monCmd);

  table_.show(!showProber);
  proberView_.show(showProber);
  layoutControls();

  if (showProber && !verifyInitialProbed_) {
    verifyInitialProbed_ = true;
    proberView_.runBatchScan();
  }
}

void MainWindow::updateStatusText() {
  const EngineStatus st = engine_.status();

  std::wstring engineSummary = L"x64: ";
  engineSummary += st.x64Ready ? (L"已注入 " + std::to_wstring(st.injectCount64))
                               : (engineDegraded_ ? L"降级(未挂钩)" : L"异常");
  engineSummary += L" | x86: ";
  engineSummary += st.x86Ready ? (L"已注入 " + std::to_wstring(st.injectCount32))
                               : (st.x86Detail.empty() ? L"未启动" : st.x86Detail);
  engineSummary += L" | LL-Hook: ";
  engineSummary += llMonitor_.isInstalled() ? L"运行中" : L"未就绪";
  if (st.paused) {
    engineSummary += L" [已暂停]";
  }
  SetWindowTextW(lblEngine_, engineSummary.c_str());

  if (statusBar_) {
    std::wstring leftText = L"记录：" + std::to_wstring(table_.visibleCount()) + L" / " +
                            std::to_wstring(table_.totalCount()) +
                            L"  |  提示：全局按下待排查快捷键可捕获进程；聚焦本窗口按下可识别未占用与低级钩子吞键";
    SendMessageW(statusBar_, SB_SETTEXTW, 0, reinterpret_cast<LPARAM>(leftText.c_str()));
    SendMessageW(statusBar_, SB_SETTEXTW, 1, reinterpret_cast<LPARAM>(engineSummary.c_str()));
  }
}

bool MainWindow::isFocusInTextInput() const {
  const HWND focus = GetFocus();
  if (!focus) return false;
  wchar_t cls[32] = {};
  if (GetClassNameW(focus, cls, static_cast<int>(_countof(cls))) > 0) {
    return _wcsicmp(cls, L"Edit") == 0;
  }
  return false;
}

bool MainWindow::handleDirectKeyDown(UINT msg, WPARAM wParam, LPARAM lParam) {
  if (paused_ || proberActive_ || isFocusInTextInput()) {
    return false;
  }

  // Ignore auto-repeat bit (bit 30) to prevent spamming rows when holding a key
  if ((lParam & (1LL << 30)) != 0) {
    return false;
  }

  const uint32_t vk = static_cast<uint32_t>(wParam);
  if (isModifierVk(vk)) {
    return false;
  }

  uint32_t mods = querySyncModifiers();
  if (msg == WM_SYSKEYDOWN && ((lParam & (1LL << 29)) != 0)) {
    mods |= MOD_ALT;
  }

  // Always pass through standard Windows system navigation & system menu shortcuts
  // (Alt+Tab, Alt+Shift+Tab, Alt+Esc, Alt+Space, Alt+F4).
  if (LlKeyboardMonitor::isSystemWindowNavCombo(mods, vk)) {
    return false;
  }

  // Allow Ctrl+C to copy the selected row when focus is on the monitor table
  if (mods == MOD_CONTROL && vk == 'C' && GetFocus() == table_.hwnd() && table_.hasSelection()) {
    llMonitor_.markMainWindowConsumed(mods, vk);
    table_.handleCommand(IDM_CTX_COPY_ROW, hwnd_);
    return true;
  }

  // Allow plain Tab / Escape / Arrow / Delete navigation inside ListView when no modifier held
  if (mods == 0 && !(vk >= VK_F1 && vk <= VK_F24) && vk != VK_SNAPSHOT && vk != VK_PAUSE) {
    return false;
  }

  CorrelatedHintEvent ev{};
  if (llMonitor_.notifyMainWindowKeyDown(mods, vk, ev)) {
    MonitorRow row{};
    row.timeText = currentTimeText();
    row.modifiers = ev.modifiers;
    row.vk = ev.vk;
    row.hotkeyText = formatHotkey(ev.modifiers, ev.vk);
    row.pid = 0;
    row.pidText = L"-";
    row.arch = ProcessArch::Unknown;
    row.archText = L"-";
    row.mechanism = ev.mechanism;
    row.mechanismText = mechanismDisplayName(ev.mechanism);
    row.processName = L"-";
    row.pathOrDetail = ev.detail;
    row.hasRealFilePath = false;
    appendRowAndRecord(std::move(row));
    return true;
  }
  return false;
}

void MainWindow::onHookEventFromWorker(const HkdEventRecord& ev) {
  {
    std::lock_guard<std::mutex> lock(incomingMutex_);
    incomingEvents_.push_back(ev);
  }
  if (hwnd_) {
    PostMessageW(hwnd_, WM_APP_HOOK_EVENT, 0, 0);
  }
}

void MainWindow::drainIncomingHookEvents() {
  std::vector<HkdEventRecord> batch;
  {
    std::lock_guard<std::mutex> lock(incomingMutex_);
    batch.swap(incomingEvents_);
  }

  for (const auto& ev : batch) {
    llMonitor_.notifyHookCaptured(ev.modifiers, ev.vk);

    const auto mech = static_cast<TriggerMechanism>(ev.mechanism);
    const ULONGLONG now = GetTickCount64();
    if (mech == TriggerMechanism::WmSetHotKey &&
        lastHookRow_.mechanism == mech &&
        lastHookRow_.pid == ev.pid &&
        lastHookRow_.vk == ev.vk &&
        lastHookRow_.modifiers == ev.modifiers &&
        (now - lastHookRow_.tickMs) <= 250) {
      continue;
    }
    lastHookRow_ = {now, ev.pid, ev.modifiers, ev.vk, mech};

    std::wstring path;
    if ((ev.flags & HKD_FLAG_HAS_PATH) && ev.processPath[0] != L'\0') {
      path = ev.processPath;
    }
    if (path.empty() && ev.pid != 0) {
      path = queryProcessPath(ev.pid);
    }

    ProcessArch arch = static_cast<ProcessArch>(ev.arch);
    if (arch == ProcessArch::Unknown && ev.pid != 0) {
      arch = queryProcessArch(ev.pid);
    }

    const bool realPath = !path.empty() && (path.find(L'\\') != std::wstring::npos ||
                                            path.find(L'/') != std::wstring::npos);

    MonitorRow row{};
    row.timeText = currentTimeText();
    row.modifiers = ev.modifiers;
    row.vk = ev.vk;
    row.hotkeyText = formatHotkey(ev.modifiers, ev.vk);
    row.pid = ev.pid;
    row.pidText = (ev.pid != 0) ? std::to_wstring(ev.pid) : L"-";
    row.arch = arch;
    row.archText = archDisplayName(arch);
    row.mechanism = static_cast<TriggerMechanism>(ev.mechanism);
    row.mechanismText = mechanismDisplayName(row.mechanism);
    row.processName = path.empty() ? L"(无法获取)" : extractFileName(path);
    row.pathOrDetail = path.empty() ? L"(未能解析进程路径)" : path;
    row.hasRealFilePath = realPath;

    appendRowAndRecord(std::move(row));
  }
}

void MainWindow::appendRowAndRecord(MonitorRow row) {
  if (verifyOpts_.enabled) {
    verifyCapturedRows_.push_back(row);
  }
  table_.addRow(std::move(row));
  updateStatusText();
}

void MainWindow::showAboutDialog() {
  const wchar_t* aboutText =
      L"Hotkey Detective Plus v2.0.0\n"
      L"纯用户态、免驱动、轻量便携的 Windows 全局热键排查工具。\n\n"
      L"上游项目与版权声明：\n"
      L"基于开源项目 ITachiLab/hotkey-detective (1.2.0-alpha)\n"
      L"Original work: Copyright (C) 2021 Krzysztof \"Itachi\" Bąk\n"
      L"Modified for Hotkey Detective Plus (2026)\n\n"
      L"开源许可：\n"
      L"依据 GNU General Public License v3.0 (GPL-3.0) 协议发布。\n"
      L"本程序按“原样”提供，不附带任何明示或暗示担保；完整许可证见程序目录 LICENSE 文件。";
  MessageBoxW(hwnd_, aboutText, L"关于 Hotkey Detective Plus", MB_OK | MB_ICONINFORMATION);
}

void MainWindow::bringToFront() {
  if (!hwnd_ || !IsWindow(hwnd_)) {
    return;
  }
  if (IsIconic(hwnd_)) {
    ShowWindow(hwnd_, SW_RESTORE);
  } else {
    ShowWindow(hwnd_, SW_SHOW);
  }
  SetForegroundWindow(hwnd_);
}

void MainWindow::exportCsvDialog() {
  wchar_t fileBuf[MAX_PATH] = L"hotkey_detective_log.csv";
  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = hwnd_;
  ofn.lpstrFilter = L"CSV 文件 (*.csv)\0*.csv\0所有文件 (*.*)\0*.*\0";
  ofn.lpstrFile = fileBuf;
  ofn.nMaxFile = static_cast<DWORD>(_countof(fileBuf));
  ofn.lpstrDefExt = L"csv";
  ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

  if (GetSaveFileNameW(&ofn)) {
    if (table_.exportCsvToFile(fileBuf)) {
      MessageBoxW(hwnd_, L"已成功导出 CSV 记录。", kAppTitle, MB_OK | MB_ICONINFORMATION);
    } else {
      MessageBoxW(hwnd_, L"导出 CSV 失败，请检查目标路径权限。", kAppTitle, MB_OK | MB_ICONERROR);
    }
  }
}

void MainWindow::handleCommand(WORD id, WORD notifyCode) {
  if (proberView_.handleCommand(id, notifyCode, hwnd_)) {
    return;
  }

  switch (id) {
    case IDC_BTN_TAB_MONITOR:
      if (notifyCode == BN_CLICKED) switchTab(false);
      break;

    case IDC_BTN_TAB_PROBER:
      if (notifyCode == BN_CLICKED) switchTab(true);
      break;

    case IDC_BTN_PAUSE:
      if (notifyCode == BN_CLICKED) {
        paused_ = !paused_;
        engine_.setPaused(paused_);
        llMonitor_.setPaused(paused_);
        SetWindowTextW(btnPause_, paused_ ? L"继续监测" : L"暂停监测");
        updateStatusText();
      }
      break;

    case IDC_BTN_CLEAR:
      if (notifyCode == BN_CLICKED) {
        table_.clear();
        llMonitor_.clearPending();
        updateStatusText();
      }
      break;

    case IDC_BTN_REHOOK:
      if (notifyCode == BN_CLICKED) {
        std::wstring err;
        const bool okEngine = engine_.reinstallAllHooks(err);
        if (okEngine) {
          engineDegraded_ = false;
        }
        const bool okLl = llMonitor_.reinstall();
        updateStatusText();
        if (!okEngine || !okLl) {
          std::wstring msg = L"重新挂载部分失败：";
          if (!okEngine) msg += err + L" ";
          if (!okLl) msg += L"WH_KEYBOARD_LL 重挂失败";
          MessageBoxW(hwnd_, msg.c_str(), kAppTitle, MB_OK | MB_ICONWARNING);
        }
      }
      break;

    case IDC_CHK_TOPMOST:
      if (notifyCode == BN_CLICKED) {
        topmost_ = (SendMessageW(chkTopmost_, BM_GETCHECK, 0, 0) == BST_CHECKED);
        SetWindowPos(hwnd_, topmost_ ? HWND_TOPMOST : HWND_NOTOPMOST,
                     0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
      }
      break;

    case IDC_BTN_ELEVATE:
      if (notifyCode == BN_CLICKED && !isElevated_) {
        // Uninstall WH_KEYBOARD_LL BEFORE showing UAC dialog so blocking in ShellExecuteExW
        // never stalls system keyboard input.
        llMonitor_.uninstall();
        if (btnElevate_) EnableWindow(btnElevate_, FALSE);

        const std::wstring args =
            L"--elevated-relaunch --wait-pid " + std::to_wstring(GetCurrentProcessId());
        DWORD err = 0;
        if (relaunchSelfAsAdmin(hwnd_, args, &err)) {
          relaunchingElevated_ = true;
          ShowWindow(hwnd_, SW_HIDE);
          PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        } else {
          // Restore normal operation if user cancelled UAC or launch failed
          llMonitor_.install(hwnd_, [this](uint32_t mods, uint32_t vk) {
            engine_.recordLastLlKey(mods, vk);
          });
          if (btnElevate_) EnableWindow(btnElevate_, TRUE);
          if (err != ERROR_CANCELLED && err != 0) {
            const std::wstring msg =
                L"以管理员身份重启失败 (错误码 " + std::to_wstring(err) + L")。\n"
                L"您可以直接右键 HotkeyDetectivePlus.exe 选择“以管理员身份运行”。";
            MessageBoxW(hwnd_, msg.c_str(), kAppTitle, MB_OK | MB_ICONWARNING);
          }
        }
      }
      break;

    case IDC_BTN_ABOUT:
      if (notifyCode == BN_CLICKED) {
        showAboutDialog();
      }
      break;

    case IDC_EDIT_FILTER:
      if (notifyCode == EN_CHANGE) {
        wchar_t buf[512] = {};
        GetWindowTextW(editFilter_, buf, static_cast<int>(_countof(buf)));
        table_.setFilter(buf);
        updateStatusText();
      }
      break;

    case IDC_BTN_CLEAR_FILTER:
      if (notifyCode == BN_CLICKED) {
        SetWindowTextW(editFilter_, L"");
        table_.setFilter(L"");
        updateStatusText();
        if (table_.hwnd()) SetFocus(table_.hwnd());
      }
      break;

    case IDC_BTN_EXPORT_CSV:
      if (notifyCode == BN_CLICKED) {
        exportCsvDialog();
      }
      break;

    default:
      table_.handleCommand(id, hwnd_);
      break;
  }
}

void MainWindow::performShutdown(bool interactiveDialog) {
  if (shutdownDone_) {
    return;
  }
  shutdownDone_ = true;

  if (hwnd_) {
    KillTimer(hwnd_, IDT_CORRELATE_TIMER);
    KillTimer(hwnd_, IDT_STATUS_TIMER);
    if (verifyOpts_.enabled) {
      KillTimer(hwnd_, kVerifyFinishTimerId);
    }
  }

  llMonitor_.uninstall();

  const EngineStatus preStatus = engine_.status();
  UnloadProgress before{};
  before.injectCount64 = preStatus.injectCount64;
  before.injectCount32 = preStatus.injectCount32;

  engine_.beginShutdown();

  UnloadProgress after = before;
  if (interactiveDialog && !relaunchingElevated_ && !verifyOpts_.enabled) {
    CloseDialog::showAndUnload(hInstance_, hwnd_, engine_);
    const EngineStatus postStatus = engine_.status();
    after.injectCount64 = postStatus.injectCount64;
    after.injectCount32 = postStatus.injectCount32;
  } else if (relaunchingElevated_) {
    // Fast handoff to the waiting elevated process (DLLs are staged in %TEMP%, zero directory lock)
    for (int i = 0; i < 2; ++i) {
      after = engine_.pumpUnloadWakeup(false);
      if (after.injectCount64 + after.injectCount32 == 0) {
        break;
      }
      Sleep(80);
    }
  } else {
    for (int i = 0; i < 8; ++i) {
      after = engine_.pumpUnloadWakeup(i == 1 || i == 4);
      if (after.injectCount64 + after.injectCount32 == 0) {
        break;
      }
      Sleep(150);
    }
  }

  engine_.finalizeShutdown();
  wakeEvent_.reset();

  if (verifyOpts_.enabled && !verifyOpts_.outputPath.empty()) {
    writeVerifyReport(before, after);
  }
}

void MainWindow::writeVerifyReport(const UnloadProgress& beforeUnload,
                                   const UnloadProgress& afterUnload) const {
  std::ofstream ofs(verifyOpts_.outputPath, std::ios::binary | std::ios::trunc);
  if (!ofs.is_open()) return;

  const EngineStatus st = engine_.status();
  ofs << "ELEVATED=" << (isElevated_ ? 1 : 0) << "\n";
  ofs << "BEFORE_UNLOAD_X64=" << beforeUnload.injectCount64 << "\n";
  ofs << "BEFORE_UNLOAD_X86=" << beforeUnload.injectCount32 << "\n";
  ofs << "AFTER_UNLOAD_X64=" << afterUnload.injectCount64 << "\n";
  ofs << "AFTER_UNLOAD_X86=" << afterUnload.injectCount32 << "\n";
  ofs << "RESIDUAL_SCANNED=" << afterUnload.residualProcesses << "\n";
  ofs << "X86_DETAIL=" << wideToUtf8Simple(st.x86Detail) << "\n";

  // Also include zero-side-effect probe verification for Alt+A and Ctrl+Alt+Shift+F12
  const ProbeResult pAltA = HotkeyProber::probeSingle(MOD_ALT, 'A');
  const ProbeResult pRare = HotkeyProber::probeSingle(MOD_CONTROL | MOD_ALT | MOD_SHIFT, VK_F12);
  ofs << "PROBE_ALT_A=" << static_cast<int>(pAltA.status) << " ERR=" << pAltA.win32Error << "\n";
  ofs << "PROBE_RARE_FREE=" << static_cast<int>(pRare.status) << " ERR=" << pRare.win32Error << "\n";

  ofs << "EVENTS_COUNT=" << verifyCapturedRows_.size() << "\n";
  for (size_t i = 0; i < verifyCapturedRows_.size(); ++i) {
    const auto& r = verifyCapturedRows_[i];
    ofs << "EVENT[" << i << "]="
        << wideToUtf8Simple(r.hotkeyText) << "|"
        << r.pid << "|"
        << wideToUtf8Simple(r.archText) << "|"
        << wideToUtf8Simple(r.mechanismText) << "|"
        << wideToUtf8Simple(r.processName) << "|"
        << wideToUtf8Simple(r.pathOrDetail) << "\n";
  }
}

LRESULT MainWindow::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_SIZE:
      layoutControls();
      return 0;

    case WM_GETMINMAXINFO: {
      auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
      mmi->ptMinTrackSize.x = s(920, dpi_);
      mmi->ptMinTrackSize.y = s(460, dpi_);
      return 0;
    }

    case WM_DPICHANGED: {
      dpi_ = HIWORD(wParam);
      rebuildFont(dpi_);
      const HWND ctrls[] = {
          btnTabMonitor_, btnTabProber_, btnPause_, btnClear_, btnRehook_,
          chkTopmost_, lblPriv_, btnElevate_, btnAbout_, lblFilter_, editFilter_,
          btnClearFilter_, btnExportCsv_, lblEngine_, statusBar_,
      };
      for (HWND c : ctrls) {
        if (c) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
      }
      SendMessageW(proberActive_ ? btnTabProber_ : btnTabMonitor_,
                   WM_SETFONT, reinterpret_cast<WPARAM>(uiFontBold_), TRUE);
      table_.setFont(uiFont_);
      proberView_.setFont(uiFont_);

      const auto* suggested = reinterpret_cast<const RECT*>(lParam);
      if (suggested) {
        SetWindowPos(hwnd, nullptr,
                     suggested->left, suggested->top,
                     suggested->right - suggested->left,
                     suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
      }
      layoutControls();
      return 0;
    }

    case WM_SETTINGCHANGE:
      if (lParam != 0 && _wcsicmp(reinterpret_cast<LPCWSTR>(lParam), L"ImmersiveColorSet") == 0) {
        applyTitleBarTheme();
      }
      break;

    case WM_MENUCHAR:
      // Suppress system alert beep when testing Alt+<key> combos while focused on this window
      return MAKELRESULT(0, MNC_CLOSE);

    case WM_SYSCOMMAND:
      if ((wParam & 0xFFF0) == IDM_SYS_ABOUT) {
        showAboutDialog();
        return 0;
      }
      break;

    case WM_COMMAND:
      handleCommand(LOWORD(wParam), HIWORD(wParam));
      return 0;

    case WM_NOTIFY: {
      const LRESULT r1 = table_.handleNotify(lParam);
      if (r1 != 0) return r1;
      const LRESULT r2 = proberView_.handleNotify(lParam);
      if (r2 != 0) return r2;
      break;
    }

    case WM_CONTEXTMENU: {
      const HWND src = reinterpret_cast<HWND>(wParam);
      const int x = static_cast<int>(static_cast<short>(LOWORD(lParam)));
      const int y = static_cast<int>(static_cast<short>(HIWORD(lParam)));
      if (src == table_.hwnd()) {
        table_.handleContextMenu(hwnd, x, y);
        updateStatusText();
        return 0;
      }
      if (src == proberView_.listHwnd()) {
        proberView_.handleContextMenu(hwnd, x, y);
        return 0;
      }
      break;
    }

    case WM_APP_HOOK_EVENT:
      drainIncomingHookEvents();
      return 0;

    case WM_APP_LL_KEY_EVENT: {
      const uint32_t vk = LOWORD(wParam);
      const uint32_t mods = HIWORD(wParam);
      engine_.recordLastLlKey(mods, vk);
      const bool fg = (lParam != 0) && !proberActive_ && !isFocusInTextInput();
      llMonitor_.onLlComboPressed(mods, vk, fg);
      return 0;
    }

    case WM_TIMER:
      if (wParam == IDT_CORRELATE_TIMER) {
        const auto hints = llMonitor_.pollExpired(isElevated_);
        for (const auto& h : hints) {
          MonitorRow row{};
          row.timeText = currentTimeText();
          row.modifiers = h.modifiers;
          row.vk = h.vk;
          row.hotkeyText = formatHotkey(h.modifiers, h.vk);
          row.pid = 0;
          row.pidText = L"-";
          row.arch = ProcessArch::Unknown;
          row.archText = L"-";
          row.mechanism = h.mechanism;
          row.mechanismText = mechanismDisplayName(h.mechanism);
          row.processName = L"-";
          row.pathOrDetail = h.detail;
          row.hasRealFilePath = false;
          appendRowAndRecord(std::move(row));
        }
        return 0;
      }
      if (wParam == IDT_STATUS_TIMER) {
        updateStatusText();
        return 0;
      }
      if (wParam == kVerifyFinishTimerId) {
        KillTimer(hwnd, kVerifyFinishTimerId);
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
        return 0;
      }
      break;

    case WM_CLOSE:
      performShutdown(true);
      DestroyWindow(hwnd);
      return 0;

    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;

    default:
      break;
  }

  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK MainWindow::wndProcThunk(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  MainWindow* self = nullptr;
  if (msg == WM_NCCREATE) {
    const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
    self = reinterpret_cast<MainWindow*>(cs->lpCreateParams);
    self->hwnd_ = hwnd;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  } else {
    self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  }

  if (self) {
    return self->wndProc(hwnd, msg, wParam, lParam);
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int MainWindow::runMessageLoop() {
  MSG msg{};
  for (;;) {
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      if (msg.message == WM_QUIT) {
        return static_cast<int>(msg.wParam);
      }
      if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) {
        if (handleDirectKeyDown(msg.message, msg.wParam, msg.lParam)) {
          continue;
        }
      }
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }

    HANDLE wakeHandle = wakeEvent_.get();
    if (wakeHandle) {
      const DWORD waitRes =
          MsgWaitForMultipleObjects(1, &wakeHandle, FALSE, INFINITE, QS_ALLINPUT);
      if (waitRes == WAIT_OBJECT_0) {
        bringToFront();
      }
    } else {
      const BOOL gm = GetMessageW(&msg, nullptr, 0, 0);
      if (gm <= 0) {
        return static_cast<int>(msg.wParam);
      }
      if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) {
        if (handleDirectKeyDown(msg.message, msg.wParam, msg.lParam)) {
          continue;
        }
      }
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }
}

}  // namespace hkd
