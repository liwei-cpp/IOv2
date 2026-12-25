// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

// Run by the common/fork_unload suite in shared mode, on a plugin that is not pinned. The suite
// links libiov2 itself, which would keep the library loaded whatever the plugin does; this program
// links no IOv2, so once it has closed the plugin only the library's own pin keeps it loaded. An
// unloaded one leaves its fork handlers behind on macOS, and the prepare handler kills this
// process at the fork itself.
//
// Usage: test_library_host <plugin>. Exits 0 when all went well; otherwise says what failed on stderr.
#include <support/plugin.h>

#include <cstdio>
#include <string>

#include <dlfcn.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::fputs("usage: test_library_host <plugin>\n", stderr);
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
    auto* use_device = plugin::function<int()>(h, "iov2_test_plugin_use_device");
    if (use_device == nullptr || use_device() != 0)
    {
        std::fputs("the plugin's device did not work\n", stderr);
        return 1;
    }

    // libiov2's own path, from IOv2::detail::copyable_mutex_fork_state, which it exports.
    const void* state = ::dlsym(h, "_ZN4IOv26detail25copyable_mutex_fork_stateE");
    Dl_info info{};
    if (state == nullptr || ::dladdr(state, &info) == 0 || info.dli_fname == nullptr)
    {
        std::fputs("the plugin did not bring libiov2 with it\n", stderr);
        return 1;
    }
    const std::string library = info.dli_fname;
    plugin::close(h);

    // Not whether the plugin is gone: the loader keeps it as long as the library, whose weak
    // symbols it may have bound to the plugin's.
    int result = 0;
    if (!plugin::resident(library.c_str()))
    {
        std::fprintf(stderr, "%s was unloaded: it did not pin itself\n", library.c_str());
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
