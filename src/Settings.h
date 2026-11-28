#pragma once
#include "Client.h"
#include <string>
#include <vector>

namespace llmt {

struct Settings {
    // 配置是否可用。false 时 error 里说明原因，插件不会安装钩子。
    bool                     ok = false;
    std::string              error;
    std::vector<std::string> warnings;   // 非致命问题（如缺翻译库）

    bool         enabled = true;
    bool         enableHook = false;        // 默认关：vtable 钩子风险最高
    bool         enableFormRename = true;   // 表单改名：无钩子，风险低
    bool         strictGuard = true;
    size_t       maxSourceLength = 800;
    std::string  blacklistPath;
    std::wstring databasePath;
    bool         diagnostics = true;
    std::wstring diagnosticsPath;
    size_t       diagnosticsMax = 5000;
    bool         persistLearned = true;
    std::wstring learnedPath;
    size_t       maxLearnedPerSession = 500;
    ClientConfig client;

    static Settings Load();

private:
    static bool Validate(Settings& s);
};

} // namespace llmt
