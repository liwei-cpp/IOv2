// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file monetary_backend.h
 * @lang{ZH}
 * `monetary` facet 的 POSIX 后端：读取期间把调用线程切到目标 locale（`posix_locale_scope`），读 C 库的
 * 数据，macOS 上经 `localeconv()`，glibc 上经 `nl_langinfo`，原因见 `numeric_backend.h`。
 *
 * POSIX 的 `lconv` 带 C99 的国际格式标志（`int_p_cs_precedes` 等），原样读出。macOS 的这些
 * 标志与国内格式的相同（探针看过的 locale 全是如此），于是那里国际格式的布局与国内格式一样，
 * 例如 en_US 的国际格式没有空格：`USD1,234.56`，而 glibc 是 `USD 1,234.56`。
 * @endif
 * @lang{EN}
 * POSIX backend of the `monetary` facet: the C library's data, read with the calling thread
 * switched to the locale meanwhile (`posix_locale_scope`), from `localeconv()` on macOS and from
 * `nl_langinfo` on glibc, for the reason given in `numeric_backend.h`.
 *
 * POSIX's `lconv` carries C99's international format flags (`int_p_cs_precedes` and the
 * rest), which are read as they are. macOS sets them to the national ones (in every
 * locale the probe looked at), so the international format there is laid out like the
 * national one: en_US's has no space, `USD1,234.56`, where glibc's is `USD 1,234.56`.
 * @endif
 */

#pragma once

#include <IOv2/common/clocale_wrapper.h>

#include <climits>
#include <clocale>
#include <langinfo.h>
#include <optional>
#include <string>

namespace IOv2::detail
{
/**
 * @lang{ZH} 一组格式标志：`*_cs_precedes`、`*_sep_by_space`、`*_sign_posn`，按 `lconv` 原样保留（含 `CHAR_MAX`）。 @endif
 * @lang{EN} One set of format flags, `*_cs_precedes`, `*_sep_by_space` and `*_sign_posn`, kept as `lconv` has them (`CHAR_MAX` included). @endif
 */
struct monetary_raw_flags
{
    char cs_precedes  = CHAR_MAX;
    char sep_by_space = CHAR_MAX;
    char sign_posn    = CHAR_MAX;
};

/**
 * @lang{ZH}
 * 一个 locale 的货币格式数据，按 C 库给出的原样复制（读完即与 C 库的缓冲区无关）。
 * @endif
 * @lang{EN}
 * A locale's monetary formatting data, copied as the C library gives it (so nothing refers
 * to the C library's buffers once it is read).
 * @endif
 */
struct monetary_raw_punct
{
    std::string int_curr_symbol;     // in the locale's narrow encoding
    std::string currency_symbol;
    std::string mon_decimal_point;
    std::string mon_thousands_sep;
    std::string mon_grouping;        // lconv's bytes, not yet normalised
    std::string positive_sign;
    std::string negative_sign;
    char int_frac_digits = CHAR_MAX;
    char frac_digits     = CHAR_MAX;
    monetary_raw_flags nat_pos;
    monetary_raw_flags nat_neg;
    monetary_raw_flags int_pos;
    monetary_raw_flags int_neg;
    // The C library's own wide forms of the strings; POSIX has none.
    std::optional<std::wstring> wint_curr_symbol, wcurrency_symbol, wmon_decimal_point,
                                wmon_thousands_sep, wpositive_sign, wnegative_sign;
};

// The monetary data of loc, read with the calling thread switched to it meanwhile.
inline monetary_raw_punct monetary_read_punct(const clocale_wrapper& loc)
{
    const posix_locale_scope scope(loc.handle());
    monetary_raw_punct res;
#if defined(__GLIBC__)
    // Not localeconv(), whose lconv other threads write to; see numeric_backend.h. As
    // localeconv() does, a number of '\377' is CHAR_MAX, "not available", also where char is
    // signed, and a grouping that starts with '\177' or '\377' is an empty one.
    const auto num = [](nl_item item) -> char
    {
        const char c = *nl_langinfo(item);
        return c == '\377' ? static_cast<char>(CHAR_MAX) : c;
    };
    res.int_curr_symbol   = nl_langinfo(__INT_CURR_SYMBOL);
    res.currency_symbol   = nl_langinfo(__CURRENCY_SYMBOL);
    res.mon_decimal_point = nl_langinfo(__MON_DECIMAL_POINT);
    res.mon_thousands_sep = nl_langinfo(__MON_THOUSANDS_SEP);
    res.mon_grouping      = nl_langinfo(__MON_GROUPING);
    if (res.mon_grouping.starts_with('\177') || res.mon_grouping.starts_with('\377'))
        res.mon_grouping.clear();
    res.positive_sign     = nl_langinfo(__POSITIVE_SIGN);
    res.negative_sign     = nl_langinfo(__NEGATIVE_SIGN);
    res.int_frac_digits   = num(__INT_FRAC_DIGITS);
    res.frac_digits       = num(__FRAC_DIGITS);
    res.nat_pos = {.cs_precedes = num(__P_CS_PRECEDES), .sep_by_space = num(__P_SEP_BY_SPACE),
                   .sign_posn = num(__P_SIGN_POSN)};
    res.nat_neg = {.cs_precedes = num(__N_CS_PRECEDES), .sep_by_space = num(__N_SEP_BY_SPACE),
                   .sign_posn = num(__N_SIGN_POSN)};
    res.int_pos = {.cs_precedes = num(__INT_P_CS_PRECEDES), .sep_by_space = num(__INT_P_SEP_BY_SPACE),
                   .sign_posn = num(__INT_P_SIGN_POSN)};
    res.int_neg = {.cs_precedes = num(__INT_N_CS_PRECEDES), .sep_by_space = num(__INT_N_SEP_BY_SPACE),
                   .sign_posn = num(__INT_N_SIGN_POSN)};
#else
    const auto str = [](const char* s) { return s ? std::string(s) : std::string(); };
    const lconv* lc = std::localeconv(); // NOLINT(bugprone-unsafe-functions): the thread is on loc
    res.int_curr_symbol   = str(lc->int_curr_symbol);
    res.currency_symbol   = str(lc->currency_symbol);
    res.mon_decimal_point = str(lc->mon_decimal_point);
    res.mon_thousands_sep = str(lc->mon_thousands_sep);
    res.mon_grouping      = str(lc->mon_grouping);
    res.positive_sign     = str(lc->positive_sign);
    res.negative_sign     = str(lc->negative_sign);
    res.int_frac_digits   = lc->int_frac_digits;
    res.frac_digits       = lc->frac_digits;
    res.nat_pos = {.cs_precedes = lc->p_cs_precedes, .sep_by_space = lc->p_sep_by_space,
                   .sign_posn = lc->p_sign_posn};
    res.nat_neg = {.cs_precedes = lc->n_cs_precedes, .sep_by_space = lc->n_sep_by_space,
                   .sign_posn = lc->n_sign_posn};
    res.int_pos = {.cs_precedes = lc->int_p_cs_precedes, .sep_by_space = lc->int_p_sep_by_space,
                   .sign_posn = lc->int_p_sign_posn};
    res.int_neg = {.cs_precedes = lc->int_n_cs_precedes, .sep_by_space = lc->int_n_sep_by_space,
                   .sign_posn = lc->int_n_sign_posn};
#endif
    return res;
}
}
