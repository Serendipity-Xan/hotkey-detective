// Hotkey Detective Plus - Process inspection utilities
// Licensed under GPL-3.0.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cwctype>
#include <string>
#include <vector>

#include "HkdProtocol.h"
#include "SecurityUtils.h"

namespace hkd {

struct ProcessPrivilegeInfo {
  bool readable = false;
  bool elevated = false;
  bool uiAccess = false;
  DWORD integrityRid = 0;
};

inline std::wstring toLowerCopy(std::wstring s) {
  std::transform(s.begin(), s.end(), s.begin(), [](wchar_t ch) {
    return static_cast<wchar_t>(towlower(ch));
  });
  return s;
}

inline std::wstring extractFileName(const std::wstring& fullPath) {
  if (fullPath.empty()) return {};
  const size_t pos = fullPath.find_last_of(L"\\/");
  return (pos == std::wstring::npos) ? fullPath : fullPath.substr(pos + 1);
}

inline std::wstring queryProcessNameViaToolhelp(DWORD pid) {
  UniqueHandle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
  if (!snap) return {};

  PROCESSENTRY32W pe{};
  pe.dwSize = sizeof(pe);
  if (Process32FirstW(snap.get(), &pe)) {
    do {
      if (pe.th32ProcessID == pid) {
        return pe.szExeFile;
      }
    } while (Process32NextW(snap.get(), &pe));
  }
  return {};
}

inline std::wstring queryProcessPath(DWORD pid) {
  if (pid == 0) return {};

  // Use PROCESS_QUERY_LIMITED_INFORMATION so even elevated processes can be queried
  // from a standard medium-integrity host whenever permitted.
  UniqueHandle proc(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
  if (proc) {
    std::wstring buf(1024, L'\0');
    for (int attempt = 0; attempt < 3; ++attempt) {
      DWORD size = static_cast<DWORD>(buf.size());
      if (QueryFullProcessImageNameW(proc.get(), 0, buf.data(), &size)) {
        buf.resize(size);
        return buf;
      }
      if (GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
        buf.resize(buf.size() * 2);
      } else {
        break;
      }
    }
  }

  // Fallback: get bare executable name from process snapshot
  return queryProcessNameViaToolhelp(pid);
}

inline ProcessArch queryProcessArch(DWORD pid) {
  if (pid == 0) return ProcessArch::Unknown;

  UniqueHandle proc(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
  if (!proc) return ProcessArch::Unknown;

  using IsWow64Process2Fn = BOOL(WINAPI*)(HANDLE, USHORT*, USHORT*);
  static const auto pIsWow64Process2 = reinterpret_cast<IsWow64Process2Fn>(
      GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process2"));

  if (pIsWow64Process2) {
    USHORT processMachine = 0;
    USHORT nativeMachine = 0;
    if (pIsWow64Process2(proc.get(), &processMachine, &nativeMachine)) {
      if (processMachine == IMAGE_FILE_MACHINE_UNKNOWN) {
        return (nativeMachine == IMAGE_FILE_MACHINE_AMD64 || nativeMachine == IMAGE_FILE_MACHINE_ARM64)
                   ? ProcessArch::X64
                   : ProcessArch::X86;
      }
      if (processMachine == IMAGE_FILE_MACHINE_I386) {
        return ProcessArch::X86;
      }
      return ProcessArch::X64;
    }
  }

  BOOL wow64 = FALSE;
  if (IsWow64Process(proc.get(), &wow64)) {
    return wow64 ? ProcessArch::X86 : ProcessArch::X64;
  }
  return ProcessArch::Unknown;
}

inline ProcessPrivilegeInfo queryProcessPrivilegeInfo(DWORD pid) {
  ProcessPrivilegeInfo info{};
  if (pid == 0) return info;

  UniqueHandle proc(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
  if (!proc) return info;

  HANDLE rawTok = nullptr;
  if (!OpenProcessToken(proc.get(), TOKEN_QUERY, &rawTok)) {
    return info;
  }
  UniqueHandle tok(rawTok);
  info.readable = true;

  DWORD retLen = 0;
  TOKEN_ELEVATION elev{};
  if (GetTokenInformation(tok.get(), TokenElevation, &elev, sizeof(elev), &retLen)) {
    info.elevated = (elev.TokenIsElevated != 0);
  }
  DWORD uiAccess = 0;
  if (GetTokenInformation(tok.get(), TokenUIAccess, &uiAccess, sizeof(uiAccess), &retLen)) {
    info.uiAccess = (uiAccess != 0);
  }

  retLen = 0;
  GetTokenInformation(tok.get(), TokenIntegrityLevel, nullptr, 0, &retLen);
  if (retLen > 0) {
    std::vector<BYTE> ilBuf(retLen);
    if (GetTokenInformation(tok.get(), TokenIntegrityLevel, ilBuf.data(), retLen, &retLen)) {
      const auto* tml = reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(ilBuf.data());
      if (tml->Label.Sid && IsValidSid(tml->Label.Sid)) {
        const UCHAR count = *GetSidSubAuthorityCount(tml->Label.Sid);
        if (count > 0) {
          info.integrityRid = *GetSidSubAuthority(tml->Label.Sid, count - 1);
        }
      }
    }
  }
  return info;
}

// Returns a list of running well-known keyboard-hook tools strictly as advisory hints
// when WH_KEYBOARD_LL swallowing is suspected (pure user-mode cannot directly resolve
// the owner of another process's WH_KEYBOARD_LL hook).
inline std::vector<std::wstring> findSuspectedLlHookProcesses() {
  static constexpr const wchar_t* kKnownPatterns[] = {
      L"autohotkey",
      L"powertoys.keyboardmanager",
      L"powertoys.exe",
      L"pixpin",
      L"snipaste",
      L"quicker",
      L"listary",
      L"utools",
      L"ditto",
      L"sharex",
      L"keycastow",
      L"kanata",
      L"sharpkeys",
      L"windhawk",
  };

  std::vector<std::wstring> found;
  UniqueHandle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
  if (!snap) return found;

  PROCESSENTRY32W pe{};
  pe.dwSize = sizeof(pe);
  if (Process32FirstW(snap.get(), &pe)) {
    do {
      const std::wstring lower = toLowerCopy(pe.szExeFile);
      for (const wchar_t* pat : kKnownPatterns) {
        if (lower.find(pat) != std::wstring::npos) {
          const std::wstring name(pe.szExeFile);
          if (std::find(found.begin(), found.end(), name) == found.end()) {
            found.push_back(name);
          }
          break;
        }
      }
    } while (Process32NextW(snap.get(), &pe));
  }
  return found;
}

}  // namespace hkd
