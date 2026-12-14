// Hotkey Detective Plus - Hook DLL public exports
// Original work: Copyright (C) 2021 Krzysztof "Itachi" Bąk (ITachiLab/hotkey-detective, GPL-3.0)
// Modified for Hotkey Detective Plus on 2026-12-14. Licensed under GPL-3.0.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef HKD_HOOK_EXPORTS
#define HKD_HOOK_API __declspec(dllexport)
#else
#define HKD_HOOK_API __declspec(dllimport)
#endif

using HkdSetupHookFn = HHOOK(__cdecl*)(int hookType);
using HkdRemoveHookFn = BOOL(__cdecl*)(HHOOK hookHandle);
using HkdGetHookArchFn = uint32_t(__cdecl*)(void);

HKD_HOOK_API HHOOK __cdecl hkdSetupHook(int hookType);
HKD_HOOK_API BOOL __cdecl hkdRemoveHook(HHOOK hookHandle);
HKD_HOOK_API uint32_t __cdecl hkdGetHookArch(void);

#ifdef __cplusplus
}
#endif
