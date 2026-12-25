// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * A plugin in header-only mode registers copyable_mutex's fork child handler as it loads, and a
 * handler cannot be taken back. Apple's libpthread keeps it, while dyld does unload the plugin on
 * dlclose -- so on macOS the child of every later fork jumped into unmapped memory and died of
 * SIGSEGV. glibc drops it as it unloads the plugin, but does not wait for a fork under way, which
 * may have taken the handler and not yet run it: the host crashed now and then, in its forking
 * thread. On both the plugin now pins itself, and stays resident after dlclose.
 *
 * The plugin is built without _DARWIN_C_SOURCE, so the pin has to compile under the bare
 * _POSIX_C_SOURCE IOv2's CMake package gives a user, and under g++ with -fno-gnu-unique, so that
 * nothing but the pin keeps glibc from unloading it. It is built neither for the installed-shared
 * consumer, whose modules iov2_export.h pins (see plugin_unload), nor on Windows, which has no
 * fork(); the test skips there.
 *
 * arm64e signs function pointers in their high bits, and the pin has to look past the signature.
 * An arm64 process cannot load an arm64e module, so on a Mac that runs arm64e programs the suite
 * starts helpers/test_fork_host.cpp, built for arm64e, on an arm64e copy of the plugin.
 *
 * On macOS the pin must leave a plugin the host loaded with RTLD_LOCAL hidden: a dlopen without
 * RTLD_LOCAL makes dyld take a loaded image out of hiding, its weak definitions then merged into
 * those of every image loaded later.
 *
 * In shared mode libiov2 registers the handlers as well, and pins itself. A plugin whose IOv2
 * headers do not reach iov2_export.h (those of device/, say) is not pinned, and closing it
 * unloaded the library with it, its handlers left behind as above. helpers/test_library_host.cpp
 * loads such a plugin, in a process that links no IOv2 to keep the library loaded.
 */
#include <support/platform_macros.h>

#include <gtest/gtest.h>

#include <string>

#if defined(IOV2_TEST_FORK_PLUGIN)
#include <support/plugin.h>
#include <support/test_child.h>

#include <cstdlib>

#include <sys/wait.h>
#include <unistd.h>
#endif

#if defined(IOV2_TEST_FORK_PLUGIN) && IOV2_TEST_LINUX_GLIBC
#include <dlfcn.h>
#include <sys/mman.h>

#if !defined(MADV_WIPEONFORK)
#define MADV_WIPEONFORK 18
#endif
#endif

#if defined(IOV2_TEST_FORK_ARM64E_HOST) || defined(IOV2_TEST_LIBRARY_HOST)
#include <spawn.h>
#include <sys/wait.h>

extern char** environ;

namespace
{
// Runs the host on the plugin and waits for it; its wait status, or -1 if it could not be run.
int run_host(std::string host, std::string plugin)
{
    char* argv[] = {host.data(), plugin.data(), nullptr};
    pid_t pid = 0;
    int status = 0;
    if (::posix_spawn(&pid, host.c_str(), nullptr, nullptr, argv, environ) != 0
        || ::waitpid(pid, &status, 0) != pid)
        return -1;
    return status;
}
}
#endif

TEST(ForkUnload, AForkAfterAPluginIsUnloadedGivesAHealthyChild)
{
#if !defined(IOV2_TEST_FORK_PLUGIN)
    GTEST_SKIP() << "needs fork() and a plugin in header-only mode";
#else
    namespace plugin = iov2_test::plugin;
    std::string error;
    const plugin::handle h = plugin::open(IOV2_TEST_FORK_PLUGIN, error);
    ASSERT_NE(h, nullptr) << error;
    auto* fork_watch = plugin::function<int()>(h, "iov2_test_plugin_fork_watch");
    ASSERT_NE(fork_watch, nullptr);
    EXPECT_EQ(fork_watch(), 0);
    plugin::close(h);

#if IOV2_TEST_MACOS || IOV2_TEST_LINUX_GLIBC
    EXPECT_TRUE(plugin::resident(IOV2_TEST_FORK_PLUGIN)) << "the plugin was not pinned";
#endif

    const pid_t pid = ::fork();
    if (pid == 0)
        ::_exit(0);
    ASSERT_NE(pid, -1);
    int status = 0;
    ASSERT_EQ(::waitpid(pid, &status, 0), pid);
    ASSERT_TRUE(WIFEXITED(status)) << "the child died of signal " << WTERMSIG(status);
    EXPECT_EQ(WEXITSTATUS(status), 0);
#endif
}

// A plugin in header-only mode may have a fork record of its own: here it does, built with
// -fno-gnu-unique under g++ and loaded by a program that includes no IOv2 header to bind it to.
// Its mark page is part of the record, in the plugin's image, rather than mmap()ed apart.
TEST(ForkUnload, APluginsForkMarkPageIsInItsOwnImage)
{
#if !defined(IOV2_TEST_FORK_PLUGIN) || !IOV2_TEST_LINUX_GLIBC
    GTEST_SKIP() << "the mark page is Linux's";
#else
    // Whether this kernel makes such pages at all (Linux 4.14 and later), asked apart.
    const long page_size = ::sysconf(_SC_PAGESIZE);
    ASSERT_GT(page_size, 0);
    const auto size = static_cast<std::size_t>(page_size);
    void* probe = ::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    ASSERT_NE(probe, MAP_FAILED);
    const bool wipe_on_fork = ::madvise(probe, size, -1) != 0 && ::madvise(probe, size, MADV_WIPEONFORK) == 0;
    ::munmap(probe, size);
    if (!wipe_on_fork)
        GTEST_SKIP() << "no MADV_WIPEONFORK here";

    namespace plugin = iov2_test::plugin;
    std::string error;
    const plugin::handle h = plugin::open(IOV2_TEST_FORK_PLUGIN, error);
    ASSERT_NE(h, nullptr) << error;
    auto* fork_state = plugin::function<const void*()>(h, "iov2_test_plugin_fork_state");
    auto* fork_mark = plugin::function<const void*()>(h, "iov2_test_plugin_fork_mark");
    ASSERT_NE(fork_state, nullptr);
    ASSERT_NE(fork_mark, nullptr);

    // The record, and the mark with it, has to be the plugin's: in its image, as its code is.
    Dl_info code{}, state{}, mark{};
    ASSERT_NE(::dladdr(reinterpret_cast<const void*>(fork_mark), &code), 0);
    ASSERT_NE(::dladdr(fork_state(), &state), 0);
    ASSERT_EQ(state.dli_fbase, code.dli_fbase) << "the plugin's fork record is " << state.dli_fname << "'s";
    const void* const made = fork_mark();
    ASSERT_NE(made, nullptr) << "the mark page was not made: is the fork record outside anonymous memory?";
    if (::dladdr(made, &mark) != 0)
        EXPECT_EQ(mark.dli_fbase, code.dli_fbase) << "the mark page is " << mark.dli_fname << "'s";
    else
        ADD_FAILURE() << "the mark page lies outside every module";
    plugin::close(h);
#endif
}

TEST(ForkUnload, APluginLoadedLocallyStaysHidden)
{
#if !IOV2_TEST_MACOS
    GTEST_SKIP() << "the unhiding is dyld's: glibc's RTLD_LOCAL is 0, and Windows has no dlopen";
#elif !defined(IOV2_TEST_FORK_PLUGIN)
    GTEST_SKIP() << "needs a plugin in header-only mode";
#else
    // In a fresh process: the case above left the plugin loaded, and global.
    if (in_test_child())
    {
        const char* name = "iov2_test_plugin_fork_watch";
        void* h = ::dlopen(IOV2_TEST_FORK_PLUGIN, RTLD_NOW | RTLD_LOCAL);
        if (h == nullptr || ::dlsym(h, name) == nullptr) std::_Exit(1);
        if (::dlsym(RTLD_DEFAULT, name) != nullptr) std::_Exit(2);
        // The control: loaded globally, the plugin shows.
        if (::dlopen(IOV2_TEST_FORK_PLUGIN, RTLD_NOW | RTLD_GLOBAL) == nullptr) std::_Exit(3);
        if (::dlsym(RTLD_DEFAULT, name) == nullptr) std::_Exit(4);
        std::_Exit(0);
    }
    EXPECT_EQ(run_test_child("ForkUnload.APluginLoadedLocallyStaysHidden"), 0)
        << "1: the plugin did not load; 2: its pin made it global; 3, 4: the control failed";
#endif
}

TEST(ForkUnload, AnArm64ePluginIsPinnedToo)
{
#if !defined(IOV2_TEST_FORK_ARM64E_HOST)
    GTEST_SKIP() << "needs a Mac that runs arm64e programs, and the release or debug mode";
#else
    const int status = run_host(IOV2_TEST_FORK_ARM64E_HOST, IOV2_TEST_FORK_ARM64E_PLUGIN);
    ASSERT_NE(status, -1) << "the arm64e host could not be run";
    ASSERT_TRUE(WIFEXITED(status)) << "the arm64e host died of signal " << WTERMSIG(status);
    EXPECT_EQ(WEXITSTATUS(status), 0) << "the arm64e host says why above";
#endif
}

TEST(ForkUnload, TheLibraryStaysLoadedAfterAnUnpinnedPlugin)
{
#if !defined(IOV2_TEST_LIBRARY_HOST)
    GTEST_SKIP() << "needs fork() and the installed shared library";
#else
    const int status = run_host(IOV2_TEST_LIBRARY_HOST, IOV2_TEST_DEVICE_PLUGIN);
    ASSERT_NE(status, -1) << "the host could not be run";
    ASSERT_TRUE(WIFEXITED(status)) << "the host died of signal " << WTERMSIG(status);
    EXPECT_EQ(WEXITSTATUS(status), 0) << "the host says why above";
#endif
}
