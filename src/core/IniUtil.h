#pragma once
// 纯 Win32、无 SKSE 依赖的 ini 读写工具 —— 便于脱离游戏做单元测试。
// 曾经的坑：GetPrivateProfileIntW 会把 "true" 解析成 0，必须自己按字符串判断。
#include <string>
#include <string_view>
#include <cwctype>
#include <Windows.h>

namespace llmt::core {

inline std::string Trim(std::string_view s)
{
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return std::string{ s.substr(b, e - b) };
}

inline std::string ToLower(std::string s)
{
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// "true"/"1"/"yes"/"on" → true，其它 → false。空串返回 def。
inline bool ParseBool(std::string_view v, bool def)
{
    auto t = ToLower(Trim(v));
    if (t.empty()) return def;
    return t == "true" || t == "1" || t == "yes" || t == "on";
}

// ini 中的路径按「相对 Data 目录」解释：
//   SKSE\Plugins\x.sktr     → Data\SKSE\Plugins\x.sktr
//   绝对路径 / 已带 Data\    → 原样返回
inline std::wstring ResolveDataPath(std::wstring a_path)
{
    if (a_path.empty()) return a_path;
    if (a_path.find(L':') != std::wstring::npos) return a_path;
    if (a_path.size() >= 5 && _wcsnicmp(a_path.c_str(), L"Data", 4) == 0 &&
        (a_path[4] == L'\\' || a_path[4] == L'/')) {
        return a_path;
    }
    while (!a_path.empty() && (a_path.front() == L'\\' || a_path.front() == L'/')) {
        a_path.erase(a_path.begin());
    }
    return L"Data\\" + a_path;
}

inline std::string IniGetString(const std::wstring& a_ini, const wchar_t* a_sec,
                                const wchar_t* a_key, std::string_view a_def = {})
{
    wchar_t buf[2048]{};
    ::GetPrivateProfileStringW(a_sec, a_key, L"", buf, 2048, a_ini.c_str());
    if (!buf[0]) return std::string{ a_def };
    int n = ::WideCharToMultiByte(CP_UTF8, 0, buf, -1, nullptr, 0, nullptr, nullptr);
    std::string out(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) ::WideCharToMultiByte(CP_UTF8, 0, buf, -1, out.data(), n, nullptr, nullptr);
    return out;
}

inline std::wstring IniGetWide(const std::wstring& a_ini, const wchar_t* a_sec,
                               const wchar_t* a_key, const wchar_t* a_def)
{
    wchar_t buf[2048]{};
    ::GetPrivateProfileStringW(a_sec, a_key, a_def, buf, 2048, a_ini.c_str());
    return buf;
}

inline int IniGetInt(const std::wstring& a_ini, const wchar_t* a_sec,
                     const wchar_t* a_key, int a_def)
{
    return static_cast<int>(::GetPrivateProfileIntW(a_sec, a_key, a_def, a_ini.c_str()));
}

inline bool IniGetBool(const std::wstring& a_ini, const wchar_t* a_sec,
                       const wchar_t* a_key, bool a_def)
{
    return ParseBool(IniGetString(a_ini, a_sec, a_key), a_def);
}

} // namespace llmt::core
