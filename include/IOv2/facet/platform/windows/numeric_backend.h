// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file numeric_backend.h
 * @lang{ZH}
 * `numeric` facet 的 Windows（UCRT）后端：读 locale 自己的 `lconv`，即切换到它的线程从
 * `localeconv()` 读到的那一份（UCRT 的 `localeconv` 返回的就是它），不切换线程。
 *
 * UCRT 的 `lconv` 除窄字段外还有 `_W_decimal_point`、`_W_thousands_sep`，取自 NLS 的
 * `LOCALE_SDECIMAL`/`LOCALE_STHOUSAND`，宽字符配置直接用它们。窄字段按该 locale 的代码页
 * 编码，代码页装不下的字符会被近似：真机上 `French_France.1252` 的窄千位分隔符是 `"\xA0"`，
 * 宽的则是 U+202F。
 *
 * Windows 没有布尔名称的来源：NLS 没有这一项，系统自带的 `icu.dll` 数据里也没有（探针在
 * Windows Server 2022 的 ICU 64 与 2025 的 ICU 72 上都确认过），故布尔名称总为空，由配置类
 * 回退到 `"true"`/`"false"`，与 MSVC STL 相同。
 *
 * 浮点数按 `"C"` locale 的格式化与解析（`numeric_c_ops`）不切换线程：UCRT 的
 * `__stdio_common_vsprintf` 与 `_strtod_l` 等直接收 `"C"` 的 `_locale_t`。调用线程的 locale
 * 不受影响，也就不必起线程去确认它能否被放回，持有加载器锁时同样可用。
 * @endif
 * @lang{EN}
 * Windows (UCRT) backend of the `numeric` facet: the locale's own `lconv`, the one a thread
 * switched to it reads from `localeconv()` (the UCRT's `localeconv` returns just that), read
 * without switching a thread.
 *
 * The UCRT's `lconv` has, besides the narrow fields, `_W_decimal_point` and `_W_thousands_sep`,
 * taken from NLS's `LOCALE_SDECIMAL`/`LOCALE_STHOUSAND`, and the wide configurations use them
 * as they are. The narrow fields are in the locale's code page, which approximates what it
 * cannot hold: on real Windows the narrow thousands separator of `French_France.1252` is
 * `"\xA0"`, the wide one U+202F.
 *
 * Windows has no source of boolean names: NLS has no such item, nor does the data of the
 * system's `icu.dll` (the probe checked ICU 64 on Windows Server 2022 and ICU 72 on 2025), so
 * they are always empty and the configuration classes fall back to `"true"`/`"false"`, as the
 * MSVC STL does.
 *
 * Floating-point values are formatted and parsed in the `"C"` locale (`numeric_c_ops`) without
 * switching the thread: the UCRT's `__stdio_common_vsprintf`, `_strtod_l` and the like take the
 * `"C"` `_locale_t` itself. The calling thread's locale is left alone, so no thread is started
 * to make sure it can be put back, and this works under the loader lock too.
 * @endif
 */

#pragma once

#include <IOv2/common/clocale_wrapper.h>

#include <clocale>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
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
    std::string decimal_point;   // lconv, in the locale's code page
    std::string thousands_sep;
    std::string grouping;        // lconv's bytes, not yet normalised
    std::string truename;        // always empty: Windows names none
    std::string falsename;
    // The UCRT's own wide forms of the two separators.
    std::optional<std::wstring> wdecimal_point;
    std::optional<std::wstring> wthousands_sep;
};

// The punctuation of loc: its lconv, what localeconv() gives a thread switched to it, read
// without switching one.
inline numeric_raw_punct numeric_read_punct(const clocale_wrapper& loc)
{
    numeric_raw_punct res;
    const lconv* lc = &clocale_lconv(loc.handle());
    if (lc->decimal_point) res.decimal_point = lc->decimal_point;
    if (lc->thousands_sep) res.thousands_sep = lc->thousands_sep;
    if (lc->grouping)      res.grouping      = lc->grouping;
    res.wdecimal_point = lc->_W_decimal_point ? lc->_W_decimal_point : L"";
    res.wthousands_sep = lc->_W_thousands_sep ? lc->_W_thousands_sep : L"";
    return res;
}

// The "C"-locale snprintf and strto* numeric formats and parses floating-point values with,
// whatever the calling thread's locale: here the UCRT's forms that take a _locale_t, the
// thread untouched. Constructing one builds c_clocale() on first use and throws what that
// throws, as the POSIX one does.
class numeric_c_ops
{
public:
    numeric_c_ops() : m_loc(c_clocale().handle()->loc) {}

    // C99's snprintf: the length needed when size is too small, -1 on an encoding error.
    template <typename... TArgs>
    int print(char* buf, std::size_t size, const char* fmt, TArgs... args) const noexcept
    {
        return print_in(m_loc, buf, size, fmt, args...);
    }

    // strtof, strtod or strtold, as T is float, double or long double.
    template <typename T>
    T parse(const char* s, char** end) const noexcept
    {
        if constexpr (std::is_same_v<T, float>)
            return _strtof_l(s, end, m_loc);
        else if constexpr (std::is_same_v<T, double>)
            return _strtod_l(s, end, m_loc);
        else
        {
            static_assert(std::is_same_v<T, long double>);
            return _strtold_l(s, end, m_loc);
        }
    }

private:
    // What the UCRT's own inline snprintf does, with a locale where it passes none. A C variadic
    // function, as __stdio_common_vsprintf takes a va_list.
    static int print_in(_locale_t loc, char* buf, std::size_t size, const char* fmt, ...) noexcept   // NOLINT(cppcoreguidelines-pro-type-vararg,modernize-avoid-variadic-functions)
    {
        va_list ap;   // NOLINT(cppcoreguidelines-pro-type-vararg,cppcoreguidelines-init-variables)
        va_start(ap, fmt);   // NOLINT(cppcoreguidelines-pro-type-vararg,cppcoreguidelines-pro-bounds-array-to-pointer-decay)
        const int res = __stdio_common_vsprintf(_CRT_INTERNAL_LOCAL_PRINTF_OPTIONS | _CRT_INTERNAL_PRINTF_STANDARD_SNPRINTF_BEHAVIOR,
                                                buf, size, fmt, loc, ap);
        va_end(ap);   // NOLINT(cppcoreguidelines-pro-type-vararg,cppcoreguidelines-pro-bounds-array-to-pointer-decay)
        return res < 0 ? -1 : res;
    }

    _locale_t m_loc;   // c_clocale()'s, never freed
};
}
