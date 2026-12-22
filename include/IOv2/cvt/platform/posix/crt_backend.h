// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file crt_backend.h
 * @lang{ZH}
 * 转换器与 `ctype` 所用 C 运行库函数的 POSIX 后端：`clocale_ops` 持有期间以
 * `posix_locale_scope` 把调用线程切到 `clocale_wrapper` 的 locale，成员直接调用标准函数。
 * glibc 没有 `mbrtowc_l` 一类函数，只能这样做。
 * @endif
 * @lang{EN}
 * POSIX backend of the C runtime functions the converters and `ctype` use: while a
 * `clocale_ops` lives, a `posix_locale_scope` keeps the calling thread on the
 * `clocale_wrapper`'s locale, and the members call the standard functions directly. glibc has
 * no `mbrtowc_l` and the like, so there is no other way.
 * @endif
 */

#pragma once

#include <IOv2/common/clocale_wrapper.h>

#include <cstddef>
#include <cstdlib>
#include <cwchar>
#include <span>

namespace IOv2::detail
{
/**
 * @lang{ZH}
 * 按一个 `clocale_wrapper` 的 locale 做多字节转换，约定见 Windows 后端的同名类。这里在构造时
 * 切换调用线程（`uselocale`），析构时切回。
 *
 * @throws io_error 构造时 `loc` 已被移走。
 * @endif
 * @lang{EN}
 * Multibyte conversion in a `clocale_wrapper`'s locale; the contract is that of the Windows
 * backend's class of this name. Here the calling thread is switched (`uselocale`) at
 * construction and back at destruction.
 *
 * @throws io_error At construction, if `loc` has been moved from.
 * @endif
 */
class clocale_ops
{
public:
    explicit clocale_ops(const clocale_wrapper& loc)
        : m_scope(handle_of(loc))
    {}

    clocale_ops(const clocale_ops&) = delete;
    clocale_ops& operator=(const clocale_ops&) = delete;
    clocale_ops(clocale_ops&&) = delete;
    clocale_ops& operator=(clocale_ops&&) = delete;
    ~clocale_ops() = default;

    [[nodiscard]] std::size_t mb_cur_max() const noexcept { return MB_CUR_MAX; }

    [[nodiscard]] bool is_state_dep() const noexcept
    {
        return std::mbtowc(nullptr, nullptr, 0) != 0; // NOLINT(bugprone-unsafe-functions): the thread is on this locale
    }

    std::size_t mbrtowc(wchar_t* wc, const char* s, std::size_t n, std::mbstate_t& state) const noexcept
    {
        return std::mbrtowc(wc, s, n, &state); // NOLINT(bugprone-unsafe-functions): the thread is on this locale
    }

    // to.size() is for the Windows backend; the caller makes it at least mb_cur_max().
    std::size_t wcrtomb(std::span<char> to, wchar_t ch, std::mbstate_t& state) const noexcept
    {
        return std::wcrtomb(to.data(), ch, &state); // NOLINT(bugprone-unsafe-functions): the thread is on this locale
    }

    [[nodiscard]] wint_t btowc(int c) const noexcept
    {
        return std::btowc(c); // NOLINT(bugprone-unsafe-functions): the thread is on this locale
    }

private:
    static clocale_handle handle_of(const clocale_wrapper& loc)
    {
        if (!loc.handle())
            throw io_error("clocale_ops: wrapper is in moved-from state");
        return loc.handle();
    }

    posix_locale_scope m_scope;
};
}
