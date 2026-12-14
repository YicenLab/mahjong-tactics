#include "app/updater.hpp"
#include "app/updater_platform_internal.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>
#ifndef WINHTTP_OPTION_REDIRECT_POLICY
#define WINHTTP_OPTION_REDIRECT_POLICY 88
#endif
#ifndef WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS
#define WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS 2
#endif

namespace mt::updater_platform {

namespace {

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    int len = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

struct ParsedUrl {
    bool https = false;
    std::wstring host;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
    std::wstring path;
    bool valid = false;
};

ParsedUrl crack_url(const std::string& url) {
    ParsedUrl out;
    if (!detail::is_safe_https_url(url)) return out;
    std::wstring wurl = utf8_to_wide(url);
    if (wurl.empty()) return out;

    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host_buf[256]{};
    wchar_t path_buf[2048]{};
    uc.lpszHostName = host_buf;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path_buf;
    uc.dwUrlPathLength = 2048;

    if (!::WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
        return out;
    }
    out.https = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    out.host = std::wstring(uc.lpszHostName, uc.dwHostNameLength);
    out.port = uc.nPort;
    out.path = std::wstring(uc.lpszUrlPath, uc.dwUrlPathLength);
    out.valid = out.https && !out.host.empty();
    return out;
}

HINTERNET open_winhttp_session(const std::string& user_agent, int recv_timeout_ms) {
    std::wstring wua = utf8_to_wide(user_agent.empty() ? "MahjongTactics/0.1.0" : user_agent);
    HINTERNET hSession = ::WinHttpOpen(wua.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                       WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        hSession = ::WinHttpOpen(wua.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                 WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!hSession) return nullptr;
    ::WinHttpSetTimeouts(hSession, 8000, 8000, 10000, recv_timeout_ms);
    return hSession;
}

bool run_process_wait(std::wstring cmdline, DWORD& exit_code_out) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!::CreateProcessW(nullptr, cmdline.data(), nullptr, nullptr, FALSE,
                          CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    ::WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    ::GetExitCodeProcess(pi.hProcess, &code);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    exit_code_out = code;
    return true;
}

std::string escape_ps_single_quoted(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char ch : s) {
        if (ch == '\'') out += "''";
        else out.push_back(ch);
    }
    return out;
}

} // namespace

bool supports_self_update() {
    return true;
}

HttpTextResponse http_get_text(
    const std::string& url,
    const std::string& user_agent,
    const std::atomic<bool>& cancel_flag) {
    HttpTextResponse res;
    const ParsedUrl parsed = crack_url(url);
    if (!parsed.valid) {
        res.error = "无效的 HTTPS 更新地址";
        return res;
    }

    HINTERNET hSession = open_winhttp_session(user_agent, 15000);
    if (!hSession) {
        res.error = "WinHTTP 初始化失败";
        return res;
    }
    HINTERNET hConnect = ::WinHttpConnect(hSession, parsed.host.c_str(), parsed.port, 0);
    if (!hConnect) {
        ::WinHttpCloseHandle(hSession);
        res.error = "无法连接 GitHub 服务器";
        return res;
    }
    HINTERNET hRequest = ::WinHttpOpenRequest(
        hConnect, L"GET", parsed.path.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        ::WinHttpCloseHandle(hConnect);
        ::WinHttpCloseHandle(hSession);
        res.error = "无法创建更新请求";
        return res;
    }

    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    ::WinHttpSetOption(hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));

    const std::wstring headers = L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n";
    BOOL ok = ::WinHttpSendRequest(hRequest, headers.c_str(), static_cast<DWORD>(headers.size()),
                                   nullptr, 0, 0, 0) &&
              ::WinHttpReceiveResponse(hRequest, nullptr);
    if (!ok) {
        ::WinHttpCloseHandle(hRequest);
        ::WinHttpCloseHandle(hConnect);
        ::WinHttpCloseHandle(hSession);
        res.error = "网络请求失败，请检查网络连接";
        return res;
    }

    DWORD status_code = 0;
    DWORD sz = sizeof(status_code);
    ::WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &sz, WINHTTP_NO_HEADER_INDEX);
    res.status_code = static_cast<int>(status_code);

    char buf[8192];
    DWORD read_bytes = 0;
    while (!cancel_flag.load()) {
        if (!::WinHttpReadData(hRequest, buf, sizeof(buf), &read_bytes)) {
            res.error = "读取更新响应失败";
            break;
        }
        if (read_bytes == 0) break;
        res.body.append(buf, read_bytes);
        if (res.body.size() > 4 * 1024 * 1024) {
            res.error = "更新响应体积异常";
            break;
        }
    }

    ::WinHttpCloseHandle(hRequest);
    ::WinHttpCloseHandle(hConnect);
    ::WinHttpCloseHandle(hSession);
    return res;
}

bool http_download_file(
    const std::string& url,
    const std::string& user_agent,
    const std::filesystem::path& dest_file,
    const std::atomic<bool>& cancel_flag,
    const std::function<void(uint64_t downloaded, uint64_t total)>& on_progress,
    std::string& err_out) {
    const ParsedUrl parsed = crack_url(url);
    if (!parsed.valid) {
        err_out = "无效的下载地址";
        return false;
    }

    HINTERNET hSession = open_winhttp_session(user_agent, 30000);
    if (!hSession) {
        err_out = "WinHTTP 初始化失败";
        return false;
    }
    HINTERNET hConnect = ::WinHttpConnect(hSession, parsed.host.c_str(), parsed.port, 0);
    if (!hConnect) {
        ::WinHttpCloseHandle(hSession);
        err_out = "无法连接下载服务器";
        return false;
    }
    HINTERNET hRequest = ::WinHttpOpenRequest(
        hConnect, L"GET", parsed.path.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        ::WinHttpCloseHandle(hConnect);
        ::WinHttpCloseHandle(hSession);
        err_out = "无法创建下载请求";
        return false;
    }

    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    ::WinHttpSetOption(hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));

    BOOL ok = ::WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) &&
              ::WinHttpReceiveResponse(hRequest, nullptr);
    if (!ok) {
        ::WinHttpCloseHandle(hRequest);
        ::WinHttpCloseHandle(hConnect);
        ::WinHttpCloseHandle(hSession);
        err_out = "下载请求失败，请检查网络连接";
        return false;
    }

    DWORD status_code = 0;
    DWORD sz = sizeof(status_code);
    ::WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &sz, WINHTTP_NO_HEADER_INDEX);
    if (status_code < 200 || status_code >= 300) {
        ::WinHttpCloseHandle(hRequest);
        ::WinHttpCloseHandle(hConnect);
        ::WinHttpCloseHandle(hSession);
        err_out = "下载失败（HTTP " + std::to_string(status_code) + "）";
        return false;
    }

    uint64_t content_length = 0;
    wchar_t len_buf[64]{};
    DWORD len_sz = sizeof(len_buf);
    if (::WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_LENGTH,
                              WINHTTP_HEADER_NAME_BY_INDEX, len_buf, &len_sz, WINHTTP_NO_HEADER_INDEX)) {
        content_length = _wcstoui64(len_buf, nullptr, 10);
    }

    std::ofstream ofs(dest_file, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        ::WinHttpCloseHandle(hRequest);
        ::WinHttpCloseHandle(hConnect);
        ::WinHttpCloseHandle(hSession);
        err_out = "无法写入临时安装包文件";
        return false;
    }

    std::vector<char> buf(65536);
    DWORD read_bytes = 0;
    uint64_t downloaded = 0;
    bool success = true;
    while (!cancel_flag.load()) {
        if (!::WinHttpReadData(hRequest, buf.data(), static_cast<DWORD>(buf.size()), &read_bytes)) {
            err_out = "读取安装包数据中断";
            success = false;
            break;
        }
        if (read_bytes == 0) break;
        ofs.write(buf.data(), read_bytes);
        if (!ofs.good()) {
            err_out = "写入临时安装包失败";
            success = false;
            break;
        }
        downloaded += read_bytes;
        if (on_progress) on_progress(downloaded, content_length);
    }

    ofs.close();
    ::WinHttpCloseHandle(hRequest);
    ::WinHttpCloseHandle(hConnect);
    ::WinHttpCloseHandle(hSession);
    if (cancel_flag.load()) {
        std::error_code ec;
        std::filesystem::remove(dest_file, ec);
        return false;
    }
    return success;
}

std::optional<std::string> sha256_file(const std::filesystem::path& file_path, std::string& err_out) {
    std::ifstream ifs(file_path, std::ios::binary);
    if (!ifs.is_open()) {
        err_out = "无法打开安装包进行校验";
        return std::nullopt;
    }

    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    if (::BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        err_out = "初始化 SHA-256 引擎失败";
        return std::nullopt;
    }

    DWORD hash_obj_size = 0;
    DWORD data_len = 0;
    if (::BCryptGetProperty(hAlg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&hash_obj_size),
                            sizeof(DWORD), &data_len, 0) != 0) {
        ::BCryptCloseAlgorithmProvider(hAlg, 0);
        err_out = "读取 SHA-256 对象属性失败";
        return std::nullopt;
    }

    std::vector<UCHAR> hash_obj(hash_obj_size);
    if (::BCryptCreateHash(hAlg, &hHash, hash_obj.data(), hash_obj_size, nullptr, 0, 0) != 0) {
        ::BCryptCloseAlgorithmProvider(hAlg, 0);
        err_out = "创建 SHA-256 上下文失败";
        return std::nullopt;
    }

    std::vector<char> buf(65536);
    while (ifs.good()) {
        ifs.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        const std::streamsize got = ifs.gcount();
        if (got > 0) {
            if (::BCryptHashData(hHash, reinterpret_cast<PUCHAR>(buf.data()),
                                 static_cast<ULONG>(got), 0) != 0) {
                ::BCryptDestroyHash(hHash);
                ::BCryptCloseAlgorithmProvider(hAlg, 0);
                err_out = "计算 SHA-256 摘要失败";
                return std::nullopt;
            }
        }
    }

    std::array<UCHAR, 32> digest{};
    const NTSTATUS status = ::BCryptFinishHash(hHash, digest.data(), static_cast<ULONG>(digest.size()), 0);
    ::BCryptDestroyHash(hHash);
    ::BCryptCloseAlgorithmProvider(hAlg, 0);
    if (status != 0) {
        err_out = "完成 SHA-256 摘要失败";
        return std::nullopt;
    }

    static constexpr char kHex[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(64);
    for (UCHAR b : digest) {
        hex.push_back(kHex[(b >> 4) & 0x0F]);
        hex.push_back(kHex[b & 0x0F]);
    }
    return hex;
}

bool extract_archive(
    const std::filesystem::path& archive_path,
    const std::filesystem::path& dest_dir,
    std::string& err_out) {
    DWORD code = 1;
    std::wstring tar_cmd = L"tar.exe -xf \"" + archive_path.wstring() + L"\" -C \"" + dest_dir.wstring() + L"\"";
    if (run_process_wait(std::move(tar_cmd), code) && code == 0) {
        return true;
    }

    const std::string arch_esc = escape_ps_single_quoted(AppConfig::path_to_utf8(archive_path));
    const std::string dest_esc = escape_ps_single_quoted(AppConfig::path_to_utf8(dest_dir));
    const std::string ps_inner =
        "Expand-Archive -LiteralPath '" + arch_esc + "' -DestinationPath '" + dest_esc + "' -Force";
    std::wstring ps_cmd = L"powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"" +
                          utf8_to_wide(ps_inner) + L"\"";
    if (run_process_wait(std::move(ps_cmd), code) && code == 0) {
        return true;
    }
    err_out = "解压更新包失败";
    return false;
}

bool launch_apply_helper(
    const std::filesystem::path& app_root,
    const std::filesystem::path& package_root,
    const std::filesystem::path& staging_root,
    std::string& err_out,
    std::optional<uint64_t> wait_pid,
    bool relaunch) {
    const DWORD self_pid = ::GetCurrentProcessId();
    const uint64_t target_pid = wait_pid.value_or(static_cast<uint64_t>(self_pid));
    const std::filesystem::path script_path =
        staging_root / ("mt_apply_update_" + std::to_string(self_pid) + ".ps1");

    const std::string app_esc = escape_ps_single_quoted(AppConfig::path_to_utf8(app_root));
    const std::string pkg_esc = escape_ps_single_quoted(AppConfig::path_to_utf8(package_root));
    const std::string stg_esc = escape_ps_single_quoted(AppConfig::path_to_utf8(staging_root));

    std::string script;
    script.reserve(2048);
    script += "$ErrorActionPreference = 'Stop'\r\n";
    script += "$AppRoot = '" + app_esc + "'\r\n";
    script += "$PackageRoot = '" + pkg_esc + "'\r\n";
    script += "$StagingRoot = '" + stg_esc + "'\r\n";
    if (target_pid > 0) {
        script += "$TargetPid = " + std::to_string(target_pid) + "\r\n";
        script +=
            "$deadline = (Get-Date).AddSeconds(30)\r\n"
            "while ((Get-Date) -lt $deadline) {\r\n"
            "  if (-not (Get-Process -Id $TargetPid -ErrorAction SilentlyContinue)) { break }\r\n"
            "  Start-Sleep -Milliseconds 200\r\n"
            "}\r\n";
    }
    script +=
        "$exeTarget = Join-Path $AppRoot 'mahjong_tactics.exe'\r\n"
        "$exeBak = Join-Path $AppRoot 'mahjong_tactics.exe.bak'\r\n"
        "$dataTarget = Join-Path $AppRoot 'data'\r\n"
        "$dataBak = Join-Path $AppRoot 'data.bak'\r\n"
        "$swappedExe = $false\r\n"
        "$swappedData = $false\r\n"
        "try {\r\n"
        "  if (Test-Path -LiteralPath $exeBak) { Remove-Item -LiteralPath $exeBak -Force }\r\n"
        "  if (Test-Path -LiteralPath $exeTarget) {\r\n"
        "    for ($i = 0; $i -lt 15; $i++) {\r\n"
        "      try {\r\n"
        "        Move-Item -LiteralPath $exeTarget -Destination $exeBak -Force\r\n"
        "        $swappedExe = $true\r\n"
        "        break\r\n"
        "      } catch {\r\n"
        "        if ($i -eq 14) { throw }\r\n"
        "        Start-Sleep -Milliseconds 250\r\n"
        "      }\r\n"
        "    }\r\n"
        "  }\r\n"
        "  Copy-Item -LiteralPath (Join-Path $PackageRoot 'mahjong_tactics.exe') -Destination $exeTarget -Force\r\n"
        "  foreach ($name in @('config.example.json', 'README.md')) {\r\n"
        "    $srcFile = Join-Path $PackageRoot $name\r\n"
        "    if (Test-Path -LiteralPath $srcFile) {\r\n"
        "      Copy-Item -LiteralPath $srcFile -Destination (Join-Path $AppRoot $name) -Force\r\n"
        "    }\r\n"
        "  }\r\n"
        "  $srcLicenses = Join-Path $PackageRoot 'licenses'\r\n"
        "  $dstLicenses = Join-Path $AppRoot 'licenses'\r\n"
        "  if (Test-Path -LiteralPath $srcLicenses) {\r\n"
        "    if (Test-Path -LiteralPath $dstLicenses) { Remove-Item -LiteralPath $dstLicenses -Recurse -Force }\r\n"
        "    Copy-Item -LiteralPath $srcLicenses -Destination $dstLicenses -Recurse -Force\r\n"
        "  }\r\n"
        "  if (Test-Path -LiteralPath $dataBak) { Remove-Item -LiteralPath $dataBak -Recurse -Force }\r\n"
        "  if (Test-Path -LiteralPath $dataTarget) {\r\n"
        "    Move-Item -LiteralPath $dataTarget -Destination $dataBak -Force\r\n"
        "    $swappedData = $true\r\n"
        "  }\r\n"
        "  Copy-Item -LiteralPath (Join-Path $PackageRoot 'data') -Destination $dataTarget -Recurse -Force\r\n"
        "  if (Test-Path -LiteralPath $exeBak) { Remove-Item -LiteralPath $exeBak -Force -ErrorAction SilentlyContinue }\r\n"
        "  if (Test-Path -LiteralPath $dataBak) { Remove-Item -LiteralPath $dataBak -Recurse -Force -ErrorAction SilentlyContinue }\r\n";
    if (relaunch) {
        script += "  Start-Process -FilePath $exeTarget -WorkingDirectory $AppRoot\r\n";
    }
    script +=
        "} catch {\r\n"
        "  try {\r\n"
        "    if ($swappedExe -and (Test-Path -LiteralPath $exeBak)) {\r\n"
        "      Move-Item -LiteralPath $exeBak -Destination $exeTarget -Force\r\n"
        "    }\r\n"
        "    if ($swappedData -and (Test-Path -LiteralPath $dataBak)) {\r\n"
        "      if (Test-Path -LiteralPath $dataTarget) { Remove-Item -LiteralPath $dataTarget -Recurse -Force }\r\n"
        "      Move-Item -LiteralPath $dataBak -Destination $dataTarget -Force\r\n"
        "    }\r\n"
        "    $ud = Join-Path $AppRoot 'userdata'\r\n"
        "    if (-not (Test-Path -LiteralPath $ud)) { New-Item -ItemType Directory -Path $ud | Out-Null }\r\n"
        "    Add-Content -LiteralPath (Join-Path $ud 'update_error.log') -Value ('[UpdateError] ' + $_.Exception.Message)\r\n";
    if (relaunch) {
        script += "    if (Test-Path -LiteralPath $exeTarget) { Start-Process -FilePath $exeTarget -WorkingDirectory $AppRoot }\r\n";
    }
    script +=
        "  } catch {}\r\n"
        "} finally {\r\n"
        "  Remove-Item -LiteralPath $StagingRoot -Recurse -Force -ErrorAction SilentlyContinue\r\n"
        "}\r\n";

    {
        std::ofstream ofs(script_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            err_out = "无法写入更新脚本";
            return false;
        }
        // Write UTF-8 BOM so Windows PowerShell 5.1 reads non-ASCII paths accurately
        static constexpr unsigned char kBom[3] = {0xEF, 0xBB, 0xBF};
        ofs.write(reinterpret_cast<const char*>(kBom), 3);
        ofs.write(script.data(), static_cast<std::streamsize>(script.size()));
        if (!ofs.good()) {
            err_out = "写入更新脚本失败";
            return false;
        }
    }

    std::wstring cmd =
        L"powershell.exe -NoProfile -NonInteractive -WindowStyle Hidden -ExecutionPolicy Bypass -File \"" +
        script_path.wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    // DETACHED_PROCESS causes Windows PowerShell 5.1 to exit silently before executing -File;
    // CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP keeps it headless and independent of our exit.
    if (!::CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE,
                          CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP, nullptr, nullptr, &si, &pi)) {
        err_out = "无法启动更新安装进程";
        return false;
    }
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    return true;
}

} // namespace mt::updater_platform
