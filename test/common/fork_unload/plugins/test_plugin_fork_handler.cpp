// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

// Loaded by the common/fork_unload suite: a module in header-only mode whose copyable_mutex.h
// registers the fork child handler as it loads. Built without _DARWIN_C_SOURCE, so it does not
// include support/plugin.h, whose resident() needs RTLD_NOLOAD.
#include <IOv2/common/copyable_mutex.h>

// What the registration returned: 0 when pthread_atfork took the handler.
extern "C" __attribute__((visibility("default"))) int iov2_test_plugin_fork_watch()
{
    return IOv2::detail::copyable_mutex_fork_watch;
}
