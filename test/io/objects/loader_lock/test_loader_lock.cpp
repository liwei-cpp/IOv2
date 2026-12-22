// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * A DLL that includes IOv2's standard streams sets them up as it loads, in its static
 * initialization, under the loader lock: the default locale is resolved and the facets built.
 * Where the host's thread was in per-thread locale mode and shared the DLL's CRT (/MD), a guard
 * on that path used to start a thread to make sure the thread's locale could be put back, and
 * waited for it under the loader lock, which that thread needs to start: LoadLibrary never
 * returned, nor did FreeLibrary. No guard is left on that path on Windows: locales are built
 * with _wcreate_locale, the facets read the locale itself.
 *
 * Each case starts a host (helpers/test_loader_lock_host.cpp) and gives it a minute; one still
 * running then has hung, and is killed. Only /MD builds can hang: under /MT the DLL has a CRT
 * of its own, whose threads are all in global mode.
 */
#include <support/platform_macros.h>

#include <gtest/gtest.h>

#include <cstdio>
#include <string>

#if IOV2_TEST_WINDOWS && defined(IOV2_TEST_LOADER_LOCK_PLUGIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <filesystem>

namespace
{
// The host's exit code, or -1 if it was still running after a minute (and has been killed).
long run_host(int mode, bool unload)
{
    const std::wstring host = std::filesystem::path(IOV2_TEST_LOADER_LOCK_HOST).make_preferred().wstring();
    const std::wstring dll = std::filesystem::path(IOV2_TEST_LOADER_LOCK_PLUGIN).make_preferred().wstring();
    std::wstring cmd = L"\"" + host + L"\" \"" + dll + L"\" " + std::to_wstring(mode) + (unload ? L" 1" : L" 0");
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(host.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi) == FALSE)
        return -2;
    long res = -1;
    if (WaitForSingleObject(pi.hProcess, 60'000) == WAIT_OBJECT_0)
    {
        DWORD code = 0;
        GetExitCodeProcess(pi.hProcess, &code);
        res = static_cast<long>(code);
    }
    else
    {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, INFINITE);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return res;
}
}
#endif

TEST(LoaderLock, ADllWithTheStandardStreamsLoadsAndUnloadsInEveryLocaleMode)
{
#if !IOV2_TEST_WINDOWS
    GTEST_SKIP() << "the loader lock is Windows'";
#elif !defined(IOV2_TEST_LOADER_LOCK_PLUGIN)
    GTEST_SKIP() << "no plugin built for this consumer";
#else
#if !defined(_DLL)
    std::printf("[          ] /MT: the DLL has a CRT of its own; nothing here can hang\n");
#endif
    for (const int mode : {0, 1, 2})
        for (const bool unload : {false, true})
        {
            const long rc = run_host(mode, unload);
            EXPECT_NE(rc, -1) << "hung: mode " << mode << (unload ? ", FreeLibrary" : ", LoadLibrary");
            EXPECT_EQ(rc, 0) << "mode " << mode << (unload ? ", unloaded" : ", left loaded");
        }
#endif
}
