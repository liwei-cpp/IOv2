// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

#pragma once

// The few operating-system calls the support headers need, behind one name on
// every platform, so that test sources stay free of #ifdef _WIN32. What only
// one platform can do -- signals, O_NONBLOCK, rlimits -- is not wrapped here:
// a test of it says where it runs with support/platform_macros.h and skips
// elsewhere.

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <pthread.h>
#include <signal.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#if defined(__APPLE__)
#include <cstdint>
#include <mach-o/dyld.h>
#endif
#endif

#if defined(_WIN32)
// Declared rather than taken from <windows.h>, whose min/max macros would break
// the headers under test that a source includes after this one.
extern "C" __declspec(dllimport) unsigned long __stdcall
GetModuleFileNameW(void* hModule, wchar_t* lpFilename, unsigned long nSize);
extern "C" __declspec(dllimport) unsigned long __stdcall
WaitForSingleObject(void* hHandle, unsigned long dwMilliseconds);
extern "C" __declspec(dllimport) int __stdcall
TerminateProcess(void* hProcess, unsigned int uExitCode);
extern "C" __declspec(dllimport) int __stdcall
CloseHandle(void* hObject);
#endif

namespace iov2_test::sys
{
inline constexpr int stdin_fd = 0;
inline constexpr int stdout_fd = 1;
inline constexpr int stderr_fd = 2;

#if defined(_WIN32)

// The read end is in text mode, as the CRT opens a piped stdin; the write end
// is binary, so a test feeds exactly the bytes it names.
inline int pipe(int fds[2])
{
    if (::_pipe(fds, 65536, _O_TEXT) != 0)
        return -1;
    ::_setmode(fds[1], _O_BINARY);
    return 0;
}

inline int dup(int fd) { return ::_dup(fd); }
inline int dup2(int from, int to) { return ::_dup2(from, to); }
inline int close(int fd) { return ::_close(fd); }

inline long long write(int fd, const void* buf, std::size_t n)
{
    return ::_write(fd, buf, static_cast<unsigned int>(n));
}

inline void set_env(const char* name, const std::string& value) { ::_putenv_s(name, value.c_str()); }
inline void unset_env(const char* name) { ::_putenv_s(name, ""); }

// getenv() is deprecated by MSVC; getenv_s() reports the length it would copy.
inline bool env_is_set(const char* name)
{
    std::size_t len = 0;
    return ::getenv_s(&len, nullptr, 0, name) == 0 && len != 0;
}

// The value, or "" when unset; _dupenv_s() hands back a copy to free.
inline std::string get_env(const char* name)
{
    char* value = nullptr;
    std::size_t len = 0;
    if (::_dupenv_s(&value, &len, name) != 0 || value == nullptr)
        return {};
    std::string res(value);
    std::free(value);
    return res;
}

// freopen() is deprecated by MSVC, and freopen_s() opens the file unshared, so a
// test could not read a capture file while the stream still holds it (measured).
// The file is opened shared instead and put under the stream's descriptor.
inline bool reopen(const char* name, const char* mode, std::FILE* stream)
{
    const int oflag = mode[0] == 'w' ? (_O_WRONLY | _O_CREAT | _O_TRUNC | _O_TEXT)
                                     : (_O_RDONLY | _O_TEXT);
    int fd = -1;
    if (::_sopen_s(&fd, name, oflag, _SH_DENYNO, _S_IREAD | _S_IWRITE) != 0)
        return false;
    std::fflush(stream);
    const bool ok = ::_dup2(fd, ::_fileno(stream)) == 0;
    ::_close(fd);
    std::clearerr(stream);
    return ok;
}

inline std::filesystem::path exe_path()
{
    std::wstring buf(260, L'\0');
    while (true)
    {
        const unsigned long n = GetModuleFileNameW(nullptr, buf.data(), static_cast<unsigned long>(buf.size()));
        if (n == 0)
            throw std::runtime_error("exe_path: GetModuleFileNameW failed");
        if (n < buf.size())
            return std::filesystem::path(buf.substr(0, n));
        buf.resize(buf.size() * 2);
    }
}

// Quotes one argument the way the CRT's command-line parser splits it back.
inline std::wstring quote_arg(const std::wstring& arg)
{
    if (!arg.empty() && arg.find_first_of(L" \t\"") == std::wstring::npos)
        return arg;
    std::wstring res = L"\"";
    std::size_t backslashes = 0;
    for (wchar_t c : arg)
    {
        if (c == L'\\') { ++backslashes; continue; }
        res.append(c == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
        backslashes = 0;
        res += c;
    }
    res.append(backslashes * 2, L'\\');
    return res + L"\"";
}

#else

inline int pipe(int fds[2]) { return ::pipe(fds); }
inline int dup(int fd) { return ::dup(fd); }
inline int dup2(int from, int to) { return ::dup2(from, to); }
inline int close(int fd) { return ::close(fd); }

inline long long write(int fd, const void* buf, std::size_t n) { return ::write(fd, buf, n); }

inline void set_env(const char* name, const std::string& value) { ::setenv(name, value.c_str(), 1); }
inline void unset_env(const char* name) { ::unsetenv(name); }
inline bool env_is_set(const char* name) { return std::getenv(name) != nullptr; }

inline std::string get_env(const char* name)
{
    const char* value = std::getenv(name);
    return value != nullptr ? value : "";
}

inline bool reopen(const char* name, const char* mode, std::FILE* stream)
{
    return std::freopen(name, mode, stream) != nullptr;
}

inline std::filesystem::path exe_path()
{
#if defined(__APPLE__)
    std::uint32_t size = 0;
    ::_NSGetExecutablePath(nullptr, &size);
    std::string buf(size, '\0');
    if (::_NSGetExecutablePath(buf.data(), &size) != 0)
        throw std::runtime_error("exe_path: _NSGetExecutablePath failed");
    return std::filesystem::canonical(buf.c_str());
#else
    return std::filesystem::read_symlink("/proc/self/exe");
#endif
}

#endif

// Runs this executable again with `args` and `env_name`=`env_value` in its
// environment, and waits for it -- given a `deadline`, no longer than that: a
// child still running then is killed. Returns its exit status, or -1 if it
// could not be run, did not exit normally (a signal, a crash) or was killed.
inline int run_self(const std::vector<std::string>& args, const char* env_name, const std::string& env_value,
                    std::optional<std::chrono::milliseconds> deadline = std::nullopt)
{
    const std::filesystem::path exe = exe_path();
#if defined(_WIN32)
    std::vector<std::wstring> wargs{quote_arg(exe.native())};
    for (const std::string& a : args)
        wargs.push_back(quote_arg(std::filesystem::path(a).native()));
    std::vector<const wchar_t*> argv;
    for (const std::wstring& a : wargs)
        argv.push_back(a.c_str());
    argv.push_back(nullptr);

    // _wspawnv copies the environment at the call; the variable is set only
    // around it, so this process does not take itself for the child.
    set_env(env_name, env_value);
    const auto child = ::_wspawnv(_P_NOWAIT, exe.c_str(), argv.data());
    unset_env(env_name);
    if (child == -1)
        return -1;

    // 0x102 is WAIT_TIMEOUT. The process handle is _wspawnv's return value;
    // _cwait reaps the child, killed or not, and closes it.
    bool killed = false;
    if (deadline && WaitForSingleObject(reinterpret_cast<void*>(child),
                                        static_cast<unsigned long>(deadline->count())) == 0x102UL)
        killed = TerminateProcess(reinterpret_cast<void*>(child), 1) != 0;
    int status = 0;
    if (::_cwait(&status, child, _WAIT_CHILD) == -1 || killed)
        return -1;
    // A crash comes back as its NTSTATUS (0xC...), negative as an int.
    return status < 0 ? -1 : status;
#else
    std::vector<char*> argv{const_cast<char*>(exe.c_str())};
    for (const std::string& a : args)
        argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);

    const pid_t child = ::fork();
    if (child == -1)
        return -1;
    if (child == 0)
    {
        set_env(env_name, env_value);
        ::execv(exe.c_str(), argv.data());
        ::_exit(127);
    }

    int status = 0;
    if (deadline)
    {
        const auto end = std::chrono::steady_clock::now() + *deadline;
        pid_t done = 0;
        while ((done = ::waitpid(child, &status, WNOHANG)) == 0)
        {
            if (std::chrono::steady_clock::now() >= end)
            {
                ::kill(child, SIGKILL);
                ::waitpid(child, &status, 0);
                return -1;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        if (done != child)
            return -1;
    }
    else if (::waitpid(child, &status, 0) != child)
        return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

#if defined(_WIN32)
template <typename Fn>
unsigned __stdcall run_with_stack_thunk(void* fn)
{
    (*static_cast<Fn*>(fn))();
    return 0;
}
#else
template <typename Fn>
void* run_with_stack_thunk(void* fn)
{
    (*static_cast<Fn*>(fn))();
    return nullptr;
}
#endif

// Runs `fn` on a thread of its own whose stack is `stack_bytes`, and waits for it. std::thread
// takes no stack size; a case showing that something does not recurse deeply needs a small one.
// `fn` must not throw.
template <typename Fn>
void run_with_stack(std::size_t stack_bytes, Fn fn)
{
#if defined(_WIN32)
    // 0x10000 is STACK_SIZE_PARAM_IS_A_RESERVATION, so stack_bytes is the reserve rather than
    // the first commit; 0xFFFFFFFF is INFINITE.
    const auto thread = ::_beginthreadex(nullptr, static_cast<unsigned>(stack_bytes),
                                         &run_with_stack_thunk<Fn>, &fn, 0x10000U, nullptr);
    if (thread == 0)
        throw std::runtime_error("run_with_stack: _beginthreadex failed");
    WaitForSingleObject(reinterpret_cast<void*>(thread), 0xFFFFFFFFUL);
    CloseHandle(reinterpret_cast<void*>(thread));
#else
    pthread_attr_t attr;
    ::pthread_attr_init(&attr);
    ::pthread_attr_setstacksize(&attr, stack_bytes);
    pthread_t thread;
    const int err = ::pthread_create(&thread, &attr, &run_with_stack_thunk<Fn>, &fn);
    ::pthread_attr_destroy(&attr);
    if (err != 0)
        throw std::runtime_error("run_with_stack: pthread_create failed");
    ::pthread_join(thread, nullptr);
#endif
}
}
