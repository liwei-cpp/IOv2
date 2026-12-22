// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

// A DLL that only includes IOv2's standard stream objects: loading it initializes them (the
// default locale resolved, the facets built) under the loader lock, and unloading it destroys
// them there.
#include <IOv2/io/objects/objects.h>

#include <support/plugin.h>

extern "C" IOV2_TEST_PLUGIN_EXPORT int iov2_test_loader_lock_ping()
{
    return 42;
}
