// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file crt_backend.h
 * @lang{ZH}
 * 转换器与 `ctype` 所用 C 运行库函数的 Windows（UCRT）后端：`clocale_ops` 把 `clocale_wrapper`
 * 的 `_locale_t` 直接交给 UCRT 的 `_l` 函数，不切换任何线程的 locale。
 *
 * UCRT 没有 `_mbrtowc_l`、`_btowc_l`，`mbrtowc`、`btowc` 由 `_mbtowc_l` 与 `_isleadbyte_l`
 * 拼成；`wcrtomb` 用 `_wctomb_s_l`。Windows 的代码页没有依赖状态的编码，`mbstate_t` 用不着：
 * 调用方只从初始状态调用，状态也始终留在初始值。真机上逐个比对过全部 140 个已安装的代码页：
 * 全部单字节、双字节输入的 `mbrtowc`，全部 65536 个宽字符的 `wcrtomb`，全部字节的 `btowc`，
 * 返回值、写出的字符与字节都与在切换到同一 locale 的线程上调 CRT 的结果相同，包括 UCRT 把
 * "前导字节 + 非法尾字节"解成缺省字符（932 为 U+30FB，936 为 `?`）的做法。测试
 * `test_code_cvt_crt_ops.cpp` 在 Windows CI 上重复这一比对。
 * @endif
 * @lang{EN}
 * Windows (UCRT) backend of the C runtime functions the converters and `ctype` use:
 * `clocale_ops` hands the `clocale_wrapper`'s `_locale_t` straight to the UCRT's `_l`
 * functions, switching no thread's locale.
 *
 * The UCRT has no `_mbrtowc_l` or `_btowc_l`; `mbrtowc` and `btowc` are made of `_mbtowc_l`
 * and `_isleadbyte_l`, and `wcrtomb` is `_wctomb_s_l`. No Windows code page is a
 * state-dependent encoding, so the `mbstate_t` goes unused: callers call from the initial
 * state, and it stays there. On a real Windows, all 140 installed code pages were compared:
 * `mbrtowc` on every one- and two-byte input, `wcrtomb` on all 65536 wide characters and
 * `btowc` on every byte give the same results, characters and bytes as the CRT called on a
 * thread switched to the same locale, the UCRT's decoding of a lead byte followed by an
 * invalid trail byte as the default character (U+30FB under 932, `?` under 936) included.
 * The test `test_code_cvt_crt_ops.cpp` repeats that comparison on Windows CI.
 * @endif
 */

#pragma once

#include <IOv2/common/clocale_wrapper.h>

#include <cctype>   // _isleadbyte_l
#include <cerrno>
#include <clocale>  // __acrt_get_locale_data_prefix
#include <cstddef>
#include <cstdio>
#include <cstdlib>  // _mbtowc_l, _wctomb_s_l, ___mb_cur_max_l_func
#include <cwchar>
#include <span>

namespace IOv2::detail
{
/**
 * @lang{ZH}
 * 按一个 `clocale_wrapper` 的 locale 做多字节转换。各成员与同名的 C 函数同义，只是读的是这个
 * locale，而不是调用线程的。对象只在一次操作期间存在，不得比 `clocale_wrapper` 活得长。
 *
 * POSIX 后端以 `uselocale` 切换调用线程实现，持有期间线程的 locale 就是这个 locale；Windows
 * 后端不切换。所以持有期间只能经成员转换：直接调用 `mbrtowc` 等函数，在 POSIX 上碰巧可用，在
 * Windows 上则悄悄按线程原来的 locale 进行。clang-tidy 的 `bugprone-unsafe-functions` 在 CI 上
 * 拦住这类调用。
 *
 * 不适用于 UTF-8 的 locale（代码页 65001）的 `mbrtowc`：那里转换器自己解码，不经 C 库。
 * @endif
 * @lang{EN}
 * Multibyte conversion in a `clocale_wrapper`'s locale. Each member means what the C function
 * of its name does, except that it reads this locale rather than the calling thread's. An
 * object lives for one operation and must not outlive the `clocale_wrapper`.
 *
 * The POSIX backend switches the calling thread with `uselocale`, so there the thread's locale
 * is this one while the object lives; the Windows backend switches nothing. So convert only
 * through the members meanwhile: a direct call to `mbrtowc` and the like happens to work on
 * POSIX and quietly runs in the thread's own locale on Windows. clang-tidy's
 * `bugprone-unsafe-functions` stops such calls on CI.
 *
 * Not for `mbrtowc` in a UTF-8 locale (code page 65001): the converters decode that
 * themselves, without the C library.
 * @endif
 */
class clocale_ops
{
public:
    /**
     * @lang{ZH} @throws io_error `loc` 已被移走（与 `clocale_user` 相同）。 @endif
     * @lang{EN} @throws io_error `loc` has been moved from (as with `clocale_user`). @endif
     */
    explicit clocale_ops(const clocale_wrapper& loc)
        : m_loc(locale_of(loc))
        , m_mb_max(___mb_cur_max_l_func(m_loc))
        , m_utf8(__acrt_get_locale_data_prefix(m_loc)->_locale_lc_codepage == 65001)
    {}

    clocale_ops(const clocale_ops&) = delete;
    clocale_ops& operator=(const clocale_ops&) = delete;
    clocale_ops(clocale_ops&&) = delete;
    clocale_ops& operator=(clocale_ops&&) = delete;
    ~clocale_ops() = default;

    /**
     * @lang{ZH} 即 `MB_CUR_MAX`。 @endif
     * @lang{EN} `MB_CUR_MAX`. @endif
     */
    [[nodiscard]] std::size_t mb_cur_max() const noexcept { return static_cast<std::size_t>(m_mb_max); }

    /**
     * @lang{ZH} 即 `mbtowc(nullptr, nullptr, 0) != 0`：Windows 上恒为 `false`。 @endif
     * @lang{EN} `mbtowc(nullptr, nullptr, 0) != 0`: always `false` on Windows. @endif
     */
    [[nodiscard]] bool is_state_dep() const noexcept { return false; }

    /**
     * @lang{ZH}
     * 即 `mbrtowc(wc, s, n, &state)`，`wc` 不得为空，`state` 须为初始状态，调用后仍是初始状态。
     * 只有一个前导字节时返回 `-2`，不把它存进 `state`：调用方留着它，等字节够了从它开始再交
     * 一次。至多读 `s` 的两个字节；UCRT 的 `mbrtowc` 遇到前导字节时按 `strlen(s)` 读，`s` 不以
     * NUL 结尾时会读出界。
     * @endif
     * @lang{EN}
     * `mbrtowc(wc, s, n, &state)`, `wc` not null, with `state` in its initial state, where it
     * stays. A lead byte alone gives `-2` without being stored in `state`: the caller keeps it
     * and hands it over again, from it on, once there are bytes enough. At most two bytes of
     * `s` are read; the UCRT's `mbrtowc` reads `strlen(s)` of them at a lead byte, past the end
     * of an `s` that is not null-terminated.
     * @endif
     */
    std::size_t mbrtowc(wchar_t* wc, const char* s, std::size_t n, [[maybe_unused]] std::mbstate_t& state) const noexcept
    {
        if (n == 0)
            return static_cast<std::size_t>(-2);
        int len = 1;
        if (m_mb_max > 1 && _isleadbyte_l(static_cast<unsigned char>(*s), m_loc) != 0)
        {
            if (n < 2)
                return static_cast<std::size_t>(-2);
            len = 2;
            // A lead byte and an invalid trail byte other than NUL still give 2: the UCRT
            // takes what MultiByteToWideChar left in *wc though it failed. Windows leaves the
            // default character there (U+30FB under 932, '?' under 936); Wine leaves nothing,
            // and the caller would see two bytes go by without a character.
            *wc = L'\0';
        }
        const int r = _mbtowc_l(wc, s, static_cast<std::size_t>(len), m_loc);
        if (r < 0)
        {
            errno = EILSEQ;
            return static_cast<std::size_t>(-1);
        }
        return static_cast<std::size_t>(r);
    }

    /**
     * @lang{ZH}
     * 即 `wcrtomb(to.data(), ch, &state)`，`state` 的约定同 `mbrtowc`。`to.size()` 须不小于
     * `mb_cur_max()`。
     *
     * @return 写入的字节数；`ch` 无法编码时为 `static_cast<std::size_t>(-1)`。
     * @endif
     * @lang{EN}
     * `wcrtomb(to.data(), ch, &state)`, `state` as for `mbrtowc`. `to.size()` must be at least
     * `mb_cur_max()`.
     *
     * @return The number of bytes written, or `static_cast<std::size_t>(-1)` if `ch` cannot be
     *         encoded.
     * @endif
     */
    std::size_t wcrtomb(std::span<char> to, wchar_t ch, [[maybe_unused]] std::mbstate_t& state) const noexcept
    {
        int count = 0;
        // As with wcrtomb_s, a refusal is either an error code or a count of -1.
        if (_wctomb_s_l(&count, to.data(), to.size(), ch, m_loc) != 0 || count < 0)
            return static_cast<std::size_t>(-1);
        return static_cast<std::size_t>(count);
    }

    /**
     * @lang{ZH}
     * 即 `btowc(c)`。UTF-8 的 locale 下，与 UCRT 的 `btowc` 一样，只有 0x80 以下的字节是字符。
     * @endif
     * @lang{EN}
     * `btowc(c)`. In a UTF-8 locale, as with the UCRT's `btowc`, only the bytes below 0x80 are
     * characters.
     * @endif
     */
    [[nodiscard]] wint_t btowc(int c) const noexcept
    {
        if (c == EOF)
            return WEOF;
        const auto byte = static_cast<unsigned char>(c);
        if (m_utf8)
            return byte < 0x80 ? static_cast<wint_t>(byte) : WEOF;
        if (m_mb_max > 1 && _isleadbyte_l(byte, m_loc) != 0)
            return WEOF;
        const char b = static_cast<char>(byte);
        wchar_t wc = 0;
        if (_mbtowc_l(&wc, &b, 1, m_loc) < 0)
            return WEOF;
        return static_cast<wint_t>(wc);
    }

private:
    static _locale_t locale_of(const clocale_wrapper& loc)
    {
        if (!loc.handle())
            throw io_error("clocale_ops: wrapper is in moved-from state");
        return loc.handle()->loc;
    }

    _locale_t m_loc;
    int m_mb_max;
    bool m_utf8;
};
}
