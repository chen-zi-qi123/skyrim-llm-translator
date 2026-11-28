# 构建指南

本文件记录**实测通过**的环境配置（2026-11-28，Windows 10 LTSC 19044 + MSVC 14.44）。

---

## 一、最简单的方式：用 CI 的产物

不想装环境？不用装。

1. Fork 本仓库
2. 改代码，提交 PR / push
3. 打开 **Actions → build → 最新一次运行 → Artifacts**
4. 下载 `LLMTranslator-<sha>.zip`，里面就是编译好的 DLL

GitHub 的 `windows-latest` 自带 MSVC 2022 + Windows SDK，**本地零配置**。

---

## 二、本地构建（完整步骤）

### 0. 取得源码

```powershell
git clone https://github.com/chen-zi-qi123/skyrim-llm-translator
cd skyrim-llm-translator
```

不需要 `--recursive`：CommonLibSSE-NG 没做成 submodule，第 4 步用 zip 方式获取更稳。

### 1. Visual Studio 2022 生成工具

```powershell
winget install --id Microsoft.VisualStudio.2022.BuildTools `
  --accept-package-agreements --accept-source-agreements `
  --override "--wait --quiet --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
```

> 需管理员权限（UAC）。安装约 3~5 GB。
> 装完应存在：
> `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.4x.x`
> 以及 `C:\Program Files (x86)\Windows Kits\10\Include\<SDK 版本，如 10.0.26100.0>`

### 2. CMake + Ninja（用户级，无需管理员）

```powershell
winget install --id Kitware.CMake  --scope user --silent --accept-package-agreements --accept-source-agreements
winget install --id Ninja-build.Ninja --scope user --silent --accept-package-agreements --accept-source-agreements
```

装完**重开一个终端**，`cmake --version` 能输出版本即可。

### 3. vcpkg

```powershell
git clone --depth 1 https://github.com/microsoft/vcpkg.git D:\dev\vcpkg
D:\dev\vcpkg\bootstrap-vcpkg.bat -disableMetrics
setx VCPKG_ROOT D:\dev\vcpkg
```

### 4. CommonLibSSE-NG（子模块）

```powershell
git submodule update --init --recursive
```

若子模块拉取失败（公司/校园网），可手动下载：

```powershell
# 放在仓库根目录执行；直连 codeload 通常比 git clone 稳
curl.exe -L -o clsse.zip https://codeload.github.com/CharmedBaryon/CommonLibSSE-NG/zip/refs/heads/main
# 解压后放到 extern/CommonLibSSE-NG
```

### 5. 编译

```powershell
cmake -B build -S . `
  -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-windows `
  -DCMAKE_BUILD_TYPE=Release

cmake --build build --config Release --parallel
```

产物：`build/Release/LLMTranslator.dll`
（同目录还会有 `spdlog.dll` / `fmt.dll`，**必须一起丢进 `Data\SKSE\Plugins\`**）

---

## 三、已知坑（都踩过并解决）

### ① `Your Windows doesn't fully support CET`

**现象**：vcpkg 在装包时崩，报 `powershell-core-*.exe ... Your Windows doesn't fully support CET`。

**原因**：vcpkg 会自动下载 PowerShell 7.6（基于 .NET 8），而 .NET 8 要求 **Intel CET**，
Windows 10 低于 19045 / 未打全补丁的机器不支持。PowerShell 7.4 起同样受影响。

**解决**：放一个 **PowerShell 7.2 LTS**（.NET 6，无 CET 要求）到 vcpkg 期望的位置：

```powershell
$dst = "$env:VCPKG_ROOT\downloads\tools\powershell-core-7.6.10-windows"
New-Item -ItemType Directory -Force $dst | Out-Null
curl.exe -L -o pwsh.zip https://github.com/PowerShell/PowerShell/releases/download/v7.2.24/PowerShell-7.2.24-win-x64.zip
Expand-Archive pwsh.zip -DestinationPath $dst -Force
& "$dst\pwsh.exe" --version    # 应输出 PowerShell 7.2.24
```

vcpkg 只校验 `pwsh --version` 能否执行，不校验具体版本，所以这样能过。

### ② `std::size_t is not a member of std` / `std::strong_ordering 未声明`

**原因**：CLSSE-NG 的头文件（如 `REL/Version.h`）**不写 include**，依赖使用方先包含 PCH。

**解决**：插件源文件第一行必须是

```cpp
#include "SKSE/Impl/PCH.h"
```

之后再 `#include <RE/Skyrim.h>` / `<SKSE/SKSE.h>`。

### ③ CMake 生成了工程但编译不进去新加的编译选项

**原因**：改了 `CMakeLists.txt` 后只跑了 `cmake --build`，没有重新 configure。

**解决**：**先 configure 再 build**，或直接删 `build/` 重来。

### ④ `Could not find a package configuration file provided by "spdlog"`

**原因**：项目的 `vcpkg.json` 没声明依赖，manifest 模式下不会装。

**解决**：

```json
{ "name": "skyrim-llm-translator", "version-string": "0.1.0",
  "dependencies": [ "spdlog" ] }
```

### ⑤ 链接时缺 `__std_*` 符号 / C++23 特性不识别

**解决**：必须给 MSVC 显式加 `/std:c++latest`（`CMAKE_CXX_STANDARD 23` 在部分 CMake 版本上只映射到 `/std:c++20`）：

```cmake
target_compile_options(target PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/std:c++latest /Zc:__cplusplus /permissive->)
```

---

## 四、验证是否装好

一条命令自检：

```powershell
cl 2>&1 | Select-Object -First 1          # 需在 VS 开发者命令行里
cmake --version | Select-Object -First 1
ninja --version
$env:VCPKG_ROOT\vcpkg.exe version
```

全都有输出 = 环境就绪。

本项目在本机实测结论（2026-11-28）：

```
MSVC      14.44.35207
Windows SDK 10.0.26100.0
CMake     4.4.4
Ninja     已装
vcpkg     2026-10-29
CLSSE-NG  3.7.0
→ CommonLibSSE.lib 编译成功，TestPlugin.dll 330,752 字节
```

### ⑥ `REX::W32::MAX_PATH` / `MEM_RELEASE` 报"非法标记"

**现象**：编译到 CLSSE 头文件时报 `C2589: "常数": "::" 右边的非法标记`。

**原因**：`<Windows.h>` 定义了同名宏（`MAX_PATH` = 260、`MEM_RELEASE` = 0x8000），
把 `REX::W32::MAX_PATH` 展开成 `REX::W32::260`。

**解决**：**CLSSE 头必须写在 `<Windows.h>` 之前**，并全局定义 `NOMINMAX`：

```cmake
target_compile_definitions(target PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
```

```cpp
#include "SKSE/Impl/PCH.h"
#include <RE/B/BSScaleformTranslator.h>   // ← CLSSE 先
#include <SKSE/SKSE.h>
#include "Util.h"            // ← 内含 <Windows.h>，放后面
```

### ⑦ 链接成功但 DLL 没更新

**原因**：只跑 `cmake --build` 而 `CMakeLists.txt` 改过，工程文件没重新生成。

**解决**：先 `cmake -B build -S .`（重新 configure），再 build。
