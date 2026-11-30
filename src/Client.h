#pragma once
// 异步翻译客户端：渲染线程只入队，绝不阻塞
#include <string>
#include <deque>
#include <unordered_set>
#include <mutex>
#include <thread>
#include <vector>
#include <atomic>
#include <functional>
#include <condition_variable>

namespace llmt {

struct ClientConfig {
    std::string endpoint = "http://127.0.0.1:8080/v1/chat/completions";
    std::string apiKey   = "00000000";
    std::string model    = "Qwen3-8B";
    std::string targetLang = "zh-CN";     // ← 目标语言是配置项，不写死
    int         timeoutMs = 2000;
    int         workers   = 2;
    int         maxInflight = 8;
    int         maxRetries = 2;
    float       temperature = 0.1f;
    std::string systemPrompt;             // 为空则用内置模板
};

class Client {
public:
    using Callback = std::function<void(std::string_view src, std::string_view dst)>;

    Client(ClientConfig cfg, Callback cb);
    ~Client();

    // 渲染线程调用：非阻塞，重复串由 inFlight_ 去重
    void Submit(const std::string& source);

    void SetEnabled(bool on) { enabled_.store(on); }

    // 启动时探一次连通性（异步）：让用户立刻知道 LLM 配没配对
    void Probe();

    [[nodiscard]] std::string Endpoint() const { return cfg_.endpoint; }
    bool Enabled() const { return enabled_.load(); }

private:
    void WorkerLoop();
    bool Post(const std::string& body, std::string& out);   // WinHTTP 同步请求（在工作线程里跑）
    std::string BuildPrompt(const std::string& source) const;

    ClientConfig cfg_;
    Callback     cb_;

    std::mutex               mtx_;
    std::condition_variable  cv_;
    std::deque<std::string>  queue_;
    // 用 set 做去重：之前是锁内 std::find 线性扫描，串一多就在渲染线程里卡住
    std::unordered_set<std::string> pendingSet_;
    std::unordered_set<std::string> inFlightSet_;

    // 主动退让：每秒最多提交这么多次，超出直接放弃（下次命中还会再来）
    static constexpr int kSubmitPerSecond = 4;
    std::atomic<int>          budget_{ kSubmitPerSecond };
    std::atomic<std::int64_t> budgetEpoch_{ 0 };
    std::vector<std::thread> workers_;
    std::atomic<bool>        stop_{false};
    std::atomic<bool>        enabled_{true};
    std::atomic<int>         inflight_{0};
};

} // namespace llmt
