// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * A singleton of the user's own, used from a program and from a plugin, both built with
 * -fvisibility-inlines-hidden, Xcode's default (clang on Linux also needs
 * -fvisibility-inlines-hidden-static-local-var to hide what Apple clang hides). sing_temp kept
 * the singleton pointer in a static data member but the count and the storage in function-local
 * statics, which that switch makes one per module: the program and the plugin shared the pointer
 * and kept a count each, so the plugin's init, going away, took itself for the last, destroyed
 * the singleton and nulled the pointer under the program's init. Every piece of state is a static
 * data member now: one singleton and one count in the process.
 *
 * The program exports its symbols, for the plugin to bind to. Not built on Windows, where DLLs
 * share no inline state and each module has a singleton of its own; the test skips there. Under
 * g++ the switch hides no function-local static, so the case passes there either way.
 */
#include <common/sing_temp_modules/user_singleton.h>

#include <gtest/gtest.h>

#include <string>

#if defined(IOV2_TEST_SING_TEMP_PLUGIN)
#include <support/plugin.h>
#endif

TEST(SingTempModules, APluginsInitLeavesTheProgramsSingletonAlone)
{
#if !defined(IOV2_TEST_SING_TEMP_PLUGIN)
    GTEST_SKIP() << "needs a plugin that binds to the program's symbols";
#else
    const user_singleton::init mine;
    const user_singleton* const program_sees = &mine.get();

    namespace plugin = iov2_test::plugin;
    std::string error;
    const plugin::handle h = plugin::open(IOV2_TEST_SING_TEMP_PLUGIN, error);
    ASSERT_NE(h, nullptr) << error;
    auto* use = plugin::function<const user_singleton*()>(h, "iov2_test_plugin_use_singleton");
    ASSERT_NE(use, nullptr);
    EXPECT_EQ(use(), program_sees);
    plugin::close(h);

    ASSERT_EQ(&mine.get(), program_sees);
    ASSERT_NE(mine.get().owned, nullptr);
    EXPECT_EQ(*mine.get().owned, 42);
#endif
}
