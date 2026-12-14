cmake_minimum_required(VERSION 3.20)
project(HkdCommon LANGUAGES CXX)

add_library(HkdCommon INTERFACE)
target_include_directories(HkdCommon INTERFACE include)
target_link_libraries(HkdCommon INTERFACE advapi32 user32 kernel32 shell32)
