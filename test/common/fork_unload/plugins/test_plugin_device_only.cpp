// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

// Loaded by helpers/test_library_host.cpp: a plugin linked with libiov2 whose only IOv2 header does
// not reach iov2_export.h, so nothing pins the plugin and its dlclose drops the reference that
// kept libiov2 loaded.
#include <IOv2/device/mem_device.h>

#include <string>

#if defined(IOV2_API)
#error "mem_device.h now includes iov2_export.h, which pins this plugin: use a header that does not"
#endif

extern "C" __attribute__((visibility("default"))) int iov2_test_plugin_use_device()
{
    IOv2::mem_device<char> device(std::string("abc"));
    return device.deof() ? 1 : 0;
}
