// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * A program linked with the CRT's threadlocale.obj (a Link option Microsoft documents) starts in a
 * locale mode of its own: every thread keeps a locale of its own, a new one starting in "C", while
 * _configthreadlocale(0) reports global mode, and _configthreadlocale(2) does not make a thread
 * follow the global locale again. The guards took a thread reporting global mode for one that
 * follows the global locale: they saved no name and, putting it back, only set the mode, so
 * building, copying or reading a locale left the thread on the last locale they had set. Nothing
 * switches a thread any more: the thread's locale is as it was after every one of those.
 *
 * The suite is linked with threadlocale.obj on Windows (test/CMakeLists.txt); elsewhere it skips.
 */
#include <IOv2/common/clocale_wrapper.h>
#include <IOv2/cvt/platform/crt_backend.h>
#include <IOv2/facet/platform/monetary_backend.h>
#include <IOv2/facet/platform/numeric_backend.h>
#include <IOv2/facet/platform/timeio_backend.h>

#include <support/platform_macros.h>

#include <gtest/gtest.h>

#include <array>
#include <clocale>
#include <cstdio>
#include <cwchar>
#include <string>
#include <thread>

#if IOV2_TEST_WINDOWS
#include <locale.h>   // _configthreadlocale
#endif

using namespace IOv2;

// The CRT is in the state above: global mode reported, a locale per thread nonetheless.
TEST(ThreadLocaleObj, TheCrtKeepsALocalePerThreadWhileReportingGlobalMode)
{
#if IOV2_TEST_WINDOWS
    std::thread([] {
        EXPECT_EQ(_configthreadlocale(0), _DISABLE_PER_THREAD_LOCALE);
        ASSERT_NE(std::setlocale(LC_ALL, "German_Germany.1252"), nullptr);
        std::string other;
        std::thread([&] { other = std::setlocale(LC_ALL, nullptr); }).join();
        EXPECT_EQ(other, "C") << "threadlocale.obj is not linked in";
        std::setlocale(LC_ALL, "C");
    }).join();
#else
    GTEST_SKIP() << "the CRT's threadlocale.obj";
#endif
}

// Building, copying and reading locales leaves the calling thread's locale alone.
TEST(ThreadLocaleObj, BuildingAndReadingLocalesLeavesTheThreadAlone)
{
#if IOV2_TEST_WINDOWS
    std::thread([] {
        ASSERT_NE(std::setlocale(LC_ALL, "German_Germany.1252"), nullptr);
        const std::string before = std::setlocale(LC_ALL, nullptr);
        try
        {
            const clocale_wrapper japanese("Japanese_Japan.932");
            const clocale_wrapper copy(japanese);
            const clocale_wrapper user("");
            EXPECT_EQ(std::setlocale(LC_ALL, nullptr), before) << "after construction";

            const detail::numeric_raw_punct punct = detail::numeric_read_punct(copy);
            const detail::monetary_raw_punct money = detail::monetary_read_punct(copy);
            const detail::timeio_raw_data time = detail::timeio_read_data(copy);
            EXPECT_EQ(punct.decimal_point, ".");
            EXPECT_FALSE(money.currency_symbol.empty());
            EXPECT_FALSE(time.month[0].empty());
            EXPECT_EQ(std::setlocale(LC_ALL, nullptr), before) << "after the facet data";

            std::array<char, 32> buf{};
            const int n = detail::numeric_c_ops().print(buf.data(), buf.size(), "%.1f", 1.5);
            EXPECT_EQ(std::string(buf.data(), n > 0 ? static_cast<std::size_t>(n) : 0), "1.5");
            {
                const detail::clocale_ops ops(copy);
                std::mbstate_t state{};
                wchar_t wc = 0;
                EXPECT_EQ(ops.mbrtowc(&wc, "\x82\xA0", 2, state), 2U);   // HIRAGANA LETTER A in 932
                EXPECT_EQ(wc, L'\x3042');
            }
            EXPECT_EQ(std::setlocale(LC_ALL, nullptr), before) << "after converting";
        }
        catch (const std::exception& e)
        {
            ADD_FAILURE() << e.what();
        }
        EXPECT_EQ(*std::localeconv()->decimal_point, ',');
        std::setlocale(LC_ALL, "C");
    }).join();
#else
    GTEST_SKIP() << "the CRT's threadlocale.obj";
#endif
}
