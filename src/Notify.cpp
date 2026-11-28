#include "SKSE/Impl/PCH.h"
#include "Notify.h"

#include <RE/M/Misc.h>
#include <SKSE/SKSE.h>
#include <SKSE/Interfaces.h>
#include <deque>
#include <mutex>
#include <set>
#include <vector>

namespace llmt {

namespace {
    std::mutex               g_mtx;
    std::set<std::string>    g_shown;      // 已播过的（去重）
    std::deque<std::string>  g_pending;    // 待播
    size_t                   g_max = 10;
    size_t                   g_count = 0;
}

void Notify::Init(size_t a_maxPerSession)
{
    std::scoped_lock l{ g_mtx };
    g_max = a_maxPerSession ? a_maxPerSession : 10;
    g_count = 0;
    g_shown.clear();
    g_pending.clear();
}

size_t Notify::Shown()
{
    std::scoped_lock l{ g_mtx };
    return g_count;
}

size_t Notify::Pending()
{
    std::scoped_lock l{ g_mtx };
    return g_pending.size();
}

namespace {
    // 通过 SKSE 的任务队列，在「主线程两次帧之间」执行，避免在 Translate 里重入
    void SchedulePump()
    {
        if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask([] { Notify::Pump(); });
        }
    }
}

void Notify::Show(std::string_view a_text)
{
    if (a_text.empty()) {
        return;
    }
    {
        std::scoped_lock l{ g_mtx };
    if (g_count + g_pending.size() >= g_max) {
        return;
    }
    if (!g_shown.emplace(a_text).second) {
        return;                              // 同一条只入队一次
    }
    g_pending.emplace_back(a_text);
    }                                        // 释放锁后再排队
    SchedulePump();
}

void Notify::Error(std::string_view a_text)
{
    SKSE::log::error("[notice] {}", a_text);
    std::string msg = "LLMTranslator: ";
    msg.append(a_text);
    Show(msg);
}

void Notify::Pump()
{
    if (g_pending.empty()) {
        return;                              // 热路径快速返回
    }
    std::vector<std::string> batch;
    {
        std::scoped_lock l{ g_mtx };
        while (!g_pending.empty()) {
            batch.push_back(std::move(g_pending.front()));
            g_pending.pop_front();
            ++g_count;
        }
    }
    for (auto& m : batch) {
        // 只有主线程走到这里，DebugNotification 才是安全的
        RE::DebugNotification(m.c_str());
    }
}

} // namespace llmt
