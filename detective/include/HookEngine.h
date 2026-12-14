// Hotkey Detective Plus - Unified x64 + x86 Hook Engine & Safe Unload Coordinator
// Licensed under GPL-3.0.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

#include "HkdHook.h"
#include "HkdProtocol.h"
#include "SecurityUtils.h"
#include "StagingManager.h"

namespace hkd {

struct EngineStatus {
  bool x64Ready = false;
  bool x86Ready = false;
  bool paused = false;
  LONG injectCount64 = 0;
  LONG injectCount32 = 0;
  LONG droppedEvents = 0;
  std::wstring x86Detail;
};

struct UnloadProgress {
  LONG injectCount64 = 0;
  LONG injectCount32 = 0;
  uint32_t residualProcesses = 0;
};

class HookEngine final {
 public:
  using EventCallback = std::function<void(const HkdEventRecord&)>;

  HookEngine() = default;
  ~HookEngine();

  HookEngine(const HookEngine&) = delete;
  HookEngine& operator=(const HookEngine&) = delete;

  bool start(EventCallback onEvent, std::wstring& outError);
  void setPaused(bool paused);
  void recordLastLlKey(uint32_t modifiers, uint32_t vk);
  bool reinstallAllHooks(std::wstring& outError);

  // Ordered shutdown sequence:
  // 1) beginShutdown() disables capture, unhooks x64 & stops x86 helper
  // 2) pumpUnloadWakeup() gently nudges processes holding the hook DLLs
  // 3) finalizeShutdown() cleans staged copies and releases shared objects
  void beginShutdown();
  UnloadProgress pumpUnloadWakeup(bool deepModuleScan = true);
  void finalizeShutdown();

  [[nodiscard]] EngineStatus status() const;

 private:
  static std::wstring getSelfDirectory();
  bool startX86Helper(const std::wstring& stagedX86DllPath);
  void stopX86Helper();
  void consumerLoop();
  void drainRingBuffer();

  SecurityAttributesGuard secAttr_;
  StagingManager staging_;

  UniqueHandle sharedMapping_;
  HkdSharedData* sharedData_ = nullptr;
  UniqueHandle notifyEvent_;
  UniqueHandle helperReadyEvent_;
  UniqueHandle helperStopEvent_;
  UniqueHandle consumerStopEvent_;

  HMODULE x64HookModule_ = nullptr;
  HkdSetupHookFn pSetupHook_ = nullptr;
  HkdRemoveHookFn pRemoveHook_ = nullptr;
  HHOOK hGetMsg64_ = nullptr;
  HHOOK hCallWnd64_ = nullptr;
  HHOOK hSysMsg64_ = nullptr;

  UniqueHandle helperJob_;
  UniqueHandle helperProcess_;
  bool x64Ready_ = false;
  bool x86Ready_ = false;
  std::wstring x86Detail_;
  std::wstring stagedX64Path_;
  std::wstring stagedX86Path_;

  EventCallback onEvent_;
  std::thread consumerThread_;
  std::atomic<bool> shuttingDown_{false};
  bool started_ = false;
};

}  // namespace hkd
