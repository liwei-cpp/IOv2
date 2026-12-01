// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

// Loaded by the common/sing_temp_modules suite: an init of the user's singleton comes and goes
// here, while the program holds one of its own.
#include <common/sing_temp_modules/user_singleton.h>

#include <support/plugin.h>

// The singleton the plugin's init hands out.
extern "C" IOV2_TEST_PLUGIN_EXPORT const user_singleton* iov2_test_plugin_use_singleton()
{
    const user_singleton::init i;
    return &i.get();
}
