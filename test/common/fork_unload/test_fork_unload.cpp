// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * A plugin in header-only mode registers copyable_mutex's fork child handler as it loads, and a
 * handler cannot be taken back. glibc drops it when it unloads the plugin; Apple's libpthread
 * keeps it, while dyld does unload the plugin on dlclose -- so on macOS the child of every later
 * fork jumped into unmapped memory and died of SIGSEGV. There the plugin now pins itself, and
 * stays resident after dlclose.
 *
 * The plugin is built without _DARWIN_C_SOURCE, so the pin has to compile under the bare
 * _POSIX_C_SOURCE IOv2's CMake package gives a user, and under g++ with -fno-gnu-unique, so that
 * glibc does unload it. It is built neither for the installed-shared consumer, whose modules
 * iov2_export.h pins (see plugin_unload), nor on Windows, which has no fork(); the test skips there.
 *
 * arm64e signs function pointers in their high bits, and the pin has to look past the signature.
 * An arm64 process cannot load an arm64e module, so on a Mac that runs arm64e programs the suite
 * starts helpers/test_fork_host.cpp, built for arm64e, on an arm64e copy of the plugin.
 *
 * On macOS the pin must leave a plugin the host loaded with RTLD_LOCAL hidden: a dlopen without
 * RTLD_LOCAL makes dyld take a loaded image out of hiding, its weak definitions then merged into
 * those of every image loaded later.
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

#if defined(IOV2_TEST_FORK_ARM64E_HOST)
#include <spawn.h>

extern char** environ;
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

#if IOV2_TEST_MACOS
    EXPECT_TRUE(plugin::resident(IOV2_TEST_FORK_PLUGIN));
#elif IOV2_TEST_LINUX_GLIBC
    EXPECT_FALSE(plugin::resident(IOV2_TEST_FORK_PLUGIN));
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
    char host[] = IOV2_TEST_FORK_ARM64E_HOST;
    char plugin[] = IOV2_TEST_FORK_ARM64E_PLUGIN;
    char* argv[] = {host, plugin, nullptr};
    pid_t pid = 0;
    ASSERT_EQ(::posix_spawn(&pid, host, nullptr, nullptr, argv, environ), 0);
    int status = 0;
    ASSERT_EQ(::waitpid(pid, &status, 0), pid);
    ASSERT_TRUE(WIFEXITED(status)) << "the arm64e host died of signal " << WTERMSIG(status);
    EXPECT_EQ(WEXITSTATUS(status), 0) << "the arm64e host says why above";
#endif
}
