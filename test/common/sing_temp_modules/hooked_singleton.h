// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

#pragma once

// A singleton of the user's own that registers an exit hook, its constructor and destructor
// defined in a shared library (libs/test_lib_sing_temp_hook.cpp), built so that the library
// keeps its statics to itself: -fvisibility-ms-compat, as iov2_export.h advises, and a DLL on
// Windows anyway. The common/sing_temp_modules suite constructs its init.

#include <IOv2/common/sing_temp.h>

#if defined(_WIN32)
#if defined(IOV2_TEST_SING_TEMP_HOOK_BUILD)
#define IOV2_TEST_SING_TEMP_HOOK_API __declspec(dllexport)
#else
#define IOV2_TEST_SING_TEMP_HOOK_API __declspec(dllimport)
#endif
#else
#define IOV2_TEST_SING_TEMP_HOOK_API __attribute__((visibility("default")))
#endif

struct hooked_singleton : IOv2::sing_temp<hooked_singleton>
{
    friend IOv2::sing_temp<hooked_singleton>;

    // Counted in the library, where the hook and the destructor are.
    IOV2_TEST_SING_TEMP_HOOK_API static int hook_runs() noexcept;
    IOV2_TEST_SING_TEMP_HOOK_API static int destructions() noexcept;

private:
    IOV2_TEST_SING_TEMP_HOOK_API hooked_singleton();
    IOV2_TEST_SING_TEMP_HOOK_API ~hooked_singleton();
};
