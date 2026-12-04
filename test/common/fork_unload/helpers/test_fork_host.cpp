// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

// Run by the common/fork_unload suite on macOS, built for arm64e as is the copy of the plugin it
// loads: the suite's AForkAfterAPluginIsUnloadedGivesAHealthyChild in a process of its own, since
// an arm64 process cannot load an arm64e module. arm64e signs function pointers, and the pin has
// to look past the signature; a plugin left unpinned leaves its fork handlers behind, and the
// prepare handler kills this process at the fork itself.
//
// Usage: test_fork_host <plugin>. Exits 0 when all went well; otherwise says what failed on stderr.
#include <support/plugin.h>

#include <cstdio>
#include <string>

#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::fputs("usage: test_fork_host <plugin>\n", stderr);
        return 2;
    }
    namespace plugin = iov2_test::plugin;
    const char* path = argv[1];
    std::string error;
    const plugin::handle h = plugin::open(path, error);
    if (h == nullptr)
    {
        std::fprintf(stderr, "cannot load %s: %s\n", path, error.c_str());
        return 1;
    }
    auto* fork_watch = plugin::function<int()>(h, "iov2_test_plugin_fork_watch");
    if (fork_watch == nullptr || fork_watch() != 0)
    {
        std::fputs("the plugin did not register its fork handlers\n", stderr);
        return 1;
    }
    plugin::close(h);

    int result = 0;
    if (!plugin::resident(path))
    {
        std::fputs("the plugin was unloaded: it was not pinned\n", stderr);
        result = 1;
    }

    const pid_t pid = ::fork();
    if (pid == 0)
        ::_exit(0);
    int status = 0;
    if (pid == -1 || ::waitpid(pid, &status, 0) != pid)
    {
        std::fputs("fork or waitpid failed\n", stderr);
        return 1;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
    {
        std::fputs("the child of the fork did not exit cleanly\n", stderr);
        return 1;
    }
    return result;
}
