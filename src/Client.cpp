#include "SKSE/Impl/PCH.h"
#include "Client.h"
#include "Notify.h"

#include <SKSE/SKSE.h>
#include <Windows.h>
#include <winhttp.h>

#pragma comment(lib, "winhttp.lib")

namespace llmt {

namespace {
    std::string JsonEscape(std::string_view s)
    {
        std::string o;
        o.reserve(s.size() + 16);
        for (char c : s) {
            switch (c) {
            case '"':  o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    o += fmt::format("\\u{:04x}", static_cast<int>(static_cast<unsigned char>(c)));
                } else {
                    o += c;
                }
            }
        }
        return o;
    }

    // 从 chat/completions 响应里抠出 content
    bool ExtractContent(const std::string& body, std::string& out)
    {
        const auto pos = body.find("\"content\"");
        if (pos == std::string::npos) {
            return false;
        }
        auto q = body.find('"', pos + 9);
        if (q == std::string::npos) {
            return false;
        }
        std::string res;
        for (size_t i = q + 1; i < body.size(); ++i) {
            char c = body[i];
            if (c == '"') {
                break;
            }
            if (c == '\\' && i + 1 < body.size()) {
                char n = body[++i];
                switch (n) {
                case 'n': res += '\n'; break;
                case 'r': res += '\r'; break;
                case 't': res += '\t'; break;
                case '"': res += '"'; break;
                case '\\': res += '\\'; break;
                case 'u': i += 4; res += '?'; break;   // 简化：\uXXXX 不解码
                default: res += n;
                }
            } else {
                res += c;
            }
        }
        out = std::move(res);
        return !out.empty();
    }

    std::wstring Widen(const std::string& s)
    {
        if (s.empty()) {
            return {};
        }
        int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        std::wstring w(n, L'\0');
        ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
        return w;
    }
}

namespace {
    // 接受三种写法，统一补成完整的 chat/completions 地址：
    //   https://host:port/v1                      → .../v1/chat/completions
    //   https://host:port                         → .../v1/chat/completions
    //   https://host:port/v1/chat/completions     → 原样
    std::string NormalizeEndpoint(std::string a_url)
    {
        while (!a_url.empty() && a_url.back() == '/') {
            a_url.pop_back();
        }
        if (a_url.ends_with("/chat/completions")) {
            return a_url;
        }
        if (a_url.ends_with("/v1")) {
            return a_url + "/chat/completions";
        }
        return a_url + "/v1/chat/completions";
    }
}

Client::Client(ClientConfig a_cfg, Callback a_cb) : cfg_(std::move(a_cfg)), cb_(std::move(a_cb))
{
    cfg_.endpoint = NormalizeEndpoint(cfg_.endpoint);
    SKSE::log::info("[client] endpoint -> {}", cfg_.endpoint);
    workers_.reserve(cfg_.workers);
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

void Client::Probe()
{
    std::thread([this] {
        std::string out;
        if (Post("ping", out)) {
            Notify::Show("LLMTranslator: LLM 服务连通（" + cfg_.model + "）");
            SKSE::log::info("[client] probe ok, reply: {}", out.substr(0, 40));
        } else {
            Notify::Error("无法连接 LLM 服务（" + cfg_.endpoint + "）");
            SKSE::log::error("[client] probe failed");
        }
    }).detach();
}

void Client::Submit(const std::string& a_source)
{
    // 主动退让①：令牌桶限速。渲染线程每帧都会对同一个未翻译串调用 Submit，
    // 不设上限就会把工作线程一直占满，还一直抢 mtx_。超出的直接放弃。
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::steady_clock::now().time_since_epoch())
                         .count();
    if (now - budgetEpoch_.load(std::memory_order_relaxed) >= 1000) {
        budgetEpoch_.store(now, std::memory_order_relaxed);
        budget_.store(kSubmitPerSecond, std::memory_order_relaxed);
    }
    if (budget_.fetch_sub(1, std::memory_order_relaxed) <= 0) {
        return;
    }

    // 主动退让②：锁内只用哈希集合做 O(1) 判重，不再线性扫描队列
    std::scoped_lock l{ mtx_ };
    if (static_cast<int>(inFlightSet_.size()) >= cfg_.maxInflight) {
        return;
    }
    if (pendingSet_.contains(a_source) || inFlightSet_.contains(a_source)) {
        return;
    }
    queue_.push_back(a_source);
    pendingSet_.insert(a_source);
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
            pendingSet_.erase(job);
            inFlightSet_.insert(job);
        }

        std::string out;
        bool ok = false;
        for (int attempt = 0; attempt <= cfg_.maxRetries; ++attempt) {
            if (Post(job, out)) {
                ok = true;
                break;
            }
            ::Sleep(200 * (attempt + 1));
        }
        if (!ok) {
            // 只播报一次，避免每个未命中串都弹一条
            static std::atomic<bool> notified{ false };
            if (!notified.exchange(true)) {
                Notify::Error("无法连接 LLM 服务（" + cfg_.endpoint + "），本次仅显示原文");
            }
        }
        if (!out.empty()) {
            cb_(job, out);
        }

        {
            std::scoped_lock l{ mtx_ };
            inFlightSet_.erase(job);
        }
    }
}

bool Client::Post(const std::string& a_source, std::string& a_out)
{
    a_out.clear();

    // endpoint → host / path
    std::wstring wurl = Widen(cfg_.endpoint);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[1024]{};
    uc.lpszHostName = host;   uc.dwHostNameLength = 255;
    uc.lpszUrlPath  = path;   uc.dwUrlPathLength = 1023;
    if (!::WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
        SKSE::log::error("[client] bad endpoint");
        return false;
    }

    HINTERNET session = ::WinHttpOpen(L"LLMTranslator/0.1",
                                      WINHTTP_ACCESS_TYPE_NO_PROXY,
                                      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        return false;
    }
    ::WinHttpSetTimeouts(session, cfg_.timeoutMs, cfg_.timeoutMs, cfg_.timeoutMs, cfg_.timeoutMs);

    bool ok = false;
    HINTERNET conn = ::WinHttpConnect(session, host, uc.nPort, 0);
    if (conn) {
        HINTERNET req = ::WinHttpOpenRequest(conn, L"POST", path, nullptr,
                                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                             uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
        if (req) {
            const auto body = fmt::format(
                R"({{"model":"{}","messages":[{{"role":"system","content":"{}"}},{{"role":"user","content":"{}"}}],"temperature":{},"max_tokens":512}})",
                JsonEscape(cfg_.model), JsonEscape(BuildPrompt("")), JsonEscape(a_source), cfg_.temperature);

            const std::wstring headers = L"Content-Type: application/json\r\n";
            const std::wstring auth    = L"Authorization: Bearer " + Widen(cfg_.apiKey) + L"\r\n";
            if (::WinHttpSendRequest(req, (headers + auth).c_str(), static_cast<DWORD>(-1L),
                                     const_cast<char*>(body.data()), static_cast<DWORD>(body.size()),
                                     static_cast<DWORD>(body.size()), 0) &&
                ::WinHttpReceiveResponse(req, nullptr)) {
                std::string resp;
                DWORD avail = 0;
                do {
                    avail = 0;
                    if (!::WinHttpQueryDataAvailable(req, &avail) || avail == 0) {
                        break;
                    }
                    std::string chunk(avail, '\0');
                    DWORD read = 0;
                    if (!::WinHttpReadData(req, chunk.data(), avail, &read) || read == 0) {
                        break;
                    }
                    chunk.resize(read);
                    resp += chunk;
                } while (avail > 0);
                ok = ExtractContent(resp, a_out);
            }
            ::WinHttpCloseHandle(req);
        }
        ::WinHttpCloseHandle(conn);
    }
    ::WinHttpCloseHandle(session);
    return ok;
}

std::string Client::BuildPrompt(const std::string& a_source) const
{
    // 提示词统一英文，兼容所有模型；目标语言作为变量注入
    if (!cfg_.systemPrompt.empty()) {
        auto p = cfg_.systemPrompt;
        if (auto pos = p.find("{targetLang}"); pos != std::string::npos) {
            p.replace(pos, 12, cfg_.targetLang);
        }
        return a_source.empty() ? p : (p + "\n\n" + a_source);
    }
    const std::string base =
        "You are a game localization engine. Translate the user text into " + cfg_.targetLang +
        ".\nRules:\n"
        "- Output ONLY the translation. No quotes, no explanations, no language tags.\n"
        "- Preserve \\n escapes and %s / {0} placeholders verbatim.\n"
        "- Keep it short; this is a UI label.\n"
        "- If the text is a proper noun or has no meaningful translation, output it unchanged.";
    return a_source.empty() ? base : (base + "\n\n" + a_source);
}

} // namespace llmt
