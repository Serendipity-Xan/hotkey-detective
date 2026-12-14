// Hotkey Detective Plus - Runtime temp staging manager implementation
// Licensed under GPL-3.0.

#include "StagingManager.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstring>
#include <fstream>
#include <vector>

namespace hkd {

StagingManager::~StagingManager() {
  cleanup();
}

std::wstring StagingManager::getStagingRootDir() {
  wchar_t tempPath[MAX_PATH] = {};
  const DWORD len = GetTempPathW(static_cast<DWORD>(_countof(tempPath)), tempPath);
  if (len == 0 || len >= _countof(tempPath)) {
    return {};
  }
  std::wstring root(tempPath, len);
  if (!root.empty() && root.back() != L'\\') {
    root.push_back(L'\\');
  }
  root += L"HotkeyDetectivePlus";
  return root;
}

bool StagingManager::tryCleanDirectory(const std::wstring& dirPath) {
  const std::wstring filePat = dirPath + L"\\*";
  WIN32_FIND_DATAW ffd{};
  HANDLE ffind = FindFirstFileW(filePat.c_str(), &ffd);
  bool allDeleted = true;
  if (ffind != INVALID_HANDLE_VALUE) {
    do {
      if (wcscmp(ffd.cFileName, L".") == 0 || wcscmp(ffd.cFileName, L"..") == 0) {
        continue;
      }
      const std::wstring filePath = dirPath + L"\\" + ffd.cFileName;
      if (!DeleteFileW(filePath.c_str())) {
        if (GetLastError() != ERROR_FILE_NOT_FOUND) {
          allDeleted = false;
        }
      }
    } while (FindNextFileW(ffind, &ffd));
    FindClose(ffind);
  }
  if (allDeleted) {
    RemoveDirectoryW(dirPath.c_str());
  }
  return allDeleted;
}

void StagingManager::sweepStaleDirectories(const std::wstring& rootDir) {
  const wchar_t* patterns[] = {L"\\run_*", L"\\slot_*"};
  for (const wchar_t* pat : patterns) {
    const std::wstring pattern = rootDir + pat;
    WIN32_FIND_DATAW fd{};
    HANDLE find = FindFirstFileW(pattern.c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE) {
      continue;
    }

    do {
      if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        continue;
      }
      const std::wstring dirPath = rootDir + L"\\" + fd.cFileName;
      tryCleanDirectory(dirPath);
    } while (FindNextFileW(find, &fd));

    FindClose(find);
  }
}

bool StagingManager::filesHaveIdenticalContent(const std::wstring& pathA,
                                               const std::wstring& pathB) {
  std::ifstream fa(pathA, std::ios::binary | std::ios::ate);
  std::ifstream fb(pathB, std::ios::binary | std::ios::ate);
  if (!fa.is_open() || !fb.is_open()) {
    return false;
  }
  const auto sizeA = fa.tellg();
  const auto sizeB = fb.tellg();
  if (sizeA <= 0 || sizeA != sizeB) {
    return false;
  }
  fa.seekg(0, std::ios::beg);
  fb.seekg(0, std::ios::beg);

  char bufA[8192];
  char bufB[8192];
  while (fa && fb) {
    fa.read(bufA, sizeof(bufA));
    fb.read(bufB, sizeof(bufB));
    const std::streamsize nA = fa.gcount();
    const std::streamsize nB = fb.gcount();
    if (nA != nB || (nA > 0 && std::memcmp(bufA, bufB, static_cast<size_t>(nA)) != 0)) {
      return false;
    }
  }
  return fa.eof() && fb.eof();
}

bool StagingManager::init() {
  if (initialized_) {
    return true;
  }

  const std::wstring rootDir = getStagingRootDir();
  if (rootDir.empty()) {
    return false;
  }

  CreateDirectoryW(rootDir.c_str(), nullptr);
  sweepStaleDirectories(rootDir);

  // Pick the lowest unlocked bounded slot (slot_0 .. slot_3).
  // Reusing fixed canonical paths keeps win32k aatomSysLoaded[32] usage bounded to 2 slots
  // in normal operation (at most 2 * kMaxStagingSlots even if zombie processes lock old DLLs).
  for (int i = 0; i < kMaxStagingSlots; ++i) {
    const std::wstring candidate = rootDir + L"\\slot_" + std::to_wstring(i);
    const DWORD attr = GetFileAttributesW(candidate.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
      if (!tryCleanDirectory(candidate)) {
        // Still locked by a lingering process from an earlier run; skip to next slot.
        continue;
      }
    }

    if (CreateDirectoryW(candidate.c_str(), nullptr) ||
        GetLastError() == ERROR_ALREADY_EXISTS) {
      stagingDir_ = candidate;
      initialized_ = true;
      return true;
    }
  }

  // Extreme fallback: all bounded slots currently have locked files. Reuse slot_0 rather than
  // creating an unbounded unique directory (stageDll will reuse identical locked binaries safely).
  const std::wstring fallbackSlot = rootDir + L"\\slot_0";
  if (CreateDirectoryW(fallbackSlot.c_str(), nullptr) ||
      GetLastError() == ERROR_ALREADY_EXISTS) {
    stagingDir_ = fallbackSlot;
    initialized_ = true;
    return true;
  }

  stagingDir_.clear();
  return false;
}

std::wstring StagingManager::stageDll(const std::wstring& sourceDllPath,
                                      const std::wstring& fileName) {
  if (!initialized_ || stagingDir_.empty()) {
    return {};
  }
  const std::wstring dst = stagingDir_ + L"\\" + fileName;
  if (CopyFileW(sourceDllPath.c_str(), dst.c_str(), FALSE)) {
    return dst;
  }
  // If dst is locked by a lingering mapped process in the extreme all-slots-busy fallback,
  // reuse it directly when its binary content matches sourceDllPath identically.
  if (filesHaveIdenticalContent(sourceDllPath, dst)) {
    return dst;
  }
  return {};
}

void StagingManager::cleanup() {
  if (!initialized_ || stagingDir_.empty()) {
    return;
  }

  const std::wstring pattern = stagingDir_ + L"\\*";
  WIN32_FIND_DATAW fd{};
  HANDLE find = FindFirstFileW(pattern.c_str(), &fd);
  bool allRemoved = true;
  if (find != INVALID_HANDLE_VALUE) {
    do {
      if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
        continue;
      }
      const std::wstring filePath = stagingDir_ + L"\\" + fd.cFileName;
      if (!DeleteFileW(filePath.c_str())) {
        if (GetLastError() != ERROR_FILE_NOT_FOUND) {
          allRemoved = false;
          // Schedule cleanup on reboot if a suspended process still holds a mapping.
          // Note: Only works when elevated; harmless no-op otherwise and sweepStaleDirectories
          // will clean it up automatically on the next run.
          MoveFileExW(filePath.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        }
      }
    } while (FindNextFileW(find, &fd));
    FindClose(find);
  }

  if (allRemoved) {
    RemoveDirectoryW(stagingDir_.c_str());
    const std::wstring rootDir = getStagingRootDir();
    if (!rootDir.empty()) {
      // Remove root dir too if completely empty so %TEMP% has zero leftover folders
      RemoveDirectoryW(rootDir.c_str());
    }
  } else {
    MoveFileExW(stagingDir_.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
  }

  initialized_ = false;
  stagingDir_.clear();
}

}  // namespace hkd
