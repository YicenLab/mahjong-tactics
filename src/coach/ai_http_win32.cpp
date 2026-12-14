#include "coach/ai_http_internal.hpp"

#include <windows.h>
#include <winhttp.h>

#include <string>

namespace mt::coach_http {
namespace {

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return L"";
    int len = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return L"";
    std::wstring out(static_cast<size_t>(len), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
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

    if (!::WinHttpCrackUrl(wfull.c_str(), static_cast<DWORD>(wfull.size()), 0, &uc)) {
        return out;
    }
    out.https = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    out.host = std::wstring(uc.lpszHostName, uc.dwHostNameLength);
    out.port = uc.nPort;
    out.path = std::wstring(uc.lpszUrlPath, uc.dwUrlPathLength);
    out.valid = !out.host.empty();
    return out;
}

} // namespace

StreamResult post_sse_stream(
    const std::string& base_url,
    const std::string& api_key,
    const std::string& payload_json,
    const std::atomic<bool>& cancel_flag,
    const std::function<void(const char*, size_t)>& on_chunk) {
    StreamResult res;
    auto url = parse_openai_url(base_url, "/chat/completions");
    if (!url.valid) {
        res.transport_error = "AI 接口 URL 格式无效：" + base_url;
        return res;
    }

    HINTERNET hSession = ::WinHttpOpen(L"MahjongTactics/0.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                       WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        res.transport_error = "WinHTTP 初始化失败。";
        return res;
    }

    ::WinHttpSetTimeouts(hSession, 10000, 10000, 30000, 60000);
    HINTERNET hConnect = ::WinHttpConnect(hSession, url.host.c_str(), url.port, 0);
    if (!hConnect) {
        ::WinHttpCloseHandle(hSession);
        res.transport_error = "无法连接至 AI 服务器。";
        return res;
    }

    DWORD flags = url.https ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = ::WinHttpOpenRequest(hConnect, L"POST", url.path.c_str(), nullptr,
                                              WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) {
        ::WinHttpCloseHandle(hConnect);
        ::WinHttpCloseHandle(hSession);
        res.transport_error = "创建 HTTP 请求失败。";
        return res;
    }

    std::wstring headers = L"Content-Type: application/json\r\nAccept: text/event-stream\r\n";
    if (!api_key.empty()) {
        headers += L"Authorization: Bearer " + utf8_to_wide(api_key) + L"\r\n";
    }

    BOOL sent = ::WinHttpSendRequest(
        hRequest, headers.c_str(), static_cast<DWORD>(headers.size()),
        const_cast<char*>(payload_json.data()), static_cast<DWORD>(payload_json.size()),
        static_cast<DWORD>(payload_json.size()), 0);
    if (!sent || !::WinHttpReceiveResponse(hRequest, nullptr)) {
        ::WinHttpCloseHandle(hRequest);
        ::WinHttpCloseHandle(hConnect);
        ::WinHttpCloseHandle(hSession);
        res.transport_error = "请求发送或接收响应失败，请检查网络与接口地址。";
        return res;
    }

    DWORD status_code = 0;
    DWORD status_sz = sizeof(status_code);
    ::WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_sz, WINHTTP_NO_HEADER_INDEX);
    res.status_code = static_cast<int>(status_code);
    res.transport_ok = true;

    char chunk[4096];
    DWORD read_bytes = 0;
    while (!cancel_flag.load()) {
        read_bytes = 0;
        if (!::WinHttpReadData(hRequest, chunk, sizeof(chunk), &read_bytes) || read_bytes == 0) {
            break;
        }
        if (res.status_code >= 400) {
            if (res.raw_error_body.size() < 4096) {
                res.raw_error_body.append(chunk, read_bytes);
            }
            continue;
        }
        if (on_chunk) {
            on_chunk(chunk, static_cast<size_t>(read_bytes));
        }
    }

    ::WinHttpCloseHandle(hRequest);
    ::WinHttpCloseHandle(hConnect);
    ::WinHttpCloseHandle(hSession);
    return res;
}

std::pair<bool, std::string> test_models_endpoint(
    const std::string& base_url,
    const std::string& api_key) {
    if (base_url.empty()) return {false, "请先填写 Base URL"};
    auto url = parse_openai_url(base_url, "/models");
    if (!url.valid) return {false, "Base URL 格式无效"};

    HINTERNET hSession = ::WinHttpOpen(L"MahjongTactics/0.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                       WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return {false, "WinHTTP 初始化失败"};
    ::WinHttpSetTimeouts(hSession, 5000, 5000, 8000, 8000);
    HINTERNET hConnect = ::WinHttpConnect(hSession, url.host.c_str(), url.port, 0);
    if (!hConnect) {
        ::WinHttpCloseHandle(hSession);
        return {false, "无法连接主机"};
    }

    DWORD flags = url.https ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = ::WinHttpOpenRequest(hConnect, L"GET", url.path.c_str(), nullptr,
                                              WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) {
        ::WinHttpCloseHandle(hConnect);
        ::WinHttpCloseHandle(hSession);
        return {false, "创建测试请求失败"};
    }
    std::wstring headers = L"Accept: application/json\r\n";
    if (!api_key.empty()) headers += L"Authorization: Bearer " + utf8_to_wide(api_key) + L"\r\n";

    BOOL ok = ::WinHttpSendRequest(hRequest, headers.c_str(), static_cast<DWORD>(headers.size()), nullptr, 0, 0, 0) &&
              ::WinHttpReceiveResponse(hRequest, nullptr);
    DWORD status_code = 0;
    DWORD sz = sizeof(status_code);
    if (ok) {
        ::WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                              WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &sz, WINHTTP_NO_HEADER_INDEX);
    }
    ::WinHttpCloseHandle(hRequest);
    ::WinHttpCloseHandle(hConnect);
    ::WinHttpCloseHandle(hSession);

    if (!ok) return {false, "连接超时或网络不可达"};
    if (status_code >= 200 && status_code < 300) return {true, "连通正常（HTTP " + std::to_string(status_code) + "）"};
    if (status_code == 401 || status_code == 403) return {false, "鉴权失败（HTTP " + std::to_string(status_code) + "），请检查 API Key"};
    return {true, "已到达接口（HTTP " + std::to_string(status_code) + "，部分兼容服务未开放 /models）"};
}

} // namespace mt::coach_http
