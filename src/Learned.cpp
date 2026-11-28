#include "SKSE/Impl/PCH.h"
#include "Learned.h"

#include <SKSE/SKSE.h>
#include <Windows.h>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

namespace llmt {

namespace {
    std::shared_mutex                                  g_rw;
    std::unordered_map<std::string, std::string>       g_map;
    std::mutex                                         g_qmtx;
    std::vector<std::string>                           g_queue;     // 待追加的 TSV 行
    std::wstring                                       g_path;
    size_t                                             g_max = 500;
    size_t                                             g_added = 0;
    bool                                               g_enabled = true;

    // TSV 单行转义：\ -> \\, 制表 -> \t, 换行 -> \n
    std::string Escape(std::string_view s)
    {
        std::string o;
        o.reserve(s.size() + 8);
        for (char c : s) {
            switch (c) {
            case '\\': o += "\\\\"; break;
            case '\t': o += "\\t"; break;
            case '\n': o += "\\n"; break;
            case '\r': break;
            default: o += c;
            }
        }
        return o;
    }

    std::string Unescape(std::string_view s)
    {
        std::string o;
        o.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '\\' && i + 1 < s.size()) {
                switch (s[++i]) {
                case 't': o += '\t'; break;
                case 'n': o += '\n'; break;
                case '\\': o += '\\'; break;
                default: o += s[i];
                }
            } else {
                o += s[i];
            }
        }
        return o;
    }

    void FlushLocked()
    {
        if (g_queue.empty() || g_path.empty()) {
            return;
        }
        std::string blob;
        for (auto& l : g_queue) {
            blob += l;
            blob += '\n';
        }
        g_queue.clear();

        HANDLE h = ::CreateFileW(g_path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                                 OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            SKSE::log::warn("[learned] cannot append to {}",
                            std::string(g_path.begin(), g_path.end()));
            return;
        }
        DWORD written = 0;
        ::WriteFile(h, blob.data(), static_cast<DWORD>(blob.size()), &written, nullptr);
        ::CloseHandle(h);
    }
}

bool Learned::Enabled() { return g_enabled; }
size_t Learned::Count()
{
    std::shared_lock l{ g_rw };
    return g_map.size();
}

void Learned::Init(const std::wstring& a_path, size_t a_maxPerSession, bool a_enabled)
{
    g_path    = a_path;
    g_max     = a_maxPerSession ? a_maxPerSession : 500;
    g_enabled = a_enabled;
}

void Learned::Load()
{
    if (g_path.empty()) {
        return;
    }
    HANDLE h = ::CreateFileW(g_path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        SKSE::log::info("[learned] no learned file yet");
        return;
    }
    LARGE_INTEGER size{};
    ::GetFileSizeEx(h, &size);
    std::string blob(static_cast<size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    ::ReadFile(h, blob.data(), static_cast<DWORD>(blob.size()), &read, nullptr);
    ::CloseHandle(h);
    blob.resize(read);

    size_t n = 0;
    size_t pos = 0;
    while (pos < blob.size()) {
        auto nl = blob.find('\n', pos);
        if (nl == std::string::npos) {
            nl = blob.size();
        }
        std::string_view line{ blob.data() + pos, nl - pos };
        pos = nl + 1;
        if (line.empty()) {
            continue;
        }
        auto tab = line.find('\t');
        if (tab == std::string_view::npos) {
            continue;
        }
        auto src = Unescape(line.substr(0, tab));
        auto dst = Unescape(line.substr(tab + 1));
        if (!src.empty() && !dst.empty()) {
            g_map.emplace(std::move(src), std::move(dst));
            ++n;
        }
    }
    SKSE::log::info("[learned] loaded {} entries from {}",
                    n, std::string(g_path.begin(), g_path.end()));
}

bool Learned::Find(std::string_view a_src, std::string& a_out)
{
    std::shared_lock l{ g_rw };
    auto it = g_map.find(std::string{ a_src });
    if (it == g_map.end()) {
        return false;
    }
    a_out = it->second;
    return true;
}

void Learned::Add(std::string_view a_src, std::string_view a_dst)
{
    if (!g_enabled || a_src.empty() || a_dst.empty() || a_src == a_dst) {
        return;
    }
    {
        std::unique_lock l{ g_rw };
        if (g_map.contains(std::string{ a_src })) {
            return;
        }
        if (g_added >= g_max) {
            return;                                  // 单次运行上限
        }
        g_map.emplace(std::string{ a_src }, std::string{ a_dst });
        ++g_added;
    }
    {
        std::scoped_lock q{ g_qmtx };
        g_queue.push_back(Escape(a_src) + '\t' + Escape(a_dst));
        if (g_queue.size() >= 32) {
            FlushLocked();
        }
    }
    SKSE::log::debug("[learned] + {} -> {}", a_src, a_dst);
}

void Learned::Flush()
{
    std::scoped_lock q{ g_qmtx };
    FlushLocked();
}

} // namespace llmt
