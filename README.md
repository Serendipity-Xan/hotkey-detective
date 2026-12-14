# Hotkey Detective Plus

English | [简体中文](README.zh-CN.md)

A refactored and enhanced **Windows global hotkey inspector** based on [ITachiLab/hotkey-detective](https://github.com/ITachiLab/hotkey-detective) (`1.2.0-alpha`, commit `8c10832`, `GPL-3.0`).

Built strictly around **pure user-mode, driverless, statically linked CRT (`/MT`, zero third-party runtime dependencies), and lightweight portability** — the entire portable runtime bundle is under 800 KB.

---

## Download

Pre-built binaries are available on the **[Releases](https://github.com/Serendipity-Xan/hotkey-detective/releases)** page (no local compilation needed):

- **Installer (Recommended)**: `HotkeyDetectivePlus-v2.0.0-Setup.exe` — standard Windows wizard with Start Menu / optional Desktop shortcut and clean uninstall via Windows Settings (installs per-user without UAC by default, or optionally for all users).
- **Portable ZIP**: `HotkeyDetectivePlus-v2.0.0-win-portable.zip` — extract anywhere and run `HotkeyDetectivePlus.exe` directly.

---

## Key Improvements over Upstream (`1.2.0-alpha`)

| Capability | Upstream (`1.2.0-alpha`) | Hotkey Detective Plus |
| :--- | :--- | :--- |
| **`RegisterHotKey(NULL)` thread hotkeys (e.g. PixPin / Qt `QxtGlobalShortcut`)** | Only passes `MSG::hwnd` (`NULL`); host fails to query PID and displays an **empty Process path** | Hook DLL reports `PID`, `TID`, `HWND`, architecture, and cached image path directly inside the target process context |
| **Elevated process paths & handle hygiene** | `OpenProcess(PROCESS_QUERY_INFORMATION)` fails with `ACCESS_DENIED` on elevated targets and leaks handles | Uses `PROCESS_QUERY_LIMITED_INFORMATION`, dynamic path buffers, Toolhelp fallback, and RAII handles |
| **Cross-UIPI communication** | `PostMessage` from normal processes to an elevated host is silently dropped by UIPI | Fixed-ABI shared-memory lock-free ring buffer + named events with Low Mandatory Integrity Label `S:(ML;;NW;;;LW)` |
| **x64 & x86 process coverage** | Requires launching separate 64-bit and 32-bit executables manually | **Single x64 entry auto-manages `hkd_helper_x86.exe`** (bound to a Job Object to prevent orphans), covering x64 & x86 simultaneously |
| **Safe DLL unload & zero directory locking** | `CreateThread` + `FreeLibraryAndExitThread` inside `DllMain` risks Loader Lock deadlocks and often leaves DLLs locked in the app directory | Minimal `DllMain`, `InitOnceExecuteOnce` lazy init, `UnhookWindowsHookEx` + gentle `WM_NULL` wake-up, and **bounded `%TEMP%` staging slots (`slot_0`–`slot_3`)** — zero app-folder lock on exit and safe from Windows `aatomSysLoaded[32]` exhaustion |
| **Idle hotkey prober** | None | Built-in **zero-side-effect prober** (`RegisterHotKey(NULL)` + immediate `UnregisterHotKey`) for single-key checks, batch scans, and free alternative suggestions |
| **`WH_KEYBOARD_LL` swallow detection** | Silent when a low-level keyboard hook swallows a key | Observe-only `WH_KEYBOARD_LL` 3-way correlator accurately distinguishes **Unassigned**, **High-Priv / System `RegisterHotKey`**, and **Suspected `WH_KEYBOARD_LL` Swallow** |
| **`WM_SETHOTKEY` accuracy** | Relies on `WM_ACTIVATE`, causing false positives on mouse clicks or `Alt+Tab` | Correlates with atomic `WH_KEYBOARD_LL` key/timestamp state for zero-false-positive `WM_SETHOTKEY` and cross-process `SC_HOTKEY` detection |
| **UI & usability** | 2-column table, no DPI scaling, no filter or context menu | ComCtl32 v6, Per-Monitor DPI V2, automatic dark title bar, 7-column filterable table, `Ctrl+C` row copy, context menu (open file location / copy path / probe), UTF-8 BOM CSV export, one-click **Restart as Administrator**, cross-IL single-instance wake, degraded startup fallback, and About / GPL-3.0 dialog |

---

## Portable Distribution Layout

Compiled artifacts are staged in `dist/`. Keep these files together in one folder to run portably anywhere:

- `HotkeyDetectivePlus.exe` — x64 main GUI & host entry point
- `hkd_helper_x86.exe` — background x86 hook coordinator (auto-managed by the host)
- `hkd_hook_x64.dll` — 64-bit global message hook DLL (depends only on `USER32.dll` / `KERNEL32.dll`)
- `hkd_hook_x86.dll` — 32-bit global message hook DLL (depends only on `USER32.dll` / `KERNEL32.dll`)
- `LICENSE` — full GNU GPL-3.0 license text

Multi-mode verification fixtures are placed in `dist/test/` (`hkd_tester_x64.exe` / `hkd_tester_x86.exe`).

---

## Usage

1. Launch `dist\HotkeyDetectivePlus.exe` (starts without UAC by default; click **“以管理员重启”** in the top-right corner when inspecting elevated apps such as PowerToys).
2. **Real-time Monitor**:
   - Press any global shortcut anywhere to capture `RegisterHotKey (HWND)`, `RegisterHotKey (Thread/NULL)`, or `WM_SETHOTKEY` with PID, architecture, full process path, and mechanism.
   - **Focus the main window** and press a shortcut to additionally classify **Unassigned**, **High-Priv / System `RegisterHotKey`**, or **Suspected `WH_KEYBOARD_LL` Swallow**.
   - If another hook-based tool (e.g. AutoHotkey, PowerToys) starts after this tool, click **“重挂钩子” (Re-hook)** to move the observer hook back to the top of the chain.
   - Select a row and press `Ctrl+C` to copy the row, or right-click to open file location, copy path/PID/hotkey, or jump to the prober.
3. **Idle Hotkey Prober**:
   - Switch to **“空闲探测”** for zero-side-effect single-key checks (with automatic free-alternative suggestions on conflict) and batch scans across common modifier groups.

---

## Pure User-Mode Boundaries

- **Idle Prober**: Probes Windows' `RegisterHotKey` table only. Shortcuts intercepted purely by `WH_KEYBOARD_LL` do not appear in the system hotkey table and should be checked by pressing them while focusing the Real-time Monitor window.
- **`WH_KEYBOARD_LL` Ownership**: Windows user-mode APIs do not expose which process owns another application's `WH_KEYBOARD_LL` hook. The swallow detector therefore reports that the key was intercepted outside `RegisterHotKey` and lists running common hook-using tools strictly as non-definitive hints.
- **Protected System Processes (PPL / UIAccess / Reserved Keys)**: Shortcuts owned by protected system processes (e.g. `Win+L`, `Ctrl+Alt+Del`) cannot be injected by user-mode hooks and are classified via `1409` cross-probing as High-Priv / System `RegisterHotKey`.

---

## Build from Source

Requirements: Windows 10/11 + Visual Studio 2022/2026 (**Desktop development with C++**, including x64 & x86 toolchains, CMake, and Ninja).

```powershell
# Build both x64 and x86 Release binaries into dist/
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Config Release

# Build binaries + Windows Setup.exe installer (requires Inno Setup 6)
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Config Release -Installer

# Clean rebuild
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Config Release -Clean
```

---

## License & Attribution

Based on [ITachiLab/hotkey-detective](https://github.com/ITachiLab/hotkey-detective) (`1.2.0-alpha`, commit `8c10832`, Original work: Copyright (C) 2021 Krzysztof "Itachi" Bąk).  
Licensed under the **GNU General Public License v3.0 (GPL-3.0)** — see [LICENSE](LICENSE).
