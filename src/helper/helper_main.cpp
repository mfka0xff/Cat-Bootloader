#include "cli_shell.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

#include <filesystem>
#include <string>
#include <vector>

namespace {

#ifdef _WIN32
std::string wide_to_u8(const wchar_t* ws) {
    if (!ws || !*ws) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws, -1, out.data(), n, nullptr, nullptr);
    return out;
}
#endif

}

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    wchar_t mod_buf[MAX_PATH * 4]{};
    DWORD mlen = GetModuleFileNameW(nullptr, mod_buf, MAX_PATH * 4);
    std::string exe_dir = ".";
    if (mlen > 0) {
        std::filesystem::path mp(mod_buf);
        if (mp.has_parent_path()) {
            auto u8 = mp.parent_path().u8string();
            exe_dir.assign(reinterpret_cast<const char*>(u8.data()), u8.size());
        }
    }

    CliShell shell(exe_dir);
    int wargc = 0;
    LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
    if (wargv && wargc > 1) {
        std::vector<std::string> args;
        for (int i = 1; i < wargc; ++i) args.push_back(wide_to_u8(wargv[i]));
        LocalFree(wargv);
        int rc = shell.run_command(args);
        return (rc == -1) ? 0 : rc;
    }
    if (wargv) LocalFree(wargv);
    (void)argc;
    (void)argv;
    return shell.run_interactive();
#else
    std::string exe_dir = ".";
    if (argc > 0 && argv[0]) {
        std::filesystem::path p(argv[0]);
        if (p.has_parent_path()) exe_dir = p.parent_path().string();
    }

    CliShell shell(exe_dir);
    if (argc > 1) {
        std::vector<std::string> args;
        for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
        int rc = shell.run_command(args);
        return (rc == -1) ? 0 : rc;
    }
    return shell.run_interactive();
#endif
}
