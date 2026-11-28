#include "SKSE/Impl/PCH.h"
#include "Settings.h"

#include <SKSE/SKSE.h>
#include <Windows.h>

#include "core/IniUtil.h"

namespace llmt {

namespace {
    constexpr const wchar_t* kIniPath = L"Data\\SKSE\\Plugins\\LLMTranslator.ini";

    bool FileExists(const std::wstring& a_path)
    {
        const DWORD attr = ::GetFileAttributesW(a_path.c_str());
        return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
    }
}

bool Settings::Validate(Settings& s)
{
    if (s.client.targetLang.empty()) {
        s.error = "配置缺少 [Target] Language，插件不会工作";
        return false;
    }
    if (s.client.endpoint.empty()) {
        s.error = "配置缺少 [LLM] Endpoint，插件不会工作";
        return false;
    }
    if (s.client.model.empty()) {
        s.error = "配置缺少 [LLM] Model，插件不会工作";
        return false;
    }
    if (s.client.workers < 1) {
        s.warnings.emplace_back("[LLM] Workers < 1，已按 1 处理");
        s.client.workers = 1;
    }
    if (s.client.maxInflight < 1) {
        s.client.maxInflight = 1;
    }
    if (!FileExists(s.databasePath)) {
        s.warnings.emplace_back("未找到翻译库，仅运行时学习；请用 tools/make_db.py 生成");
    }
    return true;
}

Settings Settings::Load()
{
    using namespace llmt::core;

    Settings s;
    const std::wstring ini{ kIniPath };

    if (!FileExists(ini)) {
        s.ok    = false;
        s.error = "未找到配置文件 Data\\SKSE\\Plugins\\LLMTranslator.ini";
        return s;
    }

    s.enabled         = IniGetBool(ini, L"General", L"Enabled", true);
    s.strictGuard     = IniGetBool(ini, L"General", L"StrictGuard", true);
    s.enableHook       = IniGetBool(ini, L"General", L"EnableHook", false);
    s.enableFormRename = IniGetBool(ini, L"General", L"EnableFormRename", true);
    s.maxSourceLength = static_cast<size_t>(IniGetInt(ini, L"General", L"MaxSourceLength", 800));
    s.blacklistPath   = IniGetString(ini, L"General", L"BlacklistFile");

    s.client.targetLang   = IniGetString(ini, L"Target", L"Language");
    s.client.endpoint     = IniGetString(ini, L"LLM", L"Endpoint");
    s.client.model        = IniGetString(ini, L"LLM", L"Model");
    s.client.apiKey       = IniGetString(ini, L"LLM", L"ApiKey");
    s.client.timeoutMs    = IniGetInt(ini, L"LLM", L"TimeoutMs", 2000);
    s.client.maxRetries   = IniGetInt(ini, L"LLM", L"MaxRetries", 2);
    s.client.workers      = IniGetInt(ini, L"LLM", L"Workers", 2);
    s.client.maxInflight  = IniGetInt(ini, L"LLM", L"MaxInflight", 8);
    s.client.systemPrompt = IniGetString(ini, L"LLM", L"SystemPrompt");

    s.databasePath = ResolveDataPath(
        IniGetWide(ini, L"Cache", L"Database", L"SKSE\\Plugins\\LLMTranslator\\translations.sktr"));
    s.persistLearned       = IniGetBool(ini, L"Cache", L"PersistLearned", true);
    s.learnedPath          = ResolveDataPath(
        IniGetWide(ini, L"Cache", L"LearnedFile", L"SKSE\\Plugins\\LLMTranslator\\learned.tsv"));
    s.maxLearnedPerSession = static_cast<size_t>(IniGetInt(ini, L"Cache", L"MaxLearnedPerSession", 500));

    s.diagnostics     = IniGetBool(ini, L"Diagnostics", L"Enabled", true);
    s.diagnosticsMax  = static_cast<size_t>(IniGetInt(ini, L"Diagnostics", L"MaxEntries", 5000));
    s.diagnosticsPath = L"Data\\SKSE\\Plugins\\LLMTranslator\\untranslated.tsv";

    s.ok = Validate(s);
    return s;
}

} // namespace llmt
