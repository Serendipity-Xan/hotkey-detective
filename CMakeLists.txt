cmake_minimum_required(VERSION 3.20)
cmake_policy(SET CMP0091 NEW)

project(HotkeyDetectivePlus VERSION 2.0.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static CRT (/MT) for zero VC++ redistributable runtime dependency
if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_compile_options(/utf-8 /W4 /EHsc)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()

add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)

option(HKD_BUILD_DETECTIVE "Build main x64 GUI application" ON)
option(HKD_BUILD_HELPER_X86 "Build x86 background helper" ON)
option(HKD_BUILD_TESTER "Build test fixture executable" ON)

add_subdirectory(common)
add_subdirectory(hook)

if(CMAKE_SIZEOF_VOID_P EQUAL 4 AND HKD_BUILD_HELPER_X86 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/helper_x86/CMakeLists.txt")
  add_subdirectory(helper_x86)
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND HKD_BUILD_DETECTIVE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/detective/CMakeLists.txt")
  add_subdirectory(detective)
endif()

if(HKD_BUILD_TESTER AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tester/CMakeLists.txt")
  add_subdirectory(tester)
endif()
