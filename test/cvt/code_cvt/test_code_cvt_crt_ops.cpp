// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * detail::clocale_ops on Windows hands its _locale_t to the UCRT's _l functions instead of
 * switching the calling thread. Here it is compared with the thread-locale CRT functions on
 * a thread switched to the same locale, over every installed code page: mbrtowc on every
 * one- and two-byte input, wcrtomb on every wide character, btowc on every byte. On POSIX
 * clocale_ops is those very functions under a uselocale scope; nothing to compare.
 */
#include <IOv2/common/clocale_wrapper.h>
#include <IOv2/common/defs.h>
#include <IOv2/cvt/code_cvt.h>
#include <IOv2/cvt/platform/crt_backend.h>

#include <support/platform_macros.h>

#include <gtest/gtest.h>

#include <array>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <thread>
#include <vector>

#if IOV2_TEST_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <clocale>
#include <cstdlib>
#include <cwchar>
#include <locale.h>
#endif

using namespace IOv2;

#if IOV2_TEST_WINDOWS
namespace
{
// One line per probe, the same on both sides when they agree.
using results = std::vector<std::string>;

std::string mb_result(std::size_t r, wchar_t wc)
{
    char b[48];
    if (r == static_cast<std::size_t>(-1))
        std::snprintf(b, sizeof b, "-1");
    else if (r == static_cast<std::size_t>(-2))
        std::snprintf(b, sizeof b, "-2");
    else
        std::snprintf(b, sizeof b, "%zu U+%04X", r, static_cast<unsigned>(wc));
    return b;
}

std::string wc_result(std::size_t r, const char* bytes)
{
    std::string s = r == static_cast<std::size_t>(-1) ? "-1" : std::to_string(r);
    if (r != static_cast<std::size_t>(-1))
        for (std::size_t i = 0; i < r; ++i)
        {
            char b[4];
            std::snprintf(b, sizeof b, " %02X", static_cast<unsigned char>(bytes[i]));
            s += b;
        }
    return s;
}

// Every probe, through conv: mbrtowc(wc, s, n), wcrtomb(out, wc), btowc(c), then the
// limits. A UTF-8 locale gets btowc and wcrtomb only: the converters decode UTF-8
// themselves, and ctype's narrow takes a wcrtomb result of one byte.
template <typename Mb, typename Wc, typename Bt>
results probe(bool utf8, std::size_t mb_max, bool state_dep, Mb mb, Wc wc, Bt bt)
{
    results res;
    res.push_back("MB_CUR_MAX " + std::to_string(mb_max) + (state_dep ? " state-dependent" : ""));
    if (!utf8)
    {
        for (int x = 0; x < 256; ++x)
        {
            const std::array<char, 2> one{static_cast<char>(x), 0};
            wchar_t w = 0xFFFE;
            const std::size_t r = mb(&w, one.data(), 1);
            res.push_back(mb_result(r, w));
            for (int y = 0; y < 256; ++y)
            {
                // NUL-terminated: at a lead byte the UCRT's mbrtowc reads strlen(s) bytes.
                const std::array<char, 3> two{static_cast<char>(x), static_cast<char>(y), 0};
                w = 0xFFFE;
                const std::size_t r2 = mb(&w, two.data(), 2);
                res.push_back(mb_result(r2, w));
            }
        }
    }
    for (unsigned w = 0; w <= 0xFFFF; ++w)
    {
        std::array<char, MB_LEN_MAX> out{};
        const std::size_t r = wc(out, static_cast<wchar_t>(w));
        res.push_back(wc_result(r, out.data()));
    }
    for (int c = -1; c < 256; ++c)
        res.push_back(std::to_string(bt(c)));
    return res;
}

std::vector<std::string> g_names;
BOOL CALLBACK add_code_page(LPWSTR s)
{
    g_names.push_back("." + std::to_string(std::wcstoul(s, nullptr, 10)));
    return TRUE;
}
}
#endif

TEST(CodeCvtCrtOps, TheLocaleFunctionsAreTheThreadLocaleOnes)
{
#if IOV2_TEST_WINDOWS
    g_names = {"C",     "ja-JP", "zh-CN", "ko-KR", "zh-TW", "zh-HK", "en-US", "de-DE", "ru-RU",
               "el-GR", "ar-SA", "he-IL", "th-TH", "vi-VN", "tr-TR", "pl-PL", "en-US.utf8", ".utf8",
               "Japanese_Japan.932", "Chinese_China.936", "Korean_Korea.949", "Chinese_Taiwan.950"};
    EnumSystemCodePagesW(add_code_page, CP_INSTALLED);

    int built = 0, single = 0, multi = 0, utf8s = 0;
    std::vector<std::string> wrong;
    for (const std::string& name : g_names)
    {
        std::unique_ptr<clocale_wrapper> loc;
        try
        {
            loc = std::make_unique<clocale_wrapper>(name);
        }
        catch (const io_error&)
        {
            continue;   // a code page the CRT refuses as a locale (as 1200, 65000)
        }
        ++built;
        const unsigned cp = __acrt_get_locale_data_prefix(loc->handle()->loc)->_locale_lc_codepage;
        const bool utf8 = cp == CP_UTF8;

        const detail::clocale_ops ops(*loc);
        utf8s += utf8;
        single += !utf8 && ops.mb_cur_max() == 1;
        multi += !utf8 && ops.mb_cur_max() > 1;
        const results got = probe(
            utf8, ops.mb_cur_max(), ops.is_state_dep(),
            [&](wchar_t* w, const char* s, std::size_t n) {
                std::mbstate_t st{};
                return ops.mbrtowc(w, s, n, st);
            },
            [&](std::span<char> out, wchar_t w) {
                std::mbstate_t st{};
                return ops.wcrtomb(out, w, st);
            },
            [&](int c) { return ops.btowc(c); });

        // The reference: a fresh thread in per-thread mode, set to the locale's own name after
        // a parse of another (the CRT takes back the name it last parsed without parsing it).
        results want;
        unsigned want_cp = 0;
        std::thread([&] {
            _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
            _wsetlocale(LC_ALL, L"en-US");
            _wsetlocale(LC_ALL, L"C");
            if (std::setlocale(LC_ALL, loc->ctype_name().c_str()) == nullptr)
                return;
            want_cp = ___lc_codepage_func();
            want = probe(
                utf8, MB_CUR_MAX, std::mbtowc(nullptr, nullptr, 0) != 0,
                [](wchar_t* w, const char* s, std::size_t n) {
                    std::mbstate_t st{};
                    return std::mbrtowc(w, s, n, &st);
                },
                [](std::span<char> out, wchar_t w) {
                    std::mbstate_t st{};
                    std::size_t count = 0;
                    if (wcrtomb_s(&count, out.data(), out.size(), w, &st) != 0)
                        return static_cast<std::size_t>(-1);
                    return count;
                },
                [](int c) { return std::btowc(c); });
        }).join();

        if (want.empty() || want_cp != cp)
        {
            wrong.push_back(name + ": the reference thread is on code page " + std::to_string(want_cp)
                            + ", not " + std::to_string(cp));
            continue;
        }
        ASSERT_EQ(got.size(), want.size()) << name;
        int shown = 0;
        for (std::size_t i = 0; i < got.size(); ++i)
            if (got[i] != want[i] && shown++ < 3)
                wrong.push_back(name + " #" + std::to_string(i) + ": ops [" + got[i] + "] CRT [" + want[i] + "]");
    }
    std::printf("[          ] %zu names, %d built: %d single-byte, %d multibyte, %d UTF-8\n", g_names.size(),
                built, single, multi, utf8s);
    EXPECT_GT(multi, 3) << "the double-byte code pages are the point";
    EXPECT_TRUE(wrong.empty()) << wrong.size() << " differences, the first 20 below";
    for (std::size_t i = 0; i < wrong.size() && i < 20; ++i)
        ADD_FAILURE() << wrong[i];
#else
    GTEST_SKIP() << "on POSIX clocale_ops calls the thread-locale functions under a uselocale scope";
#endif
}

// Decoding stops at the end of the input. At a lead byte the UCRT's mbrtowc reads strlen(s)
// bytes, and what a converter decodes is not null-terminated: with a double-byte character
// last, right before a page that cannot be read, it read on into that page.
TEST(CodeCvtCrtOps, ACharacterAtTheEndOfTheInputIsReadNoFurther)
{
#if IOV2_TEST_WINDOWS
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    const std::size_t page = si.dwPageSize;
    auto* const base = static_cast<char*>(VirtualAlloc(nullptr, 2 * page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    ASSERT_NE(base, nullptr);
    DWORD old = 0;
    ASSERT_TRUE(VirtualProtect(base + page, page, PAGE_NOACCESS, &old));

    codecvt_kernel<char, wchar_t> kernel("ja-JP");
    // "あい" in code page 932, its last byte the last byte of the readable page.
    const char text[] = {'\x82', '\xa0', '\x82', '\xa2'};
    char* const from_beg = base + page - sizeof text;
    std::memcpy(from_beg, text, sizeof text);
    const char* from = from_beg;
    std::array<wchar_t, 4> out{};
    wchar_t* to = out.data();
    EXPECT_TRUE(kernel.in_helper(from, base + page, to, out.data() + out.size()));
    EXPECT_EQ(from, base + page);
    ASSERT_EQ(to, out.data() + 2);
    EXPECT_EQ(out[0], L'\u3042');
    EXPECT_EQ(out[1], L'\u3044');
    VirtualFree(base, 0, MEM_RELEASE);
#else
    GTEST_SKIP() << "the UCRT's mbrtowc only";
#endif
}
