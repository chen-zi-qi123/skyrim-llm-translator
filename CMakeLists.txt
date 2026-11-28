cmake_minimum_required(VERSION 3.24)

# ---------------------------------------------------------------------------
# 依赖：CommonLibSSE-NG 作为子模块（git submodule update --init --recursive）
#       spdlog/fmt 由 vcpkg manifest 拉取
# ---------------------------------------------------------------------------
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE AND DEFINED ENV{VCPKG_ROOT})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE STRING "")
endif()

project(LLMTranslator LANGUAGES CXX)

# SKSE 插件必须自包含：静态链接 CRT 与依赖库，
# 否则别的 mod 带的 spdlog.dll / fmt.dll 会造成版本冲突或直接加载失败
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "" FORCE)

# CLSSE-NG 自己会拒绝构建测试；插件项目不需要 Catch2
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)   # 只做 SE/AE 时关掉，省一半编译

set(CLSSE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/extern/CommonLibSSE-NG")
if(NOT EXISTS "${CLSSE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
        "缺少 CommonLibSSE-NG。请执行:\n"
        "  git submodule update --init --recursive\n"
        "或手动把仓库放到 extern/CommonLibSSE-NG")
endif()
add_subdirectory("${CLSSE_DIR}" clsse)

# vcpkg 装好的依赖（CLSSE-NG 只在自己的目录里 find_package，这里是独立作用域）
find_package(spdlog CONFIG REQUIRED)
find_package(fmt CONFIG REQUIRED)

add_library(LLMTranslator SHARED
    src/main.cpp
    src/Hook.cpp
    src/FormNames.cpp
    src/Diagnostics.cpp
    src/Learned.cpp
    src/Notify.cpp
    src/Cache.cpp
    src/Client.cpp
    src/Guard.cpp
    src/Settings.cpp
)

target_include_directories(LLMTranslator PRIVATE src)

# Windows.h 的 min/max 宏会撞 CLSSE 的 std::min/max
target_compile_definitions(LLMTranslator PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)

target_link_libraries(LLMTranslator PRIVATE
    CommonLibSSE::CommonLibSSE
    spdlog::spdlog
    winhttp
)

# CLSSE-NG 的头文件不自带 include，必须让编译器用 C++23 且放宽标准一致性
target_compile_options(LLMTranslator PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/std:c++latest /Zc:__cplusplus /permissive- /EHsc /utf-8>)

set_target_properties(LLMTranslator PROPERTIES PREFIX "" OUTPUT_NAME "LLMTranslator")

install(TARGETS LLMTranslator DESTINATION "SKSE/Plugins")
install(FILES config/LLMTranslator.ini DESTINATION "SKSE/Plugins")

if(DEFINED ENV{SKYRIM_DIR})
    add_custom_command(TARGET LLMTranslator POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:LLMTranslator>
                "$ENV{SKYRIM_DIR}/Data/SKSE/Plugins/")
endif()
