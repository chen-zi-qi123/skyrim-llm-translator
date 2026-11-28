#include "SKSE/Impl/PCH.h"
#include "Settings.h"

#include <SKSE/SKSE.h>
#include <Windows.h>

namespace llmt {

namespace {
    std::string ReadStr(const std::wstring& ini, const wchar_t* sec, const wchar_t* key,
                        const std::string& def)
    {
        wchar_t buf[1024]{};
        ::GetPrivateProfileStringW(sec, key, L"", buf, 1024, ini.c_str());
        if (!buf[0]) {
            return def;
        }
        const int n = ::WideCharToMultiByte(CP_UTF8, 0, buf, -1, nullptr, 0, nullptr, nullptr);
        std::string out(n > 0 ? n - 1 : 0, '\0');
        if (n > 1) {
            ::WideCharToMultiByte(CP_UTF8, 0, buf, -1, out.data(), n, nullptr, nullptr);
        }
        return out;
    }

    int ReadInt(const std::wstring& ini, const wchar_t* sec, const wchar_t* key, int def)
    {
        return static_cast<int>(::GetPrivateProfileIntW(sec, key, def, ini.c_str()));
    }

    bool ReadBool(const std::wstring& ini, const wchar_t* sec, const wchar_t* key, bool def)
    {
        return ::GetPrivateProfileIntW(sec, key, def ? 1 : 0, ini.c_str()) != 0;
    }
}

Settings Settings::Load()
{
    Settings s;

    std::wstring dataDir = L"Data\\";
    if (auto root = SKSE::log::log_directory()) {
        // ...\Documents\My Games\Skyrim Special Edition\SKSE → 取游戏 Data 目录不可靠，
        // 这里改用相对路径（MO2 虚拟文件系统下相对 game root 有效）
    }
    const std::wstring ini = L"Data\\SKSE\\Plugins\\LLMTranslator.ini";

    s.enabled          = ReadBool(ini, L"General", L"Enabled", true);
    s.strictGuard      = ReadBool(ini, L"General", L"StrictGuard", true);
    s.maxSourceLength  = static_cast<size_t>(ReadInt(ini, L"General", L"MaxSourceLength", 800));
    s.blacklistPath    = ReadStr(ini, L"General", L"BlacklistFile",
                                 "Data\\SKSE\\Plugins\\LLMTranslator\\blacklist.txt");
    s.databasePath     = L"Data\\SKSE\\Plugins\\LLMTranslator\\translations.sktr";
    s.diagnostics      = ReadBool(ini, L"Diagnostics", L"Enabled", true);
    s.diagnosticsMax   = static_cast<size_t>(ReadInt(ini, L"Diagnostics", L"MaxEntries", 5000));
    s.diagnosticsPath  = L"Data\\SKSE\\Plugins\\LLMTranslator\\untranslated.tsv";

    s.client.targetLang  = ReadStr(ini, L"Target", L"Language", "zh-CN");
    s.client.endpoint    = ReadStr(ini, L"LLM", L"Endpoint", s.client.endpoint);
    s.client.apiKey      = ReadStr(ini, L"LLM", L"ApiKey", s.client.apiKey);
    s.client.model       = ReadStr(ini, L"LLM", L"Model", s.client.model);
    s.client.timeoutMs   = ReadInt(ini, L"LLM", L"TimeoutMs", s.client.timeoutMs);
    s.client.maxRetries  = ReadInt(ini, L"LLM", L"MaxRetries", s.client.maxRetries);
    s.client.workers     = ReadInt(ini, L"LLM", L"Workers", s.client.workers);
    s.client.maxInflight = ReadInt(ini, L"LLM", L"MaxInflight", s.client.maxInflight);
    s.client.systemPrompt = ReadStr(ini, L"LLM", L"SystemPrompt", "");

    SKSE::log::info("[settings] enabled={} lang={} model={} workers={}",
                    s.enabled, s.client.targetLang, s.client.model, s.client.workers);
    return s;
}

} // namespace llmt
