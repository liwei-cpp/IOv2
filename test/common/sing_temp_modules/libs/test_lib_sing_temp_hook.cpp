// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

// Linked by the common/sing_temp_modules suite: the constructor that registers the exit hook
// of hooked_singleton, compiled here rather than where the init is.
#define IOV2_TEST_SING_TEMP_HOOK_BUILD
#include <common/sing_temp_modules/hooked_singleton.h>

namespace
{
int g_hook_runs = 0;
int g_destructions = 0;
}

hooked_singleton::hooked_singleton()
    : IOv2::sing_temp<hooked_singleton>([](hooked_singleton*) noexcept { ++g_hook_runs; })
{}

hooked_singleton::~hooked_singleton() { ++g_destructions; }

int hooked_singleton::hook_runs() noexcept { return g_hook_runs; }
int hooked_singleton::destructions() noexcept { return g_destructions; }
