// Hotkey Detective Plus - Unified x64 + x86 Hook Engine implementation
// Licensed under GPL-3.0.

#include "HookEngine.h"

#include <tlhelp32.h>

#include <algorithm>
#include <cstring>
#include <unordered_set>
#include <vector>

#include "ProcessUtils.h"

namespace hkd {

namespace {

bool fileExists(const std::wstring& path) {
  const DWORD attr = GetFileAttributesW(path.c_str());
  return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

bool processHasModule(DWORD pid, const std::wstring& targetLowerName) {
  UniqueHandle snap(CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid));
  if (!snap) {
    return false;
  }
  MODULEENTRY32W me{};
  me.dwSize = sizeof(me);
  if (Module32FirstW(snap.get(), &me)) {
    do {
      if (toLowerCopy(me.szModule) == targetLowerName) {
        return true;
      }
    } while (Module32NextW(snap.get(), &me));
  }
  return false;
}

struct WakeEnumCtx {
  const std::unordered_set<DWORD>* targetPids;
};

BOOL CALLBACK wakeWindowProc(HWND hwnd, LPARAM lParam) {
  const auto* ctx = reinterpret_cast<const WakeEnumCtx*>(lParam);
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (pid != 0 && ctx->targetPids->count(pid) > 0) {
    PostMessageW(hwnd, WM_NULL, 0, 0);
  }
  return TRUE;
}

}  // namespace

HookEngine::~HookEngine() {
  if (started_) {
    beginShutdown();
    pumpUnloadWakeup();
    finalizeShutdown();
  }
}

std::wstring HookEngine::getSelfDirectory() {
  wchar_t buf[32768] = {};
  const DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(_countof(buf)));
  if (len == 0 || len >= _countof(buf)) {
    return L".";
  }
  std::wstring p(buf, len);
  const size_t pos = p.find_last_of(L"\\/");
  return (pos == std::wstring::npos) ? L"." : p.substr(0, pos);
}

bool HookEngine::start(EventCallback onEvent, std::wstring& outError) {
  if (started_) {
    return true;
  }
  onEvent_ = std::move(onEvent);
  shuttingDown_.store(false);

  secAttr_.initCrossIntegrity();
  LPSECURITY_ATTRIBUTES sa = secAttr_.get();

  SetLastError(0);
  sharedMapping_.reset(CreateFileMappingW(
      INVALID_HANDLE_VALUE, sa, PAGE_READWRITE, 0, sizeof(HkdSharedData), HKD_MMF_NAME));
  const DWORD mapErr = GetLastError();
  if (!sharedMapping_) {
    outError = L"创建跨进程共享内存失败 (错误码 " + std::to_wstring(mapErr) + L")";
    return false;
  }
  const bool mappingExisted = (mapErr == ERROR_ALREADY_EXISTS);

  sharedData_ = static_cast<HkdSharedData*>(MapViewOfFile(
      sharedMapping_.get(), FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(HkdSharedData)));
  if (!sharedData_) {
    outError = L"映射跨进程共享内存失败 (错误码 " + std::to_wstring(GetLastError()) + L")";
    sharedMapping_.reset();
    return false;
  }

  const LONG rawSid = static_cast<LONG>(
      (GetTickCount64() ^ (static_cast<uint64_t>(GetCurrentProcessId()) << 12)) & 0x7FFFFFFFu);
  LONG newSid = (rawSid != 0) ? rawSid : 1;

  if (mappingExisted) {
    // Quiesce any lingering hook DLLs from an abnormally terminated previous instance
    // before resetting ring buffer slots (never zero magic/version in-place).
    InterlockedExchange(&sharedData_->active, 0);
    InterlockedExchange(&sharedData_->shuttingDown, 1);
    Sleep(25);

    const LONG oldSid = InterlockedCompareExchange(&sharedData_->sessionId, 0, 0);
    if (newSid == oldSid) {
      newSid = (oldSid == 0x7FFFFFFF) ? 1 : (oldSid + 1);
    }

    sharedData_->magic = HKD_PROTOCOL_MAGIC;
    sharedData_->version = HKD_PROTOCOL_VERSION;
    sharedData_->mainPid = GetCurrentProcessId();
    sharedData_->helperPid = 0;
    InterlockedExchange(&sharedData_->injectCount64, 0);
    InterlockedExchange(&sharedData_->injectCount32, 0);
    InterlockedExchange(&sharedData_->droppedEvents, 0);
    InterlockedExchange(&sharedData_->writeIndex, 0);
    InterlockedExchange(&sharedData_->helperState, 0);
    sharedData_->helperLastError = 0;
    InterlockedExchange(&sharedData_->lastLlKeyPacked, 0);
    sharedData_->reserved0 = 0;
    InterlockedExchange(&sharedData_->lastLlTick32, 0);
    std::memset(sharedData_->ring, 0, sizeof(sharedData_->ring));
    InterlockedExchange(&sharedData_->sessionId, newSid);
    InterlockedExchange(&sharedData_->shuttingDown, 0);
    InterlockedExchange(&sharedData_->active, 1);
  } else {
    std::memset(sharedData_, 0, sizeof(HkdSharedData));
    sharedData_->magic = HKD_PROTOCOL_MAGIC;
    sharedData_->version = HKD_PROTOCOL_VERSION;
    sharedData_->mainPid = GetCurrentProcessId();
    InterlockedExchange(&sharedData_->sessionId, newSid);
    InterlockedExchange(&sharedData_->shuttingDown, 0);
    InterlockedExchange(&sharedData_->active, 1);
  }

  notifyEvent_.reset(CreateEventW(sa, FALSE, FALSE, HKD_NOTIFY_EVENT_NAME));
  helperReadyEvent_.reset(CreateEventW(sa, TRUE, FALSE, HKD_HELPER_READY_EVENT));
  helperStopEvent_.reset(CreateEventW(sa, TRUE, FALSE, HKD_HELPER_STOP_EVENT));
  consumerStopEvent_.reset(CreateEventW(nullptr, TRUE, FALSE, nullptr));

  if (!notifyEvent_ || !helperReadyEvent_ || !helperStopEvent_ || !consumerStopEvent_) {
    outError = L"创建同步事件对象失败 (错误码 " + std::to_wstring(GetLastError()) + L")";
    finalizeShutdown();
    return false;
  }

  ResetEvent(notifyEvent_.get());
  ResetEvent(helperReadyEvent_.get());
  ResetEvent(helperStopEvent_.get());

  const std::wstring selfDir = getSelfDirectory();
  const std::wstring srcX64Dll = selfDir + L"\\hkd_hook_x64.dll";
  const std::wstring srcX86Dll = selfDir + L"\\hkd_hook_x86.dll";

  if (!fileExists(srcX64Dll)) {
    outError = L"未找到 64 位钩子库：" + srcX64Dll;
    finalizeShutdown();
    return false;
  }

  if (staging_.init()) {
    stagedX64Path_ = staging_.stageDll(srcX64Dll, L"hkd_hook_x64.dll");
    if (fileExists(srcX86Dll)) {
      stagedX86Path_ = staging_.stageDll(srcX86Dll, L"hkd_hook_x86.dll");
    }
  }
  if (stagedX64Path_.empty()) {
    stagedX64Path_ = srcX64Dll;
  }
  if (stagedX86Path_.empty() && fileExists(srcX86Dll)) {
    stagedX86Path_ = srcX86Dll;
  }

  x64HookModule_ = LoadLibraryW(stagedX64Path_.c_str());
  if (!x64HookModule_) {
    outError = L"加载 hkd_hook_x64.dll 失败 (错误码 " + std::to_wstring(GetLastError()) + L")";
    finalizeShutdown();
    return false;
  }

  pSetupHook_ = reinterpret_cast<HkdSetupHookFn>(GetProcAddress(x64HookModule_, "hkdSetupHook"));
  pRemoveHook_ = reinterpret_cast<HkdRemoveHookFn>(GetProcAddress(x64HookModule_, "hkdRemoveHook"));
  if (!pSetupHook_ || !pRemoveHook_) {
    outError = L"hkd_hook_x64.dll 缺少导出函数";
    finalizeShutdown();
    return false;
  }

  DWORD hookErr = 0;
  hGetMsg64_ = pSetupHook_(WH_GETMESSAGE);
  if (!hGetMsg64_) {
    hookErr = GetLastError();
  } else {
    hCallWnd64_ = pSetupHook_(WH_CALLWNDPROC);
    if (!hCallWnd64_) {
      hookErr = GetLastError();
    } else {
      hSysMsg64_ = pSetupHook_(WH_SYSMSGFILTER);
      if (!hSysMsg64_) {
        hookErr = GetLastError();
      }
    }
  }
  if (!hGetMsg64_ || !hCallWnd64_ || !hSysMsg64_) {
    outError = L"安装 x64 全局钩子失败 (错误码 " + std::to_wstring(hookErr) + L")";
    finalizeShutdown();
    return false;
  }
  x64Ready_ = true;

  // Start background x86 helper (non-fatal if unavailable)
  if (!stagedX86Path_.empty()) {
    startX86Helper(stagedX86Path_);
  } else {
    x86Ready_ = false;
    x86Detail_ = L"缺少 hkd_hook_x86.dll";
  }

  started_ = true;
  consumerThread_ = std::thread(&HookEngine::consumerLoop, this);
  return true;
}

bool HookEngine::startX86Helper(const std::wstring& stagedX86DllPath) {
  const std::wstring helperExe = getSelfDirectory() + L"\\hkd_helper_x86.exe";
  if (!fileExists(helperExe)) {
    x86Ready_ = false;
    x86Detail_ = L"缺少 hkd_helper_x86.exe";
    return false;
  }

  // Create a Job Object so the OS terminates the helper automatically if host crashes
  helperJob_.reset(CreateJobObjectW(nullptr, nullptr));
  if (helperJob_) {
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
    jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(
        helperJob_.get(), JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
  }

  ResetEvent(helperReadyEvent_.get());
  ResetEvent(helperStopEvent_.get());
  InterlockedExchange(&sharedData_->helperState, 0);

  std::wstring cmdLine = L"\"" + helperExe + L"\" --dll \"" + stagedX86DllPath +
                         L"\" --parent-pid " + std::to_wstring(GetCurrentProcessId());
  std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
  mutableCmd.push_back(L'\0');

  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};

  const BOOL ok = CreateProcessW(
      helperExe.c_str(),
      mutableCmd.data(),
      nullptr,
      nullptr,
      FALSE,
      CREATE_NO_WINDOW | CREATE_SUSPENDED,
      nullptr,
      getSelfDirectory().c_str(),
      &si,
      &pi);

  if (!ok) {
    x86Ready_ = false;
    x86Detail_ = L"启动失败 (err=" + std::to_wstring(GetLastError()) + L")";
    return false;
  }

  if (helperJob_) {
    AssignProcessToJobObject(helperJob_.get(), pi.hProcess);
  }
  ResumeThread(pi.hThread);
  CloseHandle(pi.hThread);
  helperProcess_.reset(pi.hProcess);

  HANDLE waitSet[2] = {helperReadyEvent_.get(), helperProcess_.get()};
  const DWORD waitRes = WaitForMultipleObjects(2, waitSet, FALSE, 3000);
  if (waitRes == WAIT_OBJECT_0 && InterlockedCompareExchange(&sharedData_->helperState, 0, 0) == 1) {
    x86Ready_ = true;
    x86Detail_ = L"运行中";
    return true;
  }

  x86Ready_ = false;
  if (waitRes == WAIT_TIMEOUT) {
    x86Detail_ = L"初始化超时";
  } else {
    x86Detail_ = L"挂钩失败 (err=" + std::to_wstring(sharedData_->helperLastError) + L")";
  }
  return false;
}

void HookEngine::stopX86Helper() {
  if (helperStopEvent_) {
    SetEvent(helperStopEvent_.get());
  }
  if (helperProcess_) {
    if (WaitForSingleObject(helperProcess_.get(), 1500) == WAIT_TIMEOUT) {
      TerminateProcess(helperProcess_.get(), 0);
      WaitForSingleObject(helperProcess_.get(), 500);
    }
    helperProcess_.reset();
  }
  helperJob_.reset();
  x86Ready_ = false;
}

void HookEngine::setPaused(bool paused) {
  if (sharedData_) {
    InterlockedExchange(&sharedData_->active, paused ? 0 : 1);
  }
}

void HookEngine::recordLastLlKey(uint32_t modifiers, uint32_t vk) {
  if (sharedData_) {
    InterlockedExchange(&sharedData_->lastLlKeyPacked, packLlKey(modifiers, vk));
    InterlockedExchange(&sharedData_->lastLlTick32, static_cast<LONG>(GetTickCount()));
  }
}

bool HookEngine::reinstallAllHooks(std::wstring& outError) {
  if (!started_) {
    if (!onEvent_) {
      outError = L"引擎尚未初始化";
      return false;
    }
    return start(onEvent_, outError);
  }
  if (!pSetupHook_ || !pRemoveHook_) {
    outError = L"引擎尚未初始化";
    return false;
  }
  if (hGetMsg64_) { pRemoveHook_(hGetMsg64_); hGetMsg64_ = nullptr; }
  if (hCallWnd64_) { pRemoveHook_(hCallWnd64_); hCallWnd64_ = nullptr; }
  if (hSysMsg64_) { pRemoveHook_(hSysMsg64_); hSysMsg64_ = nullptr; }

  DWORD hookErr = 0;
  hGetMsg64_ = pSetupHook_(WH_GETMESSAGE);
  if (!hGetMsg64_) {
    hookErr = GetLastError();
  } else {
    hCallWnd64_ = pSetupHook_(WH_CALLWNDPROC);
    if (!hCallWnd64_) {
      hookErr = GetLastError();
    } else {
      hSysMsg64_ = pSetupHook_(WH_SYSMSGFILTER);
      if (!hSysMsg64_) {
        hookErr = GetLastError();
      }
    }
  }

  x64Ready_ = (hGetMsg64_ && hCallWnd64_ && hSysMsg64_);
  if (!x64Ready_) {
    if (hGetMsg64_) { pRemoveHook_(hGetMsg64_); hGetMsg64_ = nullptr; }
    if (hCallWnd64_) { pRemoveHook_(hCallWnd64_); hCallWnd64_ = nullptr; }
    if (hSysMsg64_) { pRemoveHook_(hSysMsg64_); hSysMsg64_ = nullptr; }
    outError = L"重新安装 x64 钩子失败 (错误码 " + std::to_wstring(hookErr) + L")";
    return false;
  }

  // Also restart x86 helper so 32-bit hooks are refreshed cleanly
  if (!stagedX86Path_.empty() && fileExists(stagedX86Path_)) {
    stopX86Helper();
    startX86Helper(stagedX86Path_);
  }
  return true;
}

void HookEngine::beginShutdown() {
  if (shuttingDown_.exchange(true)) {
    return;
  }

  if (sharedData_) {
    InterlockedExchange(&sharedData_->active, 0);
    InterlockedExchange(&sharedData_->shuttingDown, 1);
  }

  if (consumerStopEvent_) {
    SetEvent(consumerStopEvent_.get());
  }
  if (consumerThread_.joinable()) {
    consumerThread_.join();
  }

  if (pRemoveHook_) {
    if (hGetMsg64_) { pRemoveHook_(hGetMsg64_); hGetMsg64_ = nullptr; }
    if (hCallWnd64_) { pRemoveHook_(hCallWnd64_); hCallWnd64_ = nullptr; }
    if (hSysMsg64_) { pRemoveHook_(hSysMsg64_); hSysMsg64_ = nullptr; }
  }
  x64Ready_ = false;

  if (x64HookModule_) {
    FreeLibrary(x64HookModule_);
    x64HookModule_ = nullptr;
    pSetupHook_ = nullptr;
    pRemoveHook_ = nullptr;
  }

  stopX86Helper();
}

UnloadProgress HookEngine::pumpUnloadWakeup(bool deepModuleScan) {
  DWORD_PTR res = 0;
  SendMessageTimeoutW(
      HWND_BROADCAST, WM_NULL, 0, 0, SMTO_ABORTIFHUNG | SMTO_NOTIMEOUTIFNOTHUNG, 60, &res);

  UnloadProgress progress{};
  if (sharedData_) {
    progress.injectCount64 = std::max<LONG>(0, InterlockedCompareExchange(&sharedData_->injectCount64, 0, 0));
    progress.injectCount32 = std::max<LONG>(0, InterlockedCompareExchange(&sharedData_->injectCount32, 0, 0));
  }

  if (deepModuleScan && progress.injectCount64 + progress.injectCount32 > 0) {
    // Targeted wake-up for any processes still mapping hkd_hook_x64.dll or hkd_hook_x86.dll
    const DWORD selfPid = GetCurrentProcessId();
    std::unordered_set<DWORD> residualPids;

    UniqueHandle procSnap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (procSnap) {
      PROCESSENTRY32W pe{};
      pe.dwSize = sizeof(pe);
      if (Process32FirstW(procSnap.get(), &pe)) {
        do {
          if (pe.th32ProcessID == 0 || pe.th32ProcessID == selfPid) {
            continue;
          }
          if (processHasModule(pe.th32ProcessID, L"hkd_hook_x64.dll") ||
              processHasModule(pe.th32ProcessID, L"hkd_hook_x86.dll")) {
            residualPids.insert(pe.th32ProcessID);
          }
        } while (Process32NextW(procSnap.get(), &pe));
      }
    }

    progress.residualProcesses = static_cast<uint32_t>(residualPids.size());

    if (!residualPids.empty()) {
      WakeEnumCtx ctx{&residualPids};
      EnumWindows(wakeWindowProc, reinterpret_cast<LPARAM>(&ctx));

      UniqueHandle threadSnap(CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0));
      if (threadSnap) {
        THREADENTRY32 te{};
        te.dwSize = sizeof(te);
        if (Thread32First(threadSnap.get(), &te)) {
          do {
            if (residualPids.count(te.th32OwnerProcessID) > 0) {
              PostThreadMessageW(te.th32ThreadID, WM_NULL, 0, 0);
            }
          } while (Thread32Next(threadSnap.get(), &te));
        }
      }
    }
  }

  if (sharedData_) {
    progress.injectCount64 = std::max<LONG>(0, InterlockedCompareExchange(&sharedData_->injectCount64, 0, 0));
    progress.injectCount32 = std::max<LONG>(0, InterlockedCompareExchange(&sharedData_->injectCount32, 0, 0));
  }
  return progress;
}

void HookEngine::finalizeShutdown() {
  if (!shuttingDown_.load() && started_) {
    beginShutdown();
  }

  if (x64HookModule_) {
    if (pRemoveHook_) {
      if (hGetMsg64_) { pRemoveHook_(hGetMsg64_); hGetMsg64_ = nullptr; }
      if (hCallWnd64_) { pRemoveHook_(hCallWnd64_); hCallWnd64_ = nullptr; }
      if (hSysMsg64_) { pRemoveHook_(hSysMsg64_); hSysMsg64_ = nullptr; }
    }
    FreeLibrary(x64HookModule_);
    x64HookModule_ = nullptr;
  }

  stopX86Helper();

  if (sharedData_) {
    UnmapViewOfFile(sharedData_);
    sharedData_ = nullptr;
  }
  sharedMapping_.reset();
  notifyEvent_.reset();
  helperReadyEvent_.reset();
  helperStopEvent_.reset();
  consumerStopEvent_.reset();

  staging_.cleanup();
  stagedX64Path_.clear();
  stagedX86Path_.clear();
  x64Ready_ = false;
  x86Ready_ = false;
  started_ = false;
}

EngineStatus HookEngine::status() const {
  EngineStatus st{};
  st.x64Ready = x64Ready_;
  st.x86Ready = x86Ready_;
  st.x86Detail = x86Detail_;
  if (sharedData_) {
    st.paused = (InterlockedCompareExchange(&sharedData_->active, 0, 0) == 0);
    st.injectCount64 = std::max<LONG>(0, InterlockedCompareExchange(&sharedData_->injectCount64, 0, 0));
    st.injectCount32 = std::max<LONG>(0, InterlockedCompareExchange(&sharedData_->injectCount32, 0, 0));
    st.droppedEvents = InterlockedCompareExchange(&sharedData_->droppedEvents, 0, 0);
  }
  return st;
}

void HookEngine::consumerLoop() {
  HANDLE waitHandles[2] = {consumerStopEvent_.get(), notifyEvent_.get()};
  while (!shuttingDown_.load()) {
    const DWORD res = WaitForMultipleObjects(2, waitHandles, FALSE, 50);
    if (res == WAIT_OBJECT_0) {
      break;
    }
    drainRingBuffer();
  }
  drainRingBuffer();
}

void HookEngine::drainRingBuffer() {
  if (!sharedData_) {
    return;
  }

  std::vector<HkdEventRecord> ready;
  ready.reserve(16);

  for (uint32_t i = 0; i < HKD_RING_CAPACITY; ++i) {
    HkdEventRecord& slot = sharedData_->ring[i];
    if (InterlockedCompareExchange(&slot.state, SLOT_READY, SLOT_READY) == SLOT_READY) {
      ready.push_back(slot);
      InterlockedExchange(&slot.state, SLOT_EMPTY);
    }
  }

  if (ready.empty()) {
    return;
  }

  std::sort(ready.begin(), ready.end(), [](const HkdEventRecord& a, const HkdEventRecord& b) {
    return static_cast<int32_t>(a.seq - b.seq) < 0;
  });

  if (onEvent_) {
    for (const auto& ev : ready) {
      onEvent_(ev);
    }
  }
}

}  // namespace hkd
