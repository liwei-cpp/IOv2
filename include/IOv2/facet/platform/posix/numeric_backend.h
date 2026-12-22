// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file numeric_backend.h
 * @lang{ZH}
 * `numeric` facet 的 POSIX 后端：读取期间把调用线程切到目标 locale（`posix_locale_scope`），读 C 库的
 * 数据。布尔名称经 `nl_langinfo(YESSTR/NOSTR)` 读；标点在 macOS 上经 `localeconv()` 读，glibc
 * 上也经 `nl_langinfo`：glibc 的 `localeconv()` 把结果写进全进程共用的一个 `lconv`，别的线程（不限于
 * IOv2 的）同时调用就会换掉它的内容，线程 locale 隔离不了。macOS 的 `lconv` 每个 locale 各有一份。
 *
 * 布尔名称取自 `YESSTR`/`NOSTR`，这是 IOv2 自己的扩展：libstdc++、libc++ 与 MSVC STL 都固定
 * 用 `"true"`/`"false"`。glibc 每个 locale 存一个词（de_DE 为 `"ja"`/`"nein"`），也可能为空
 * （`C`、gv_GB）。macOS 存的是 CLDR 规定的冒号分隔列表——“通常被识别为肯定/否定回答的
 * 一组字符串”，首项为小写的本地化完整写法，如 de_DE 的 `"ja:j:JA:J:yes:y:YES:Y"`——本后端
 * 只取首项：它是唯一适合作输出的一项，整个列表用来匹配输入又会与前缀匹配冲突（`"n"`、
 * `"nein"`、`"no"` 同在否定列表里）。macOS 的 `nl_langinfo` 遇空串会回退到 C locale 的值，
 * 故那里缺数据的 locale 得到的是 `"yes"`/`"no"`，而不是空串。
 * @endif
 * @lang{EN}
 * POSIX backend of the `numeric` facet: the C library's data, read with the calling thread
 * switched to the locale meanwhile (`posix_locale_scope`). The boolean names come from
 * `nl_langinfo(YESSTR/NOSTR)`; the punctuation from `localeconv()` on macOS, and from
 * `nl_langinfo` too on glibc, whose `localeconv()` writes its result to one `lconv` the whole
 * process shares: a call made by
 * another thread meanwhile, IOv2's or not, replaces what is in it, and a thread locale is no
 * protection. macOS keeps an `lconv` for each locale.
 *
 * The boolean names come from `YESSTR`/`NOSTR`, an extension of IOv2's own: libstdc++, libc++
 * and the MSVC STL all keep `"true"`/`"false"`. glibc stores one word per locale (`"ja"`/`"nein"`
 * in de_DE), possibly an empty one (`C`, gv_GB). macOS stores the colon-separated list CLDR
 * specifies -- "strings that would normally be recognized as yes and no responses", led by
 * the lower-case native word, such as de_DE's `"ja:j:JA:J:yes:y:YES:Y"` -- and this backend
 * takes the first item alone: it is the only one fit for output, and matching input against
 * the whole list would clash with prefix matching (`"n"`, `"nein"` and `"no"` sit in the same
 * negative list). macOS's `nl_langinfo` falls back to the C locale's value for an empty
 * string, so a locale there without the data gets `"yes"`/`"no"` rather than nothing.
 * @endif
 */

#pragma once

#include <IOv2/common/clocale_wrapper.h>

#include <clocale>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <langinfo.h>
#include <optional>
#include <string>
#include <type_traits>

namespace IOv2::detail
{
/**
 * @lang{ZH}
 * 一个 locale 的数值标点与布尔名称，按 C 库给出的原样复制（读完即与 C 库的缓冲区无关）。
 * @endif
 * @lang{EN}
 * A locale's numeric punctuation and boolean names, copied as the C library gives them (so
 * nothing refers to the C library's buffers once they are read).
 * @endif
 */
struct numeric_raw_punct
{
    std::string decimal_point;   // lconv, in the locale's narrow encoding
    std::string thousands_sep;
    std::string grouping;        // lconv's bytes, not yet normalised
    std::string truename;        // in the locale's narrow encoding; empty if it names none
    std::string falsename;
    // The C library's own wide forms of the two separators; POSIX has none.
    std::optional<std::wstring> wdecimal_point;
    std::optional<std::wstring> wthousands_sep;
};

// The items of YESSTR and NOSTR. POSIX dropped them in 2001, so the macros hide under a
// strict _POSIX_C_SOURCE, which IOv2's build defines: glibc defines them for __USE_GNU only
// (its __YESSTR is always there), Apple's <_langinfo.h> only below 200112L (they are 54/55
// there). nl_langinfo answers them either way.
#if defined(YESSTR)
inline constexpr nl_item numeric_yesstr = YESSTR;
inline constexpr nl_item numeric_nostr  = NOSTR;
#elif defined(__GLIBC__)
inline constexpr nl_item numeric_yesstr = __YESSTR;
inline constexpr nl_item numeric_nostr  = __NOSTR;
#elif defined(__APPLE__)
inline constexpr nl_item numeric_yesstr = 54;
inline constexpr nl_item numeric_nostr  = 55;
#endif

// YESSTR / NOSTR, cut at macOS's first ':'.
inline std::string numeric_bool_name(const char* s)
{
    if (!s)
        return {};
#if defined(__APPLE__)
    return std::string(s, std::strcspn(s, ":"));
#else
    return s;
#endif
}

// The punctuation of loc, read with the calling thread switched to it meanwhile.
inline numeric_raw_punct numeric_read_punct(const clocale_wrapper& loc)
{
    const posix_locale_scope scope(loc.handle());
    numeric_raw_punct res;
#if defined(__GLIBC__)
    // Not localeconv(), whose lconv other threads write to; see the top of the file.
    res.decimal_point = nl_langinfo(RADIXCHAR);
    res.thousands_sep = nl_langinfo(THOUSEP);
    res.grouping      = nl_langinfo(__GROUPING);
    // "No grouping", which localeconv() gives as an empty string.
    if (res.grouping.starts_with('\177') || res.grouping.starts_with('\377'))
        res.grouping.clear();
#else
    const lconv* lc = std::localeconv(); // NOLINT(bugprone-unsafe-functions): the thread is on loc
    if (lc->decimal_point) res.decimal_point = lc->decimal_point;
    if (lc->thousands_sep) res.thousands_sep = lc->thousands_sep;
    if (lc->grouping)      res.grouping      = lc->grouping;
#endif
    res.truename = numeric_bool_name(nl_langinfo(numeric_yesstr));
    res.falsename = numeric_bool_name(nl_langinfo(numeric_nostr));
    return res;
}

// The "C"-locale snprintf and strto* numeric formats and parses floating-point values with,
// whatever the calling thread's locale: here the plain functions, the thread switched to "C"
// for the lifetime of the object (one uselocale each way). Constructing one builds
// c_clocale() on first use and throws what that throws.
class numeric_c_ops
{
public:
    numeric_c_ops() : m_scope(c_clocale().handle()) {}

    // C99's snprintf: the length needed when size is too small, negative on an error.
    template <typename... TArgs>
    int print(char* buf, std::size_t size, const char* fmt, TArgs... args) const noexcept
    {
        // Unqualified: with _FORTIFY_SOURCE, glibc may define snprintf as a macro (under clang),
        // which std::snprintf would not survive.
        return snprintf(buf, size, fmt, args...);
    }

    // strtof, strtod or strtold, as T is float, double or long double.
    template <typename T>
    T parse(const char* s, char** end) const noexcept
    {
        if constexpr (std::is_same_v<T, float>)
            return std::strtof(s, end);
        else if constexpr (std::is_same_v<T, double>)
            return std::strtod(s, end);
        else
        {
            static_assert(std::is_same_v<T, long double>);
            return std::strtold(s, end);
        }
    }

private:
    posix_locale_scope m_scope;
};
}
