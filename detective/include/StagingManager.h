// Hotkey Detective Plus - Runtime temp staging manager for zero-lock uninstall
// Licensed under GPL-3.0.
#pragma once

#include <string>

namespace hkd {

class StagingManager final {
 public:
  StagingManager() = default;
  ~StagingManager();

  StagingManager(const StagingManager&) = delete;
  StagingManager& operator=(const StagingManager&) = delete;

  // Cleans up legacy run_* and unlocked slot_* directories, then selects a
  // bounded staging slot (%TEMP%\HotkeyDetectivePlus\slot_0..slot_3\) so
  // Windows win32k aatomSysLoaded[32] global hook slots are never exhausted.
  bool init();

  // Copies a source DLL into the staging directory and returns the staged path.
  // Returns empty string on failure.
  std::wstring stageDll(const std::wstring& sourceDllPath, const std::wstring& fileName);

  // Attempts immediate deletion of staged files and folder; schedules
  // MOVEFILE_DELAY_UNTIL_REBOOT for any still-locked temporary DLLs.
  void cleanup();

  [[nodiscard]] const std::wstring& stagingDir() const noexcept { return stagingDir_; }

 private:
  static constexpr int kMaxStagingSlots = 4;

  static std::wstring getStagingRootDir();
  static bool tryCleanDirectory(const std::wstring& dirPath);
  static void sweepStaleDirectories(const std::wstring& rootDir);
  static bool filesHaveIdenticalContent(const std::wstring& pathA, const std::wstring& pathB);

  std::wstring stagingDir_;
  bool initialized_ = false;
};

}  // namespace hkd
