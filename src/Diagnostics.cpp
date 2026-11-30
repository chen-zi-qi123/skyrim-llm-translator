#include "SKSE/Impl/PCH.h"
#include "Diagnostics.h"

#include <SKSE/SKSE.h>
#include <Windows.h>
#include <chrono>
#include <mutex>
#include <unordered_map>
#include <set>
#include <vector>

namespace llmt {

namespace {
    std::mutex               g_mtx;
// 采样用：同一串在窗口期内只记一条，避免「11:58 AM」这种每帧都写
std::unordered_map<std::string, std::int64_t> g_lastSeen;
constexpr std::int64_t   kSampleWindowMs = 3000;
    std::set<std::string>    g_seen;        // 去重
    std::vector<std::string> g_pending;     // 待落盘
    std::wstring             g_path;
    size_t                   g_max = 5000;
    size_t                   g_hits = 0;
    size_t                   g_misses = 0;

    void FlushLocked()
    {
        if (g_pending.empty() || g_path.empty()) {
            return;
        }
        std::string blob;
        for (auto& line : g_pending) {
            blob += line;
            blob += '\n';
        }
        g_pending.clear();

        HANDLE h = ::CreateFileW(g_path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                                 OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            SKSE::log::warn("[diag] cannot open {} for append", std::string(g_path.begin(), g_path.end()));
            return;
        }
        DWORD written = 0;
        ::WriteFile(h, blob.data(), static_cast<DWORD>(blob.size()), &written, nullptr);
        ::CloseHandle(h);
    }
}

void Diagnostics::Init(const std::wstring& a_path, size_t a_maxEntries)
{
    std::scoped_lock l{ g_mtx };
    g_path = a_path;
    g_max  = a_maxEntries ? a_maxEntries : 5000;
    SKSE::log::info("[diag] untranslated list -> {}",
                    std::string(g_path.begin(), g_path.end()));
}

void Diagnostics::Miss(std::string_view a_text, const char* a_source)
{
    std::scoped_lock l{ g_mtx };
    ++g_misses;
    if (g_seen.size() >= g_max) {
        return;
    }
    std::string key{ a_text };
    if (!g_seen.insert(key).second) {
        // 已记录过的串：3 秒内不重复写盘/入内存，减少锁占用与文件压力
        const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now().time_since_epoch())
                             .count();
        auto it = g_lastSeen.find(key);
        if (it != g_lastSeen.end() && now - it->second < kSampleWindowMs) {
            return;
        }
        if (g_lastSeen.size() > 512) {
            g_lastSeen.clear();
        }
        g_lastSeen[key] = now;
        return;
    }
    std::string line;
    line.reserve(key.size() + 16);
    line.append(a_source ? a_source : "?");
    line.push_back('\t');
    line.append(key);
    g_pending.push_back(std::move(line));
    if (g_pending.size() >= 64) {
        FlushLocked();
    }
}

void Diagnostics::Hit()
{
    std::scoped_lock l{ g_mtx };
    ++g_hits;
}

void Diagnostics::Flush()
{
    std::scoped_lock l{ g_mtx };
    FlushLocked();
}

void Diagnostics::Stats(size_t& a_hit, size_t& a_miss)
{
    std::scoped_lock l{ g_mtx };
    a_hit  = g_hits;
    a_miss = g_misses;
}

} // namespace llmt
