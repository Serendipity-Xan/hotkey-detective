cmake_minimum_required(VERSION 3.20)
project(HotkeyDetectivePlusApp LANGUAGES CXX RC)

# Compile UTF-8 resource scripts cleanly with rc.exe
if(MSVC)
  set(CMAKE_RC_FLAGS "${CMAKE_RC_FLAGS} /c65001")
endif()

add_executable(HotkeyDetectivePlus WIN32
  app.manifest
  res/app.rc
  src/StagingManager.cpp
  src/HookEngine.cpp
  src/HotkeyProber.cpp
  src/LlKeyboardMonitor.cpp
  src/HotkeyTable.cpp
  src/ProberView.cpp
  src/CloseDialog.cpp
  src/MainWindow.cpp
  src/main.cpp
)

set_target_properties(HotkeyDetectivePlus PROPERTIES
  OUTPUT_NAME "HotkeyDetectivePlus"
)

target_include_directories(HotkeyDetectivePlus PRIVATE
  include
  res
  "${CMAKE_SOURCE_DIR}/hook/include"
)

target_link_libraries(HotkeyDetectivePlus PRIVATE
  HkdCommon
  comctl32
  comdlg32
  dwmapi
  ole32
  shell32
  user32
  gdi32
  advapi32
)
