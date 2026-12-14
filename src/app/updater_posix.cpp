#include "app/updater.hpp"
#include "app/updater_platform_internal.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#ifdef __linux__
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace mt::updater_platform {

#ifdef __linux__

namespace {

std::string escape_sh_single_quoted(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char ch : s) {
        if (ch == '\'') out += "'\\''";
        else out.push_back(ch);
    }
    return out;
}

int wait_child_with_cancel(pid_t pid, const std::atomic<bool>& cancel_flag,
                           const std::function<void()>& on_tick = nullptr) {
    int status = 0;
    while (true) {
        const pid_t r = ::waitpid(pid, &status, WNOHANG);
        if (r == pid) {
            if (WIFEXITED(status)) return WEXITSTATUS(status);
            return -1;
        }
        if (r < 0) return -1;
        if (cancel_flag.load()) {
            ::kill(pid, SIGTERM);
            ::waitpid(pid, &status, 0);
            return -2;
        }
        if (on_tick) on_tick();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

bool run_exec_capture(const std::vector<std::string>& args,
                      const std::atomic<bool>& cancel_flag,
                      std::string& stdout_out,
                      int& exit_code_out) {
    int pipefd[2]{-1, -1};
    if (::pipe(pipefd) != 0) return false;

    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        return false;
    }
    if (pid == 0) {
        ::close(pipefd[0]);
        ::dup2(pipefd[1], STDOUT_FILENO);
        const int devnull = ::open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            ::dup2(devnull, STDERR_FILENO);
            ::close(devnull);
        }
        ::close(pipefd[1]);
        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        ::execvp(argv[0], argv.data());
        ::_exit(127);
    }

    ::close(pipefd[1]);
    const int flags = ::fcntl(pipefd[0], F_GETFL, 0);
    if (flags >= 0) ::fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK);

    stdout_out.clear();
    char buf[4096];
    auto drain_pipe = [&]() {
        while (true) {
            const ssize_t n = ::read(pipefd[0], buf, sizeof(buf));
            if (n > 0) {
                if (stdout_out.size() < 4 * 1024 * 1024) {
                    stdout_out.append(buf, static_cast<size_t>(n));
                }
            } else {
                break;
            }
        }
    };

    exit_code_out = wait_child_with_cancel(pid, cancel_flag, drain_pipe);
    drain_pipe();
    ::close(pipefd[0]);
    return exit_code_out >= 0;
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
    if (!detail::is_safe_https_url(url)) {
        res.error = "无效的 HTTPS 更新地址";
        return res;
    }

    const std::string ua = user_agent.empty() ? "MahjongTactics/0.1.0" : user_agent;
    std::string out;
    int code = -1;
    const std::vector<std::string> args = {
        "curl", "-sSL", "--connect-timeout", "8", "--max-time", "20",
        "-A", ua,
        "-H", "Accept: application/vnd.github+json",
        "-H", "X-GitHub-Api-Version: 2022-11-28",
        "-w", "\n%{http_code}",
        url
    };
    if (!run_exec_capture(args, cancel_flag, out, code)) {
        res.error = cancel_flag.load() ? "已取消请求" : "无法调用 curl 检查更新";
        return res;
    }
    if (code != 0) {
        res.error = "网络请求失败，请检查网络连接与 curl 工具";
        return res;
    }
    const auto nl = out.rfind('\n');
    if (nl == std::string::npos) {
        res.error = "无法解析 HTTP 状态码";
        return res;
    }
    const std::string code_str = out.substr(nl + 1);
    res.body = out.substr(0, nl);
    try {
        res.status_code = std::stoi(code_str);
    } catch (...) {
        res.error = "无法解析 HTTP 状态码";
    }
    return res;
}

bool http_download_file(
    const std::string& url,
    const std::string& user_agent,
    const std::filesystem::path& dest_file,
    const std::atomic<bool>& cancel_flag,
    const std::function<void(uint64_t downloaded, uint64_t total)>& on_progress,
    std::string& err_out) {
    if (!detail::is_safe_https_url(url)) {
        err_out = "无效的下载地址";
        return false;
    }

    const std::string ua = user_agent.empty() ? "MahjongTactics/0.1.0" : user_agent;
    const std::string dest_str = AppConfig::path_to_utf8(dest_file);
    const std::vector<std::string> args = {
        "curl", "-fsSL", "--connect-timeout", "10", "--max-time", "300",
        "-A", ua, "-o", dest_str, url
    };

    const pid_t pid = ::fork();
    if (pid < 0) {
        err_out = "无法启动下载进程";
        return false;
    }
    if (pid == 0) {
        const int devnull = ::open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            ::dup2(devnull, STDOUT_FILENO);
            ::dup2(devnull, STDERR_FILENO);
            ::close(devnull);
        }
        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        ::execvp(argv[0], argv.data());
        ::_exit(127);
    }

    const int rc = wait_child_with_cancel(pid, cancel_flag, [&]() {
        if (!on_progress) return;
        std::error_code ec;
        const auto sz = std::filesystem::file_size(dest_file, ec);
        if (!ec) on_progress(static_cast<uint64_t>(sz), 0);
    });
    if (cancel_flag.load()) {
        std::error_code ec;
        std::filesystem::remove(dest_file, ec);
        return false;
    }
    if (rc != 0) {
        std::error_code ec;
        std::filesystem::remove(dest_file, ec);
        err_out = "下载安装包失败，请检查网络或 curl";
        return false;
    }
    if (on_progress) {
        std::error_code ec;
        const auto sz = std::filesystem::file_size(dest_file, ec);
        if (!ec) on_progress(static_cast<uint64_t>(sz), static_cast<uint64_t>(sz));
    }
    return true;
}

std::optional<std::string> sha256_file(const std::filesystem::path& file_path, std::string& err_out) {
    std::atomic<bool> never_cancel{false};
    std::string out;
    int rc = -1;
    const std::vector<std::string> args = {"sha256sum", AppConfig::path_to_utf8(file_path)};
    if (!run_exec_capture(args, never_cancel, out, rc) || rc != 0) {
        err_out = "调用 sha256sum 校验失败";
        return std::nullopt;
    }
    auto parsed = parse_sha256_text(out);
    if (!parsed.has_value()) {
        err_out = "解析 sha256sum 输出失败";
    }
    return parsed;
}

bool extract_archive(
    const std::filesystem::path& archive_path,
    const std::filesystem::path& dest_dir,
    std::string& err_out) {
    std::atomic<bool> never_cancel{false};
    std::string out;
    int rc = -1;
    const std::vector<std::string> args = {
        "tar", "-xzf", AppConfig::path_to_utf8(archive_path), "-C", AppConfig::path_to_utf8(dest_dir)
    };
    if (!run_exec_capture(args, never_cancel, out, rc) || rc != 0) {
        err_out = "解压 .tar.gz 安装包失败";
        return false;
    }
    return true;
}

bool launch_apply_helper(
    const std::filesystem::path& app_root,
    const std::filesystem::path& package_root,
    const std::filesystem::path& staging_root,
    std::string& err_out,
    std::optional<uint64_t> wait_pid,
    bool relaunch) {
    const pid_t self_pid = ::getpid();
    const uint64_t target_pid = wait_pid.value_or(static_cast<uint64_t>(self_pid));
    const std::filesystem::path script_path =
        staging_root / ("mt_apply_update_" + std::to_string(self_pid) + ".sh");

    const std::string app_esc = escape_sh_single_quoted(AppConfig::path_to_utf8(app_root));
    const std::string pkg_esc = escape_sh_single_quoted(AppConfig::path_to_utf8(package_root));
    const std::string stg_esc = escape_sh_single_quoted(AppConfig::path_to_utf8(staging_root));

    std::string script;
    script += "#!/bin/sh\n";
    script += "set -eu\n";
    script += "APP_ROOT='" + app_esc + "'\n";
    script += "PACKAGE_ROOT='" + pkg_esc + "'\n";
    script += "STAGING_ROOT='" + stg_esc + "'\n";
    if (target_pid > 0) {
        script += "TARGET_PID=" + std::to_string(target_pid) + "\n";
        script +=
            "i=0\n"
            "while [ \"$i\" -lt 150 ]; do\n"
            "  if ! kill -0 \"$TARGET_PID\" 2>/dev/null; then break; fi\n"
            "  sleep 0.2\n"
            "  i=$((i + 1))\n"
            "done\n";
    }
    script +=
        "EXE_TARGET=\"$APP_ROOT/mahjong_tactics\"\n"
        "EXE_BAK=\"$APP_ROOT/mahjong_tactics.bak\"\n"
        "DATA_TARGET=\"$APP_ROOT/data\"\n"
        "DATA_BAK=\"$APP_ROOT/data.bak\"\n"
        "SWAPPED_EXE=0\n"
        "SWAPPED_DATA=0\n"
        "rollback() {\n"
        "  set +e\n"
        "  if [ \"$SWAPPED_EXE\" -eq 1 ] && [ -f \"$EXE_BAK\" ]; then\n"
        "    mv -f \"$EXE_BAK\" \"$EXE_TARGET\"\n"
        "  fi\n"
        "  if [ \"$SWAPPED_DATA\" -eq 1 ] && [ -d \"$DATA_BAK\" ]; then\n"
        "    rm -rf \"$DATA_TARGET\"\n"
        "    mv -f \"$DATA_BAK\" \"$DATA_TARGET\"\n"
        "  fi\n"
        "  mkdir -p \"$APP_ROOT/userdata\"\n"
        "  echo \"[UpdateError] failed to apply Linux package\" >> \"$APP_ROOT/userdata/update_error.log\"\n"
        "  rm -rf \"$STAGING_ROOT\"\n";
    if (relaunch) {
        script +=
            "  if [ -x \"$EXE_TARGET\" ]; then\n"
            "    nohup \"$EXE_TARGET\" >/dev/null 2>&1 &\n"
            "  fi\n";
    }
    script +=
        "  exit 1\n"
        "}\n"
        "rm -f \"$EXE_BAK\" || rollback\n"
        "if [ -f \"$EXE_TARGET\" ]; then\n"
        "  mv -f \"$EXE_TARGET\" \"$EXE_BAK\" || rollback\n"
        "  SWAPPED_EXE=1\n"
        "fi\n"
        "cp -f \"$PACKAGE_ROOT/mahjong_tactics\" \"$EXE_TARGET\" || rollback\n"
        "chmod 0755 \"$EXE_TARGET\" || rollback\n"
        "for name in config.example.json README.md install-desktop.sh; do\n"
        "  if [ -f \"$PACKAGE_ROOT/$name\" ]; then\n"
        "    cp -f \"$PACKAGE_ROOT/$name\" \"$APP_ROOT/$name\" || rollback\n"
        "  fi\n"
        "done\n"
        "if [ -f \"$APP_ROOT/install-desktop.sh\" ]; then chmod 0755 \"$APP_ROOT/install-desktop.sh\" || rollback; fi\n"
        "if [ -d \"$PACKAGE_ROOT/licenses\" ]; then\n"
        "  rm -rf \"$APP_ROOT/licenses\" || rollback\n"
        "  cp -r \"$PACKAGE_ROOT/licenses\" \"$APP_ROOT/licenses\" || rollback\n"
        "fi\n"
        "rm -rf \"$DATA_BAK\" || rollback\n"
        "if [ -d \"$DATA_TARGET\" ]; then\n"
        "  mv -f \"$DATA_TARGET\" \"$DATA_BAK\" || rollback\n"
        "  SWAPPED_DATA=1\n"
        "fi\n"
        "cp -r \"$PACKAGE_ROOT/data\" \"$DATA_TARGET\" || rollback\n"
        "rm -f \"$EXE_BAK\"\n"
        "rm -rf \"$DATA_BAK\"\n"
        "rm -rf \"$STAGING_ROOT\"\n";
    if (relaunch) {
        script +=
            "cd \"$APP_ROOT\" || exit 1\n"
            "nohup \"$EXE_TARGET\" >/dev/null 2>&1 &\n";
    }
    script += "exit 0\n";

    {
        std::ofstream ofs(script_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            err_out = "无法写入更新脚本";
            return false;
        }
        ofs.write(script.data(), static_cast<std::streamsize>(script.size()));
        if (!ofs.good()) {
            err_out = "写入更新脚本失败";
            return false;
        }
    }
    ::chmod(AppConfig::path_to_utf8(script_path).c_str(), 0700);

    const pid_t child = ::fork();
    if (child < 0) {
        err_out = "无法启动更新安装进程";
        return false;
    }
    if (child == 0) {
        ::setsid();
        const int devnull = ::open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            ::dup2(devnull, STDOUT_FILENO);
            ::dup2(devnull, STDERR_FILENO);
            ::close(devnull);
        }
        const std::string sp = AppConfig::path_to_utf8(script_path);
        ::execl("/bin/sh", "sh", sp.c_str(), nullptr);
        ::_exit(127);
    }
    return true;
}

#else

bool supports_self_update() {
    return false;
}

HttpTextResponse http_get_text(
    const std::string&,
    const std::string&,
    const std::atomic<bool>&) {
    return {0, "", "当前平台暂不支持自动检查更新"};
}

bool http_download_file(
    const std::string&,
    const std::string&,
    const std::filesystem::path&,
    const std::atomic<bool>&,
    const std::function<void(uint64_t, uint64_t)>&,
    std::string& err_out) {
    err_out = "当前平台暂不支持自动下载更新";
    return false;
}

std::optional<std::string> sha256_file(const std::filesystem::path&, std::string& err_out) {
    err_out = "当前平台不支持 SHA-256 校验";
    return std::nullopt;
}

bool extract_archive(
    const std::filesystem::path&,
    const std::filesystem::path&,
    std::string& err_out) {
    err_out = "当前平台暂不支持自动解压";
    return false;
}

bool launch_apply_helper(
    const std::filesystem::path&,
    const std::filesystem::path&,
    const std::filesystem::path&,
    std::string& err_out,
    std::optional<uint64_t>,
    bool) {
    err_out = "当前平台暂不支持自动覆盖安装";
    return false;
}

#endif

} // namespace mt::updater_platform
