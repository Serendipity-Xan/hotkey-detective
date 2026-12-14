cmake_minimum_required(VERSION 3.20)
project(HkdHelperX86 LANGUAGES CXX)

add_executable(HkdHelperX86 WIN32 src/main.cpp)

set_target_properties(HkdHelperX86 PROPERTIES
  OUTPUT_NAME "hkd_helper_x86"
)

target_link_libraries(HkdHelperX86 PRIVATE HkdCommon user32 kernel32 shell32)
target_include_directories(HkdHelperX86 PRIVATE "${CMAKE_SOURCE_DIR}/hook/include")
