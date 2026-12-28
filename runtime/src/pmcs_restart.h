#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>

namespace pmcs::restart {
inline std::wstring startup_dir;
inline constexpr wchar_t parent_key[] = L"PMCS_RESTART_PARENT_PID";

// Called before resolving relative paths or opening logs, saves or caches.
inline bool startup() {
    wchar_t cwd[32768];
    const auto n = GetCurrentDirectoryW(32768, cwd);
    if (n && n < 32768) startup_dir.assign(cwd, n);
    wchar_t pid[16]{};
    const auto len = GetEnvironmentVariableW(parent_key, pid, 16);
    if (!len || len >= 16) return true;
    SetEnvironmentVariableW(parent_key, nullptr);
    const auto id = wcstoul(pid, nullptr, 10);
    if (!id || id == GetCurrentProcessId()) return true;
    HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, id);
    if (!parent) return GetLastError() == ERROR_INVALID_PARAMETER; // already exited
    const auto result = WaitForSingleObject(parent, 30000);
    CloseHandle(parent);
    return result == WAIT_OBJECT_0;
}

inline bool launch() {
    wchar_t exe[32768];
    const auto n = GetModuleFileNameW(nullptr, exe, 32768);
    if (!n || n >= 32768 || startup_dir.empty()) return false;
    std::wstring args = GetCommandLineW(); // retain quoting and custom profile paths
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!SetEnvironmentVariableW(parent_key, std::to_wstring(GetCurrentProcessId()).c_str())) return false;
    const bool ok = CreateProcessW(exe, args.data(), nullptr, nullptr, FALSE, 0, nullptr,
                                   startup_dir.c_str(), &si, &pi);
    SetEnvironmentVariableW(parent_key, nullptr);
    if (!ok) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}
} // namespace pmcs::restart
