// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

// clocale_wrapper in a static destructor, which runs after main. Apart from
// test_clocale_wrapper.cpp, whose <windows.h> clashes with support/test_child.h.

#include <IOv2/common/clocale_wrapper.h>

#include <support/platform_macros.h>
#include <support/test_child.h>

#include <gtest/gtest.h>

#include <clocale>
#include <cstdlib>
#include <string>

using namespace IOv2;

// The main thread's thread_local objects are destroyed before its static ones. Constructing a
// wrapper on a thread in per-thread mode asks the Windows backend's per-thread cache whether the
// thread can be put back; in a static destructor that cache was already destroyed, and the debug
// CRT stopped the process there. Run in a child, as it happens after main.
TEST(ClocaleWrapperWindows, AWrapperBuiltInAStaticDestructorAfterTheThreadLocalsAreGone)
{
#if IOV2_TEST_WINDOWS
    if (!in_test_child())
    {
        EXPECT_EQ(run_test_child("ClocaleWrapperWindows.AWrapperBuiltInAStaticDestructorAfterTheThreadLocalsAreGone"), 0);
        return;
    }

    struct late_user
    {
        ~late_user()
        {
            // Twice: the second would find the first's answer in the cache.
            for (int i = 0; i < 2; ++i)
                if (clocale_wrapper("de-DE").ctype_name().empty()) std::_Exit(3);
            if (std::string(std::setlocale(LC_ALL, nullptr)) != "German_Germany.1252") std::_Exit(4);
        }
    };
    _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
    ASSERT_NE(std::setlocale(LC_ALL, "German_Germany.1252"), nullptr);
    static late_user user;
    (void)clocale_wrapper("de-DE");   // the cache in use before main ends
#else
    GTEST_SKIP() << "the CRT's per-thread locale mode";
#endif
}
