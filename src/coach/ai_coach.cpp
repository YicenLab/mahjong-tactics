#include "coach/ai_coach.hpp"

#include <nlohmann/json.hpp>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#endif

#include <algorithm>
#include <sstream>

namespace mt {

using json = nlohmann::json;

namespace {

#ifdef _WIN32
std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return L"";
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

struct ParsedUrl {
    bool https = true;
    std::wstring host;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
    std::wstring path;
    bool valid = false;
};

ParsedUrl parse_openai_url(const std::string& base_url, const std::string& endpoint_suffix) {
    ParsedUrl out;
    std::string full = base_url;
    while (!full.empty() && full.back() == '/') full.pop_back();
    full += endpoint_suffix;

    std::wstring wfull = utf8_to_wide(full);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host_buf[256]{};
    wchar_t path_buf[1024]{};
    uc.lpszHostName = host_buf;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path_buf;
    uc.dwUrlPathLength = 1024;

    if (!WinHttpCrackUrl(wfull.c_str(), static_cast<DWORD>(wfull.size()), 0, &uc)) {
        return out;
    }
    out.https = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    out.host = std::wstring(uc.lpszHostName, uc.dwHostNameLength);
    out.port = uc.nPort;
    out.path = std::wstring(uc.lpszUrlPath, uc.dwUrlPathLength);
    out.valid = !out.host.empty();
    return out;
}
#endif

} // namespace

AiCoach::~AiCoach() {
    cancel();
}

void AiCoach::cancel() {
    cancel_flag_.store(true);
    if (worker_.joinable()) {
        worker_.join();
    }
    streaming_.store(false);
    cancel_flag_.store(false);
}

void AiCoach::reset() {
    cancel();
    std::lock_guard<std::mutex> lk(mtx_);
    full_messages_.clear();
    visible_messages_.clear();
    stream_buffer_.clear();
    error_msg_.clear();
}

void AiCoach::request_explanation(const AiConfig& cfg, const TableScenario& scenario, const OfflineReview& review) {
    cancel();
    {
        std::lock_guard<std::mutex> lk(mtx_);
        full_messages_ = PromptBuilder::build_initial_messages(scenario, review);
        visible_messages_.clear();
        stream_buffer_.clear();
        error_msg_.clear();
    }
    launch_stream(cfg);
}

void AiCoach::send_followup(const AiConfig& cfg, const std::string& question) {
    if (question.empty()) return;
    cancel();
    {
        std::lock_guard<std::mutex> lk(mtx_);
        if (full_messages_.empty()) {
            error_msg_ = "请先请求一次 AI 深度讲解，再针对当前局面追问。";
            return;
        }
        full_messages_.push_back(ChatMessage{"user", question});
        visible_messages_.push_back(ChatMessage{"user", question});
        stream_buffer_.clear();
        error_msg_.clear();
    }
    launch_stream(cfg);
}

AiSessionSnapshot AiCoach::snapshot() const {
    std::lock_guard<std::mutex> lk(mtx_);
    AiSessionSnapshot s;
    s.is_streaming = streaming_.load();
    s.has_error = !error_msg_.empty();
    s.error_message = error_msg_;
    s.visible_history = visible_messages_;
    s.current_stream_buffer = stream_buffer_;
    return s;
}

void AiCoach::launch_stream(const AiConfig& cfg) {
    if (cfg.base_url.empty()) {
        std::lock_guard<std::mutex> lk(mtx_);
        error_msg_ = "尚未配置 AI 接口地址，请按 ESC 打开「设置 -> AI 深度教练」填写。";
        return;
    }
    if (cfg.api_key.empty() && cfg.base_url.find("localhost") == std::string::npos &&
        cfg.base_url.find("127.0.0.1") == std::string::npos) {
        std::lock_guard<std::mutex> lk(mtx_);
        error_msg_ = "尚未配置 API Key（本地 Ollama 除外），请在「设置 -> AI 深度教练」填写后重试。";
        return;
    }

    streaming_.store(true);
    cancel_flag_.store(false);

    worker_ = std::thread([this, cfg]() {
#ifndef _WIN32
        (void)cfg;
        {
            std::lock_guard<std::mutex> lk(mtx_);
            error_msg_ = "当前平台未实现 WinHTTP 客户端。";
        }
        streaming_.store(false);
        return;
#else
        auto fail = [&](const std::string& msg) {
            std::lock_guard<std::mutex> lk(mtx_);
            error_msg_ = msg;
            streaming_.store(false);
        };

        auto url = parse_openai_url(cfg.base_url, "/chat/completions");
        if (!url.valid) {
            fail("AI 接口 URL 格式无效：" + cfg.base_url);
            return;
        }

        // Build request payload
        json body;
        body["model"] = cfg.model;
        body["temperature"] = cfg.temperature;
        body["stream"] = true;
        body["messages"] = json::array();
        {
            std::lock_guard<std::mutex> lk(mtx_);
            for (const auto& m : full_messages_) {
                body["messages"].push_back(json{{"role", m.role}, {"content", m.content}});
            }
        }
        std::string payload = body.dump();

        HINTERNET hSession = WinHttpOpen(L"MahjongTactics/0.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                         WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSession) { fail("WinHTTP 初始化失败。"); return; }

        WinHttpSetTimeouts(hSession, 10000, 10000, 30000, 60000);
        HINTERNET hConnect = WinHttpConnect(hSession, url.host.c_str(), url.port, 0);
        if (!hConnect) {
            WinHttpCloseHandle(hSession);
            fail("无法连接至 AI 服务器。");
            return;
        }

        DWORD flags = url.https ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"POST", url.path.c_str(), nullptr,
                                                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (!hRequest) {
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            fail("创建 HTTP 请求失败。");
            return;
        }

        std::wstring headers = L"Content-Type: application/json\r\nAccept: text/event-stream\r\n";
        if (!cfg.api_key.empty()) {
            headers += L"Authorization: Bearer " + utf8_to_wide(cfg.api_key) + L"\r\n";
        }

        BOOL sent = WinHttpSendRequest(
            hRequest, headers.c_str(), static_cast<DWORD>(headers.size()),
            payload.data(), static_cast<DWORD>(payload.size()),
            static_cast<DWORD>(payload.size()), 0);
        if (!sent || !WinHttpReceiveResponse(hRequest, nullptr)) {
            WinHttpCloseHandle(hRequest);
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            fail("请求发送或接收响应失败，请检查网络与接口地址。");
            return;
        }

        DWORD status_code = 0;
        DWORD status_sz = sizeof(status_code);
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_sz, WINHTTP_NO_HEADER_INDEX);

        std::string line_buf;
        std::string full_raw_error;
        char chunk[4096];
        DWORD read_bytes = 0;

        auto process_sse_line = [&](const std::string& line) {
            if (line.rfind("data:", 0) != 0) return;
            std::string data = line.substr(5);
            while (!data.empty() && data.front() == ' ') data.erase(0, 1);
            if (data == "[DONE]" || data.empty()) return;
            try {
                auto j = json::parse(data);
                if (j.contains("choices") && !j["choices"].empty()) {
                    const auto& c0 = j["choices"][0];
                    if (c0.contains("delta") && c0["delta"].contains("content") &&
                        c0["delta"]["content"].is_string()) {
                        std::string delta = c0["delta"]["content"].get<std::string>();
                        std::lock_guard<std::mutex> lk(mtx_);
                        stream_buffer_ += delta;
                    }
                }
            } catch (...) {
                // Ignore partial/non-JSON keepalive events
            }
        };

        while (!cancel_flag_.load()) {
            read_bytes = 0;
            if (!WinHttpReadData(hRequest, chunk, sizeof(chunk), &read_bytes) || read_bytes == 0) {
                break;
            }
            if (status_code >= 400) {
                full_raw_error.append(chunk, read_bytes);
                continue;
            }
            line_buf.append(chunk, read_bytes);
            size_t pos = 0;
            while ((pos = line_buf.find('\n')) != std::string::npos) {
                std::string line = line_buf.substr(0, pos);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                process_sse_line(line);
                line_buf.erase(0, pos + 1);
            }
        }
        if (!line_buf.empty() && status_code < 400) process_sse_line(line_buf);

        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);

        if (status_code >= 400) {
            fail("AI 接口返回 HTTP " + std::to_string(status_code) + "：" + full_raw_error.substr(0, 220));
            return;
        }

        // Commit accumulated assistant message into history
        {
            std::lock_guard<std::mutex> lk(mtx_);
            if (!stream_buffer_.empty()) {
                full_messages_.push_back(ChatMessage{"assistant", stream_buffer_});
                visible_messages_.push_back(ChatMessage{"assistant", stream_buffer_});
                stream_buffer_.clear();
            } else if (!cancel_flag_.load()) {
                error_msg_ = "接口未返回有效文本内容，请确认模型名称与兼容格式。";
            }
        }
        streaming_.store(false);
#endif
    });
}

std::pair<bool, std::string> AiCoach::test_connection(const AiConfig& cfg) {
#ifndef _WIN32
    (void)cfg;
    return {false, "当前平台未实现 WinHTTP"};
#else
    if (cfg.base_url.empty()) return {false, "请先填写 Base URL"};
    auto url = parse_openai_url(cfg.base_url, "/models");
    if (!url.valid) return {false, "Base URL 格式无效"};

    HINTERNET hSession = WinHttpOpen(L"MahjongTactics/0.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return {false, "WinHTTP 初始化失败"};
    WinHttpSetTimeouts(hSession, 5000, 5000, 8000, 8000);
    HINTERNET hConnect = WinHttpConnect(hSession, url.host.c_str(), url.port, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); return {false, "无法连接主机"}; }

    DWORD flags = url.https ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", url.path.c_str(), nullptr,
                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession);
        return {false, "创建测试请求失败"};
    }
    std::wstring headers = L"Accept: application/json\r\n";
    if (!cfg.api_key.empty()) headers += L"Authorization: Bearer " + utf8_to_wide(cfg.api_key) + L"\r\n";

    BOOL ok = WinHttpSendRequest(hRequest, headers.c_str(), static_cast<DWORD>(headers.size()), nullptr, 0, 0, 0) &&
              WinHttpReceiveResponse(hRequest, nullptr);
    DWORD status_code = 0;
    DWORD sz = sizeof(status_code);
    if (ok) {
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &sz, WINHTTP_NO_HEADER_INDEX);
    }
    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    if (!ok) return {false, "连接超时或网络不可达"};
    if (status_code >= 200 && status_code < 300) return {true, "连通正常（HTTP " + std::to_string(status_code) + "）"};
    if (status_code == 401 || status_code == 403) return {false, "鉴权失败（HTTP " + std::to_string(status_code) + "），请检查 API Key"};
    return {true, "已到达接口（HTTP " + std::to_string(status_code) + "，部分兼容服务未开放 /models）"};
#endif
}

} // namespace mt
