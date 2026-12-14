// Hotkey Detective Plus - Safe Shutdown & Unload Progress Dialog
// Licensed under GPL-3.0.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "HookEngine.h"

namespace hkd {

class CloseDialog final {
 public:
  static void showAndUnload(HINSTANCE hInstance, HWND owner, HookEngine& engine);
};

}  // namespace hkd
