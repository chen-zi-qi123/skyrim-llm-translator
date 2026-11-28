cmake_minimum_required(VERSION 3.20)
project(llmt_selftest LANGUAGES CXX)

# 自测只依赖纯 Win32，不引入 SKSE / vcpkg，构建瞬间完成
add_executable(selftest selftest.cpp)
target_include_directories(selftest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
target_compile_features(selftest PRIVATE cxx_std_20)
if(MSVC)
    target_compile_options(selftest PRIVATE /utf-8 /W4 /EHsc)
else()
    target_compile_options(selftest PRIVATE -Wall -Wextra)
endif()
