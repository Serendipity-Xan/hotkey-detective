cmake_minimum_required(VERSION 3.20)
project(HkdHook LANGUAGES CXX)

add_library(HkdHook SHARED src/HkdHook.cpp)

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(HKD_HOOK_OUTPUT_NAME "hkd_hook_x64")
else()
  set(HKD_HOOK_OUTPUT_NAME "hkd_hook_x86")
endif()

set_target_properties(HkdHook PROPERTIES
  OUTPUT_NAME "${HKD_HOOK_OUTPUT_NAME}"
  PREFIX ""
)

target_compile_definitions(HkdHook PRIVATE HKD_HOOK_EXPORTS)
target_include_directories(HkdHook PUBLIC include)
target_link_libraries(HkdHook PRIVATE HkdCommon user32 kernel32)
