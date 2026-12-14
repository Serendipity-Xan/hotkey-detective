cmake_minimum_required(VERSION 3.20)
project(HkdTester LANGUAGES CXX)

add_executable(HkdTester WIN32 src/main.cpp)

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(HKD_TESTER_NAME "hkd_tester_x64")
else()
  set(HKD_TESTER_NAME "hkd_tester_x86")
endif()

set_target_properties(HkdTester PROPERTIES
  OUTPUT_NAME "${HKD_TESTER_NAME}"
)

target_link_libraries(HkdTester PRIVATE HkdCommon user32 kernel32 shell32)
