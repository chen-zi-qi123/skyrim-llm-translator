#include "SKSE/Impl/PCH.h"
#include "Client.h"

#include <SKSE/SKSE.h>

namespace llmt {

Client::Client(ClientConfig a_cfg, Callback a_cb) : cfg_(std::move(a_cfg)), cb_(std::move(a_cb))
{
    for (int i = 0; i < cfg_.workers; ++i) {
        workers_.emplace_back([this] { WorkerLoop(); });
    }
}

Client::~Client()
{
    stop_.store(true);
    cv_.notify_all();
    for (auto& t : workers_) {
        if (t.joinable()) {
            t.join();
        }
    }
}

void Client::Submit(const std::string& a_source)
{
    std::scoped_lock l{ mtx_ };
    if (static_cast<int>(inFlight_.size()) >= cfg_.maxInflight) {
        return;
    }
    if (std::find(queue_.begin(), queue_.end(), a_source) != queue_.end() ||
        std::find(inFlight_.begin(), inFlight_.end(), a_source) != inFlight_.end()) {
        return;
    }
    queue_.push_back(a_source);
    cv_.notify_one();
}

void Client::WorkerLoop()
{
    while (!stop_.load()) {
        std::string job;
        {
            std::unique_lock l{ mtx_ };
            cv_.wait(l, [this] { return stop_.load() || !queue_.empty(); });
            if (stop_.load()) {
                return;
            }
            job = std::move(queue_.front());
            queue_.pop_front();
            inFlight_.push_back(job);
        }

        std::string out;
        if (Post(job, out) && !out.empty()) {
            cb_(job, out);
        }

        {
            std::scoped_lock l{ mtx_ };
            std::erase(inFlight_, job);
        }
    }
}

bool Client::Post(const std::string&, std::string&)
{
    // TODO(phase-2): WinHTTP 同步 POST（在 worker 线程里跑，不阻塞渲染）
    return false;
}

std::string Client::BuildPrompt(const std::string& a_source) const
{
    // 提示词统一用英文，兼容所有模型；目标语言作为变量注入
    if (!cfg_.systemPrompt.empty()) {
        auto p = cfg_.systemPrompt;
        if (auto pos = p.find("{targetLang}"); pos != std::string::npos) {
            p.replace(pos, 12, cfg_.targetLang);
        }
        return p + "\n\n" + a_source;
    }
    return "Translate the following game UI string into " + cfg_.targetLang +
           ".\nOutput ONLY the translation, no quotes, no explanation.\n"
           "Preserve \\n escapes and %s / {0} placeholders verbatim.\n\n" + a_source;
}

} // namespace llmt
