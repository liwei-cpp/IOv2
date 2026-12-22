// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

// The host test_loader_lock.cpp starts: loads a DLL, optionally with the calling thread in
// per-thread locale mode first, and optionally unloads it.
//     test_loader_lock_host <dll> <mode> <unload>
// mode: 0 global locale mode; 1 per-thread mode with "Japanese_Japan.932" set; 2 per-thread
// mode, the locale left as it is. unload: 1 to FreeLibrary before returning.
// Exit code: 0 done; 2 bad arguments; 3 the DLL did not load or lacks its function.
#include <support/plugin.h>

#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <string>

#include <locale.h>   // _configthreadlocale

int main(int argc, char** argv)
{
    if (argc != 4)
        return 2;
    const int mode = std::atoi(argv[2]);
    if (mode != 0)
    {
        _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
        if (mode == 1 && std::setlocale(LC_ALL, "Japanese_Japan.932") == nullptr)
            std::fprintf(stderr, "[host] Japanese_Japan.932 refused; staying in the thread's locale\n");
    }

    namespace plugin = iov2_test::plugin;
    std::string error;
    const plugin::handle h = plugin::open(argv[1], error);
    if (h == nullptr)
    {
        std::fprintf(stderr, "[host] %s\n", error.c_str());
        return 3;
    }
    auto* const ping = plugin::function<int()>(h, "iov2_test_loader_lock_ping");
    if (ping == nullptr || ping() != 42)
        return 3;
    if (std::atoi(argv[3]) != 0)
        plugin::close(h);
    return 0;
}
