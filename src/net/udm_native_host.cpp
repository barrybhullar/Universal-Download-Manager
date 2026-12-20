#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <filesystem>
#else
#include <unistd.h>
#include <sys/wait.h>
#endif

namespace {

bool read_exact(char* buf, size_t len) {
    size_t total = 0;
    while (total < len) {
        std::cin.read(buf + total, static_cast<std::streamsize>(len - total));
        std::streamsize got = std::cin.gcount();
        if (got <= 0) return false;
        total += static_cast<size_t>(got);
    }
    return true;
}

void write_message(const std::string& json) {
    uint32_t len = static_cast<uint32_t>(json.size());
    std::cout.write(reinterpret_cast<const char*>(&len), sizeof(len));
    std::cout.write(json.data(), static_cast<std::streamsize>(len));
    std::cout.flush();
}

bool launch_udm_app() {
#ifdef _WIN32
    wchar_t self_path[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, self_path, MAX_PATH);
    std::filesystem::path exe_dir = std::filesystem::path(self_path).parent_path();
    std::filesystem::path target = exe_dir / L"UDM.exe";
    if (!std::filesystem::exists(target)) {
        wchar_t pf[MAX_PATH] = {0};
        if (GetEnvironmentVariableW(L"ProgramFiles", pf, MAX_PATH) > 0) {
            target = std::filesystem::path(pf) / L"Universal Download Manager" / L"UDM.exe";
        }
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + target.wstring() + L"\"";
    if (CreateProcessW(target.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                       DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP, nullptr,
                       target.parent_path().c_str(), &si, &pi)) {
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        return true;
    }
    return false;
#else
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        // Child process: launch the macOS app bundle via /usr/bin/open
        const char* app_path = "/Applications/Universal Download Manager.app";
        if (access(app_path, F_OK) == 0) {
            execl("/usr/bin/open", "open", app_path, static_cast<char*>(nullptr));
        } else {
            execl("/usr/bin/open", "open", "-a", "Universal Download Manager", static_cast<char*>(nullptr));
        }
        _exit(127);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return false;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
}

} // namespace

int main() {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    uint32_t msg_len = 0;
    if (!read_exact(reinterpret_cast<char*>(&msg_len), sizeof(msg_len))) {
        return 0;
    }
    if (msg_len == 0 || msg_len > 1024 * 1024) {
        write_message("{\"ok\":false,\"error\":\"invalid_length\"}");
        return 1;
    }

    std::string payload(msg_len, '\0');
    if (!read_exact(payload.data(), msg_len)) {
        return 1;
    }

    bool launched = launch_udm_app();
    if (launched) {
        write_message("{\"ok\":true,\"status\":\"launched\"}");
        return 0;
    }

    write_message("{\"ok\":false,\"error\":\"launch_failed\"}");
    return 1;
}
