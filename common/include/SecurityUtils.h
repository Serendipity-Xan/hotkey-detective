// Hotkey Detective Plus - Security descriptor & RAII handle helpers
// Licensed under GPL-3.0.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <sddl.h>
#include <shellapi.h>

#include <string>
#include <vector>

namespace hkd {

class UniqueHandle final {
 public:
  UniqueHandle() = default;
  explicit UniqueHandle(HANDLE h) noexcept : handle_(h) {}
  ~UniqueHandle() { reset(); }

  UniqueHandle(const UniqueHandle&) = delete;
  UniqueHandle& operator=(const UniqueHandle&) = delete;

  UniqueHandle(UniqueHandle&& other) noexcept : handle_(other.release()) {}
  UniqueHandle& operator=(UniqueHandle&& other) noexcept {
    if (this != &other) {
      reset(other.release());
    }
    return *this;
  }

  void reset(HANDLE newHandle = nullptr) noexcept {
    if (handle_ && handle_ != INVALID_HANDLE_VALUE) {
      CloseHandle(handle_);
    }
    handle_ = newHandle;
  }

  HANDLE release() noexcept {
    HANDLE tmp = handle_;
    handle_ = nullptr;
    return tmp;
  }

  [[nodiscard]] HANDLE get() const noexcept { return handle_; }
  [[nodiscard]] explicit operator bool() const noexcept {
    return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE;
  }

 private:
  HANDLE handle_ = nullptr;
};

class SecurityAttributesGuard final {
 public:
  SecurityAttributesGuard() = default;
  ~SecurityAttributesGuard() { reset(); }

  SecurityAttributesGuard(const SecurityAttributesGuard&) = delete;
  SecurityAttributesGuard& operator=(const SecurityAttributesGuard&) = delete;

  void reset() noexcept {
    if (sd_) {
      LocalFree(sd_);
      sd_ = nullptr;
    }
    valid_ = false;
  }

  // Creates a SECURITY_ATTRIBUTES granting current user + Administrators + SYSTEM full access,
  // with Low Mandatory Integrity Label so Low/Medium/High integrity hooked processes can open
  // and write to the shared ring buffer and signal the notify event across UIPI boundaries.
  bool initCrossIntegrity() {
    reset();
    std::wstring userSid = queryCurrentUserSid();

    std::wstring dacl;
    if (!userSid.empty()) {
      dacl = L"D:(A;;GA;;;" + userSid + L")(A;;GA;;;SY)(A;;GA;;;BA)";
    } else {
      dacl = L"D:(A;;GA;;;AU)(A;;GA;;;SY)(A;;GA;;;BA)";
    }

    // Prefer Low Integrity Mandatory Label so even sandboxed/medium processes can signal high-IL host
    std::wstring sddlWithMl = dacl + L"S:(ML;;NW;;;LW)";
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            sddlWithMl.c_str(), SDDL_REVISION_1, &sd_, nullptr)) {
      // Fallback without SACL/ML if restricted token disallows setting ML
      if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
              dacl.c_str(), SDDL_REVISION_1, &sd_, nullptr)) {
        sd_ = nullptr;
        return false;
      }
    }

    sa_.nLength = sizeof(SECURITY_ATTRIBUTES);
    sa_.lpSecurityDescriptor = sd_;
    sa_.bInheritHandle = FALSE;
    valid_ = true;
    return true;
  }

  [[nodiscard]] LPSECURITY_ATTRIBUTES get() noexcept {
    return valid_ ? &sa_ : nullptr;
  }

 private:
  static std::wstring queryCurrentUserSid() {
    HANDLE rawToken = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &rawToken)) {
      return {};
    }
    UniqueHandle token(rawToken);

    DWORD needed = 0;
    GetTokenInformation(token.get(), TokenUser, nullptr, 0, &needed);
    if (needed == 0) {
      return {};
    }

    std::vector<BYTE> buffer(needed);
    if (!GetTokenInformation(token.get(), TokenUser, buffer.data(), needed, &needed)) {
      return {};
    }

    const auto* user = reinterpret_cast<const TOKEN_USER*>(buffer.data());
    LPWSTR sidStr = nullptr;
    if (!ConvertSidToStringSidW(user->User.Sid, &sidStr) || !sidStr) {
      return {};
    }
    std::wstring result(sidStr);
    LocalFree(sidStr);
    return result;
  }

  PSECURITY_DESCRIPTOR sd_ = nullptr;
  SECURITY_ATTRIBUTES sa_{};
  bool valid_ = false;
};

inline bool isCurrentProcessElevated() {
  HANDLE rawToken = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &rawToken)) {
    return false;
  }
  UniqueHandle token(rawToken);

  TOKEN_ELEVATION elevation{};
  DWORD size = 0;
  if (!GetTokenInformation(token.get(), TokenElevation, &elevation, sizeof(elevation), &size)) {
    return false;
  }
  return elevation.TokenIsElevated != 0;
}

inline bool relaunchSelfAsAdmin(HWND owner, const std::wstring& extraArgs, DWORD* outError = nullptr) {
  wchar_t exePath[32768] = {};
  const DWORD len = GetModuleFileNameW(nullptr, exePath, static_cast<DWORD>(_countof(exePath)));
  if (len == 0 || len >= _countof(exePath)) {
    if (outError) *outError = GetLastError();
    return false;
  }

  std::wstring workDir(exePath, len);
  const size_t slash = workDir.find_last_of(L"\\/");
  if (slash != std::wstring::npos) {
    workDir.resize(slash);
  }

  SHELLEXECUTEINFOW sei{};
  sei.cbSize = sizeof(sei);
  sei.fMask = SEE_MASK_FLAG_NO_UI;
  sei.hwnd = owner;
  sei.lpVerb = L"runas";
  sei.lpFile = exePath;
  sei.lpParameters = extraArgs.empty() ? nullptr : extraArgs.c_str();
  sei.lpDirectory = workDir.empty() ? nullptr : workDir.c_str();
  sei.nShow = SW_SHOWNORMAL;

  SetLastError(0);
  if (!ShellExecuteExW(&sei)) {
    if (outError) *outError = GetLastError();
    return false;
  }
  if (outError) *outError = 0;
  return true;
}

}  // namespace hkd
