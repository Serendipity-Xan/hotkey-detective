# Hotkey Detective Plus

[English](README.md) | 简体中文

基于开源项目 [ITachiLab/hotkey-detective](https://github.com/ITachiLab/hotkey-detective)（`1.2.0-alpha` 分支，commit `8c10832`，`GPL-3.0`）重构增强的 **Windows 全局热键排查工具**。

坚持 **纯用户态、免内核驱动、静态链接 CRT（`/MT`，零第三方运行时依赖）、轻量便携** 路线，整套绿色运行文件合计不足 800 KB。

---

## 快速下载

无需本地编译，直接前往 **[Releases](https://github.com/Serendipity-Xan/hotkey-detective/releases)** 页面下载成品：

- **安装包（推荐）**：`HotkeyDetectivePlus-v2.0.0-Setup.exe` —— 标准 Windows 安装向导，支持免 UAC 当前用户安装或所有用户安装、自动创建开始菜单与桌面快捷方式，可在 Windows“已安装的应用”中一键干净卸载。
- **绿色便携包**：`HotkeyDetectivePlus-v2.0.0-win-portable.zip` —— 解压至任意目录，直接双击 `HotkeyDetectivePlus.exe` 即可运行。

---

## 核心特性与相对原版的改进

| 能力维度 | 原版 (`1.2.0-alpha`) | Hotkey Detective Plus |
| :--- | :--- | :--- |
| **`RegisterHotKey(NULL)` 线程热键（如 PixPin / Qt `QxtGlobalShortcut`）** | 仅传 `MSG::hwnd`（为 `NULL`），主程序查 PID 失败导致 **Process path 为空** | Hook DLL 直接在目标进程上下文上报 `PID`、`TID`、`HWND`、架构与自身缓存路径，100% 识别 |
| **高权限进程路径与句柄管理** | `OpenProcess(PROCESS_QUERY_INFORMATION)` 面对提权进程易 `ACCESS_DENIED`，且漏 `CloseHandle` 泄漏句柄 | 改用 `PROCESS_QUERY_LIMITED_INFORMATION` + 动态路径缓冲 + Toolhelp 兜底 + RAII 句柄零泄漏 |
| **跨 UIPI 通信** | 管理员运行时未处理 UIPI，普通权限进程 `PostMessage` 易被静默拦截 | 改用带低完整性标签 `S:(ML;;NW;;;LW)` 的跨架构共享内存环形队列 + 命名事件，彻底免疫 UIPI |
| **x64 与 x86 覆盖** | 需分别手动打开 x64 和 x86 两个程序逐个排查 | **单主程序自动托管 `hkd_helper_x86.exe`**（Job Object 绑定防孤儿），一次运行同时覆盖 64 位与 32 位进程 |
| **退出时 DLL 卸载与文件占用** | `DllMain` 内 `CreateThread` + `FreeLibraryAndExitThread` 存在 Loader Lock 与崩溃风险，且关闭后 DLL 常被占用无法删除 | 极简 `DllMain` + `InitOnceExecuteOnce` 延迟初始化 + `UnhookWindowsHookEx` + 温和 `WM_NULL` 唤醒 + **有界 `%TEMP%` 影子槽位池（`slot_0`~`slot_3`）**，退出后主目录立即可删改，且避免耗尽 Windows `aatomSysLoaded[32]` 全局钩子槽位 |
| **空闲热键探测** | 无 | 内置**候选热键空闲探测器**：`RegisterHotKey(NULL)` 试探后即刻注销，零副作用批量/单键检测并自动推荐空闲替代组合 |
| **低级键盘钩子吞键识别** | 被 `WH_KEYBOARD_LL` 吞键时界面毫无反应 | 安装只观测不拦截的 `WH_KEYBOARD_LL`，通过三路交叉比对精准区分 **未占用 / 高权限系统 `RegisterHotKey` / 疑似 `WH_KEYBOARD_LL` 吞键** |
| **`WM_SETHOTKEY` 捕获精度** | 依赖 `WM_ACTIVATE`，鼠标点击切换窗口也会产生误报 | 结合原子打包的 `WH_KEYBOARD_LL` 同步键值与时间戳精确关联，零误报识别 `WM_SETHOTKEY` 与跨进程 `SC_HOTKEY` |
| **界面与交互** | 2 列基础表格、无缩放/过滤/右键菜单 | ComCtl32 v6 + Per-Monitor DPI V2 + 暗色标题栏自动跟随；7 列表格、实时过滤、选中行 `Ctrl+C` 复制、右键打开文件位置/复制路径/UTF-8 BOM 导出 CSV、一键“以管理员重启”、跨权限单实例唤醒、降级启动兜底及“关于 / GPL-3.0”声明入口 |

---

## 目录与交付文件说明

编译后的绿色便携包位于 `dist/`，将以下文件保留在同一目录即可随处运行：

- `HotkeyDetectivePlus.exe`（x64 主程序，唯一用户入口）
- `hkd_helper_x86.exe`（x86 无界面后台协调器，由主程序自动启停）
- `hkd_hook_x64.dll`（64 位全局消息钩子库，仅依赖 `USER32.dll` / `KERNEL32.dll`）
- `hkd_hook_x86.dll`（32 位全局消息钩子库，仅依赖 `USER32.dll` / `KERNEL32.dll`）
- `LICENSE`（完整 GNU GPL-3.0 协议文本）

测试夹具位于 `dist/test/`（`hkd_tester_x64.exe` / `hkd_tester_x86.exe`），用于验证 4 类热键注册与吞键机制。

---

## 使用指南

1. 运行 `dist\HotkeyDetectivePlus.exe`（默认免 UAC 秒开，如需排查以管理员身份运行的程序如 PowerToys，点击右上角 **“以管理员重启”**）。
2. **实时监测**：
   - 全局按下待排查快捷键，即可捕获 `RegisterHotKey (HWND)`、`RegisterHotKey (Thread/NULL)`、`WM_SETHOTKEY` 对应的 PID、架构、进程路径与机制。
   - **聚焦本程序窗口**按下快捷键，可额外区分 **未占用**、**高权限/系统 `RegisterHotKey` 占用** 与 **疑似 `WH_KEYBOARD_LL` 吞键**。
   - 若在本工具启动之后新打开了 AHK / PowerToys 等挂钩工具，点击 **“重挂钩子”** 可将本工具观测钩子重新置于链首。
   - 选中条目按 `Ctrl+C` 可快速复制整行，右键支持 **打开文件位置**、**复制路径/整行/PID/热键** 或跳转到空闲探测器复检。
3. **空闲探测**：
   - 切换至 **“空闲探测”** 页，支持单键即时探测（被占时自动推荐同主键空闲替代组合）及常见组合批量零副作用扫描。

---

## 纯用户态能力边界（透明说明）

- **空闲探测器**：仅探测 Windows 系统 `RegisterHotKey` 热键表占用状态；纯靠 `WH_KEYBOARD_LL` 拦截的快捷键不会出现在系统热键表中，需在“实时监测”页聚焦按下通过吞键提示识别。
- **低级键盘钩子（`WH_KEYBOARD_LL`）归属**：Windows 纯用户态 API 不暴露其他进程安装的 `WH_KEYBOARD_LL` 钩子所有者，因此吞键提示仅能准确判断“物理按键被吞且非 `RegisterHotKey` 占用”，并列出当前运行中的常见挂钩工具作为参考线索，不伪造确定归属。
- **受保护系统进程（PPL / UIAccess / 系统保留键）**：如 `Win+L`、`Ctrl+Alt+Del` 或受内核保护进程注册的热键无法通过用户态钩子注入，程序会通过 `1409` 交叉探测将其归类为“高权限/系统 RegisterHotKey”。

---

## 从源码构建

环境要求：Windows 10/11 + Visual Studio 2022/2026（勾选 C++ 桌面开发，含 x64 与 x86 工具链、CMake、Ninja）。

```powershell
# 一键编译 x64 + x86 Release 绿色包至 dist/
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Config Release

# 同时打包 Windows 安装程序 Setup.exe（需已安装 Inno Setup 6）
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Config Release -Installer

# 清理后全量重新构建
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Config Release -Clean
```

---

## 开源协议与致谢

本项目基于 [ITachiLab/hotkey-detective](https://github.com/ITachiLab/hotkey-detective)（原作者 Krzysztof "Itachi" Bąk，基于 `1.2.0-alpha` 分支 `8c10832`）二次开发，延续原仓库的 **GNU General Public License v3.0 (GPL-3.0)** 协议开源，详见 [LICENSE](LICENSE)。
