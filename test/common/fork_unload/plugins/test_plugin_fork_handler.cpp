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

// The fork record the plugin uses: its own, unless the dynamic linker bound it to another
// module's.
extern "C" __attribute__((visibility("default"))) const void* iov2_test_plugin_fork_state()
{
    return &IOv2::detail::copyable_mutex_fork_state;
}

// The fork mark in that record, made now if it was not yet; null where there is none.
extern "C" __attribute__((visibility("default"))) const void* iov2_test_plugin_fork_mark()
{
    return IOv2::detail::copyable_mutex_fork_mark();
}
