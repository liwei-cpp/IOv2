// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file code_cvt.h
 * @lang{ZH}
 * 字符编码转换器（code_cvt）及底层编码内核（codecvt_kernel）的定义文件。
 * 本文件提供两种编码内核实现：
 * - `codecvt_kernel<char, TInt>`：基于区域设置（locale）的多字节编码内核，
 *   通过 C 标准库的 mbrtowc / wcrtomb 在 char 与 wchar_t/char32_t 之间转换。
 * - `codecvt_kernel<char8_t, TInt>`：无状态 UTF-8 编码内核，
 *   直接在 char8_t 与 char32_t/wchar_t 之间转换；16 位 `wchar_t`（Windows）另有一份
 *   处理代理对的特化。
 * 以及基于上述内核的通用编码转换器 `code_cvt` 及其对应的工厂类 `code_cvt_creator`。
 * @endif
 *
 * @lang{EN}
 * Definition file for the character encoding converter (code_cvt) and its
 * underlying encoding kernels (codecvt_kernel). This file provides two kernel
 * implementations:
 * - `codecvt_kernel<char, TInt>`: A locale-based multi-byte encoding kernel that
 *   converts between char and wchar_t/char32_t via the C standard library's
 *   mbrtowc / wcrtomb functions.
 * - `codecvt_kernel<char8_t, TInt>`: A stateless UTF-8 encoding kernel that
 *   converts directly between char8_t and char32_t/wchar_t; 16-bit `wchar_t` (Windows)
 *   has a specialization of its own that handles surrogate pairs.
 * Along with the generic encoding converter `code_cvt` built on these kernels,
 * and the corresponding factory class `code_cvt_creator`.
 * @endif
 */
#pragma once
#include <IOv2/common/clocale_wrapper.h>
#include <IOv2/common/defs.h>
#include <IOv2/common/metafunctions.h>
#include <IOv2/cvt/abs_cvt.h>
#include <IOv2/cvt/cvt_concepts.h>
#include <IOv2/cvt/platform/crt_backend.h>

#include <algorithm>
#include <array>
#include <climits>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <exception>
#include <functional>
#include <limits>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

namespace IOv2
{
/**
 * @lang{ZH}
 * 字符编码转换内核的主模板前向声明（不提供通用实现）。
 * 仅为以下特化版本提供实现：
 * - `codecvt_kernel<char, TInt>`：基于区域设置的多字节编码内核。
 * - `codecvt_kernel<char8_t, TInt>`：无状态 UTF-8 编码内核。
 * @endif
 *
 * @lang{EN}
 * Primary template forward declaration for the character encoding conversion kernel
 * (no generic implementation is provided). Only the following specializations
 * are implemented:
 * - `codecvt_kernel<char, TInt>`: Locale-based multi-byte encoding kernel.
 * - `codecvt_kernel<char8_t, TInt>`: Stateless UTF-8 encoding kernel.
 * @endif
 */
template <typename TExt, typename TInt>
struct codecvt_kernel;

namespace detail
{
    /**
     * @lang{ZH}
     * `utf8_decode_one` 的结果：`ok` 解出一个字符；`short_input` 剩下的字节是一个字符的
     * 开头但不够长；`bad` 无效序列。
     * @endif
     *
     * @lang{EN}
     * The outcome of `utf8_decode_one`: `ok`, a character decoded; `short_input`, the bytes
     * left start a character but are too few; `bad`, an invalid sequence.
     * @endif
     */
    enum class utf8_status : std::uint8_t { ok, short_input, bad };

    // The byte's value, 0 to 255 whether or not char is signed. The UTF-8 code below takes
    // char8_t (the UTF-8 kernels) or char (the locale kernel under a UTF-8 locale on Windows):
    // one cannot be read through a pointer to the other, char8_t lacking char's aliasing
    // privilege, so it is instantiated for each.
    template <typename TByte>
        requires (std::is_same_v<TByte, char8_t> || std::is_same_v<TByte, char>)
    constexpr uint32_t utf8_unit(TByte b) noexcept
    {
        return static_cast<unsigned char>(b);
    }

    /**
     * @lang{ZH}
     * 解码 `from` 处的一个 UTF-8 字符，得到码点（要求 `from != from_end`）。严格按 RFC 3629：
     * 拒绝超长编码、代理码点、0x10FFFF 以上的码点及格式错误的续接字节。返回 `ok` 时 `cp`
     * 为码点、`from` 越过该字符；否则两者不变（`from` 停在该字符的开头）。码点如何变成
     * 内部单元由各 UTF-8 内核决定。
     * @endif
     *
     * @lang{EN}
     * Decode the UTF-8 character at `from` into a code point (`from != from_end` required),
     * strictly per RFC 3629: overlong encodings, surrogate code points, values above
     * 0x10FFFF and malformed continuation bytes are rejected. On `ok`, `cp` is the code
     * point and `from` moves past the character; otherwise both are left alone (`from`
     * stays at the character's start). How the code point becomes internal units is up
     * to each UTF-8 kernel.
     * @endif
     */
    template <typename TByte>
        requires (std::is_same_v<TByte, char8_t> || std::is_same_v<TByte, char>)
    constexpr utf8_status utf8_decode_one(const TByte*& from, const TByte* from_end,
                                          char32_t& cp) noexcept
    {
        const auto c1 = utf8_unit(*from);
        if (c1 < 0x80U) [[likely]]
        {
            cp = c1;
            from += 1;
            return utf8_status::ok;
        }
        if (c1 < 0xE0U)
        {
            if (c1 < 0xC0U) [[unlikely]]
                return utf8_status::bad;
            if (from_end - from < 2) return utf8_status::short_input;
            auto c2 = utf8_unit(from[1]);
            if ((c2 & 0xC0U) != 0x80U) [[unlikely]]
                return utf8_status::bad;
            const auto encoded = c2 + (c1 << 6);
            constexpr auto prefix_bias = (0xC0U << 6) + 0x80U;
            const auto c = encoded - prefix_bias;
            if (c < 0x80U) return utf8_status::bad;
            cp = c;
            from += 2;
            return utf8_status::ok;
        }
        if (c1 < 0xF0U)
        {
            if (from_end - from < 3) return utf8_status::short_input;
            auto c2 = utf8_unit(from[1]);
            auto c3 = utf8_unit(from[2]);
            if (((c2 & 0xC0U) != 0x80U) || ((c3 & 0xC0U) != 0x80U)) [[unlikely]]
                return utf8_status::bad;
            const auto encoded = c3 + (c2 << 6) + (c1 << 12);
            constexpr auto prefix_bias = (0xE0U << 12) + (0x80U << 6) + 0x80U;
            const auto c = encoded - prefix_bias;
            if (c < 0x800U) return utf8_status::bad;
            if (c >= 0xD800U && c <= 0xDFFFU) [[unlikely]]
                return utf8_status::bad;
            cp = c;
            from += 3;
            return utf8_status::ok;
        }
        if (c1 < 0xF8U)
        {
            if (from_end - from < 4) return utf8_status::short_input;
            auto c2 = utf8_unit(from[1]);
            auto c3 = utf8_unit(from[2]);
            auto c4 = utf8_unit(from[3]);
            if (((c2 & 0xC0U) != 0x80U) || ((c3 & 0xC0U) != 0x80U) || ((c4 & 0xC0U) != 0x80U)) [[unlikely]]
                return utf8_status::bad;
            const auto encoded = c4 + (c3 << 6) + (c2 << 12) + (c1 << 18);
            constexpr auto prefix_bias =
                (0xF0U << 18) + (0x80U << 12) + (0x80U << 6) + 0x80U;
            const auto c = encoded - prefix_bias;
            if (c < 0x10000U || c > 0x10FFFFU) return utf8_status::bad;
            cp = c;
            from += 4;
            return utf8_status::ok;
        }
        return utf8_status::bad;
    }

    /**
     * @lang{ZH}
     * 把码点 `cp` 编码为 UTF-8 写到 `to`（要求至少还有 4 字节），`to` 随之推进。代理码点与
     * 0x10FFFF 以上的值返回 `false`，什么也不写。内部单元如何组成码点由各 UTF-8 内核决定。
     * @endif
     *
     * @lang{EN}
     * Encode code point `cp` as UTF-8 at `to` (4 bytes of room required), advancing `to`.
     * A surrogate code point or a value above 0x10FFFF returns `false` and writes nothing.
     * How internal units make up the code point is up to each UTF-8 kernel.
     * @endif
     */
    template <typename TByte>
        requires (std::is_same_v<TByte, char8_t> || std::is_same_v<TByte, char>)
    constexpr bool utf8_encode_one(char32_t cp, TByte*& to) noexcept
    {
        const auto c = static_cast<uint32_t>(cp);
        if (0xD800U <= c && c <= 0xDFFFU) [[unlikely]]
            return false;

        if (c < 0x80U)
            *to++ = static_cast<TByte>(c);
        else if (c <= 0x7ffU)
        {
            *to++ = static_cast<TByte>((c >> 6) + 0xC0U);
            *to++ = static_cast<TByte>((c & 0x3FU) + 0x80U);
        }
        else if (c <= 0xFFFFU)
        {
            *to++ = static_cast<TByte>((c >> 12) + 0xE0U);
            *to++ = static_cast<TByte>(((c >> 6) & 0x3FU) + 0x80U);
            *to++ = static_cast<TByte>((c & 0x3FU) + 0x80U);
        }
        else if (c <= 0x10FFFFU)
        {
            *to++ = static_cast<TByte>((c >> 18) + 0xF0U);
            *to++ = static_cast<TByte>(((c >> 12) & 0x3FU) + 0x80U);
            *to++ = static_cast<TByte>(((c >> 6) & 0x3FU) + 0x80U);
            *to++ = static_cast<TByte>((c & 0x3FU) + 0x80U);
        }
        else [[unlikely]]
            return false;
        return true;
    }

    /**
     * @lang{ZH}
     * UTF-8 字节与 16 位 `wchar_t`（UTF-16）之间的转换，连同暂存的半个代理对；只在
     * `wchar_t_is_utf16` 的平台上实例化。两个内核共用：`codecvt_kernel<char8_t, wchar_t>`
     * （`TByte` 为 `char8_t`），以及 Windows 上 UTF-8 locale 的 `codecvt_kernel<char, wchar_t>`
     * （`TByte` 为 `char`）。不检查指针范围，由内核负责。
     *
     * BMP 以外的字符在内部占两个 `wchar_t`（代理对），可能被调用边界切开，故暂存半个：
     * - 写：一段以高位代理结尾时暂存它、不写字节，与下一段开头的低位代理一起编码；
     * - 读：解出 BMP 以外的字符而输出只剩一个位置时，写高位代理、暂存低位代理，下一次
     *   `in_helper` 先交出它，不消费字节。
     * @endif
     *
     * @lang{EN}
     * Conversion between UTF-8 bytes and 16-bit `wchar_t` (UTF-16), with half a surrogate
     * pair held across calls; instantiated only where `wchar_t_is_utf16` holds. Shared by two
     * kernels: `codecvt_kernel<char8_t, wchar_t>` (`TByte` is `char8_t`), and on Windows
     * `codecvt_kernel<char, wchar_t>` under a UTF-8 locale (`TByte` is `char`). Pointer
     * ranges are not checked; the kernels do that.
     *
     * A character outside the BMP takes two `wchar_t`s internally (a surrogate pair), which a
     * call boundary can split, so half of one is held:
     * - writing: a run that ends in a high surrogate has it held, writing no bytes, and
     *   encoded with the low surrogate that opens the next run;
     * - reading: a character outside the BMP decoded with one place left in the output has
     *   its high surrogate written and its low one held; the next `in_helper` hands that
     *   over first, consuming no bytes.
     * @endif
     */
    template <typename TByte>
        requires (std::is_same_v<TByte, char8_t> || std::is_same_v<TByte, char>)
    class utf8_utf16_codec
    {
    public:
        /**
         * @lang{ZH} 回到初始状态：丢弃暂存的半个代理对。 @endif
         * @lang{EN} Return to the initial state, dropping any half surrogate pair held. @endif
         */
        void init_state() noexcept { m_held = 0; }

        /**
         * @lang{ZH} 是否处于初始状态：没有暂存半个代理对。 @endif
         * @lang{EN} Whether in the initial state: no half surrogate pair held. @endif
         */
        [[nodiscard]] bool is_init_state() const noexcept { return m_held == 0; }

        /**
         * @lang{ZH} 是否暂存着解出而未交出的低位代理。 @endif
         * @lang{EN} Whether a decoded low surrogate is held back, not yet handed over. @endif
         */
        [[nodiscard]] bool has_pending_get() const noexcept { return is_low(m_held); }

        /**
         * @lang{ZH}
         * 关闭输出流前的检查。
         * @throws cvt_error 若还暂存着高位代理（最后一个字符不完整）。
         * @endif
         * @lang{EN}
         * The check before an output stream is closed.
         * @throws cvt_error If a high surrogate is still held (the last character is
         *         incomplete).
         * @endif
         */
        void check_unshift() const
        {
            if (is_high(m_held))
                throw cvt_error("codecvt_kernel::unshift fail: incomplete surrogate pair");
        }

        /**
         * @lang{ZH}
         * 将一段 UTF-16 单元编码为 UTF-8，能写下多少就写多少。每个字符开始前要求输出至少还剩
         * 4 字节。一段以高位代理结尾时暂存它（`from` 越过它，不写字节）。
         *
         * @return 遇到无法编码的单元时返回 `false`：孤立的低位代理，或高位代理后面跟的不是
         *         低位代理（`from` 停在高位代理上；若高位代理是上一段暂存的，则停在本段第一个
         *         单元上，暂存随之丢弃）。否则返回 `true`，包括因输出空间不足而停下。
         * @endif
         *
         * @lang{EN}
         * Encode a run of UTF-16 units into UTF-8, as many as fit. Each character is started
         * only with at least 4 bytes left. A run that ends in a high surrogate has it held
         * (`from` moves past it, no bytes written).
         *
         * @return `false` at a unit that cannot be encoded: a lone low surrogate, or a high
         *         surrogate not followed by a low one (`from` is left on the high surrogate;
         *         if that was held from the previous run, on this run's first unit, and the
         *         held one is dropped). `true` otherwise, including when encoding stopped
         *         for lack of room.
         * @endif
         */
        bool out_helper(const wchar_t*& from, const wchar_t* from_end, TByte*& to, TByte* to_end)
        {
            while (from != from_end && to_end - to >= 4)
            {
                const auto unit = static_cast<char16_t>(*from);
                char32_t cp = unit;
                if (m_held != 0)
                {
                    // The high surrogate ended the previous run.
                    const char16_t high = std::exchange(m_held, char16_t{});
                    if (!is_low(unit))
                        return false;
                    cp = combine(high, unit);
                }
                else if (is_high(unit))
                {
                    if (from + 1 == from_end)
                    {
                        // The low surrogate comes with the next run.
                        m_held = unit;
                        ++from;
                        continue;
                    }
                    const auto low = static_cast<char16_t>(from[1]);
                    if (!is_low(low))
                        return false;
                    cp = combine(unit, low);
                    ++from;
                }
                else if (is_low(unit))
                    return false;

                // A BMP character or a whole pair: never a surrogate, never above 0x10FFFF.
                (void)utf8_encode_one(cp, to);
                ++from;
            }
            return true;
        }

        /**
         * @lang{ZH}
         * 将 UTF-8 字节解码为 UTF-16 单元。先交出上次暂存的低位代理（不消费字节）；BMP
         * 以外的字符而输出只剩一个位置时，写高位代理、暂存低位代理。末尾不完整的字符与无效
         * 序列都不消费（`from` 停在它的开头）。
         *
         * @return 遇到无效 UTF-8 序列时返回 `false`，否则返回 `true`。写出了多少单元看 `to`
         *         推进了多少。
         * @endif
         *
         * @lang{EN}
         * Decode UTF-8 bytes into UTF-16 units. A low surrogate held from the previous call
         * comes first, consuming no bytes; a character outside the BMP met with one place left
         * in the output has its high surrogate written and its low one held. An incomplete
         * character at the end and an invalid sequence are left unconsumed (`from` stops at
         * its start).
         *
         * @return `false` at an invalid UTF-8 sequence, `true` otherwise. How many units were
         *         written is how far `to` advanced.
         * @endif
         */
        bool in_helper(const TByte*& from, const TByte* from_end, wchar_t*& to, wchar_t* to_end)
        {
            if (m_held != 0 && to != to_end)
                *to++ = static_cast<wchar_t>(std::exchange(m_held, char16_t{}));

            while (from != from_end && to != to_end)
            {
                char32_t cp{};
                const auto status = utf8_decode_one(from, from_end, cp);
                if (status != utf8_status::ok)
                    return status != utf8_status::bad;

                if (cp < 0x10000U)
                {
                    *to++ = static_cast<wchar_t>(cp);
                    continue;
                }
                const auto v = static_cast<std::uint32_t>(cp) - 0x10000U;
                *to++ = static_cast<wchar_t>(0xD800U + (v >> 10));
                const auto low = static_cast<char16_t>(0xDC00U + (v & 0x3FFU));
                if (to == to_end)
                    m_held = low; // the next call hands it over
                else
                    *to++ = static_cast<wchar_t>(low);
            }
            return true;
        }

    private:
        static constexpr bool is_high(char16_t u) noexcept { return u >= 0xD800U && u <= 0xDBFFU; }
        static constexpr bool is_low(char16_t u) noexcept { return u >= 0xDC00U && u <= 0xDFFFU; }
        static constexpr char32_t combine(char16_t high, char16_t low) noexcept
        {
            return 0x10000U + ((static_cast<char32_t>(high) - 0xD800U) << 10)
                            + (static_cast<char32_t>(low) - 0xDC00U);
        }

        char16_t m_held = 0; ///< 暂存的半个代理对，0 表示没有 / Half a surrogate pair held, 0 if none.
    };
}

/**
 * @lang{ZH}
 * 基于区域设置（locale）的字符编码转换内核（char <-> wchar_t/char32_t）。
 * 使用 C 标准库的 mbrtowc / wcrtomb 在多字节字符与宽字符之间进行转换，
 * 编码方式由构造时指定的区域设置名称决定，经 `detail::clocale_ops` 使用：POSIX 上转换期间把
 * 调用线程切到这个 locale，Windows 上把它直接交给 UCRT 的 `_l` 函数，不切换线程。
 *
 * @note 线程安全性：本类**不是**线程安全的。多线程并发访问同一实例须通过外部同步机制保护。
 *       此外，POSIX 上构造阶段调用了 `mbtowc`（其内部维护静态状态），并发构造多个实例同样不是
 *       线程安全的。构造完成后，单实例的读写操作使用显式的 `mbstate_t`（`m_state`），
 *       在单线程场景下是安全的。
 *
 * @warning **何为"可编码的码点"完全由 C 库的编码集决定，本内核不做任何校验。** `out_helper`
 *          唯一的动作就是一次 `wcrtomb`，`TInt` 为 `char32_t` 时也不例外——它**不**检查
 *          Unicode 标量值的两条规矩（拒绝代理区 [0xD800, 0xDFFF]、上限 0x10FFFF）。
 *          具体到 glibc 的 UTF-8：其转换器按旧的 RFC 2279 实现（最长 6 字节、上限
 *          0x7FFFFFFF），于是孤立代理确实被拒（`wcrtomb` 返回 -1），但
 *          **0x110000 到 0x7FFFFFFF 的码点一律"成功"**，静默写出按现行 UTF-8（RFC 3629）
 *          非法的字节序列：`0x110000` → `f4 90 80 80`、`0x200000` → 5 字节
 *          `f8 88 80 80 80`、`0x7FFFFFFF` → 6 字节 `fd bf bf bf bf bf`；要到
 *          `0xFFFFFFFF` 才失败。即码点合法性的上界**不是** 0x10FFFF。
 *          这不是缺陷，而是"跟随 locale 编码集"的直接后果，且两侧一致——反向的 `mbrtowc`
 *          同样读得回这些序列，往返不丢信息。若需要严格的 USV 判据，请改用
 *          `codecvt_kernel<char8_t, TInt>`（即 `code_cvt_creator<char8_t, char32_t>`），
 *          它自己实现 UTF-8 并显式拒绝代理与超范围码点。
 *          缓冲区安全不受影响：`out_helper` 先保证有 `epc() == MB_CUR_MAX` 字节可写，
 *          glibc 的 UTF-8 下 `MB_CUR_MAX` 为 6，正好覆盖它可能写出的最长序列。
 *
 * @note Windows 的 UTF-8 locale（代码页 65001）是例外：UCRT 的 `mbrtowc` 会把 BMP 以外的
 *       字符悄悄换成 U+FFFD、`wcrtomb_s` 拒绝代理，16 位 `wchar_t` 因此表示不了这些字符。
 *       这时本内核不走 C 库，改用与 `codecvt_kernel<char8_t, wchar_t>` 相同的转换
 *       （`detail::utf8_utf16_codec`）：严格按 RFC 3629，BMP 以外的字符读写为代理对。其他代码页
 *       照旧走 C 库，非法序列的判定也随它：UCRT 在双字节代码页
 *       （如 936）下把前导字节连同其后的任一字节（换行也一样）解成 `?`（U+003F），不报错。
 * @endif
 *
 * @lang{EN}
 * Locale-based character encoding conversion kernel (char <-> wchar_t/char32_t).
 * Uses the C standard library's mbrtowc / wcrtomb functions to convert between
 * multi-byte characters and wide characters. The encoding is determined by the
 * locale name provided at construction time and is used through `detail::clocale_ops`:
 * on POSIX the calling thread is switched to it while converting, on Windows it is handed
 * straight to the UCRT's `_l` functions, with no thread switched.
 *
 * @note Thread Safety: This class is NOT thread-safe. Concurrent access to the same
 *       instance from multiple threads requires external synchronization. Additionally,
 *       concurrent construction of multiple instances is not thread-safe on POSIX due to
 *       the use of mbtowc's internal static state. Once constructed, single-instance
 *       operations use explicit mbstate_t (m_state) and are safe for single-threaded use.
 *
 * @warning **What counts as an encodable code point is entirely the C library's charset
 *          to decide; this kernel validates nothing.** All `out_helper` does is one
 *          `wcrtomb` call, `TInt == char32_t` included -- it does **not** enforce either
 *          Unicode Scalar Value rule (no surrogates in [0xD800, 0xDFFF], nothing above
 *          0x10FFFF). With glibc's UTF-8 specifically, the converter implements the older
 *          RFC 2279 (up to 6 bytes, up to 0x7FFFFFFF): lone surrogates are indeed rejected
 *          (`wcrtomb` returns -1), but **every code point from 0x110000 through 0x7FFFFFFF
 *          "succeeds"**, silently emitting a byte sequence that is invalid under current
 *          UTF-8 (RFC 3629): `0x110000` gives `f4 90 80 80`, `0x200000` gives the 5-byte
 *          `f8 88 80 80 80`, `0x7FFFFFFF` the 6-byte `fd bf bf bf bf bf`; only `0xFFFFFFFF`
 *          fails. The upper bound on code point validity is therefore **not** 0x10FFFF.
 *          This is not a defect but the direct consequence of deferring to the locale's
 *          charset, and the two directions agree -- `mbrtowc` reads those same sequences
 *          back, so nothing is lost on a round trip. For strict USV semantics use
 *          `codecvt_kernel<char8_t, TInt>` (i.e. `code_cvt_creator<char8_t, char32_t>`),
 *          which implements UTF-8 itself and rejects surrogates and out-of-range values
 *          explicitly. Buffer safety is unaffected: `out_helper` first ensures
 *          `epc() == MB_CUR_MAX` bytes are writable, and glibc's UTF-8 reports a
 *          `MB_CUR_MAX` of 6, exactly covering the longest sequence it can emit.
 *
 * @note A UTF-8 locale on Windows (code page 65001) is the exception: the UCRT's `mbrtowc`
 *       silently turns a character outside the BMP into U+FFFD and `wcrtomb_s` rejects
 *       surrogates, so 16-bit `wchar_t` could not carry those characters. There this kernel
 *       leaves the C library aside and converts as `codecvt_kernel<char8_t, wchar_t>` does
 *       (`detail::utf8_utf16_codec`): strictly per RFC 3629, a character outside the BMP read
 *       and written as a surrogate pair. Other code pages go through the C library as before,
 *       invalid sequences included: under a double-byte code page (936, say) the UCRT decodes
 *       a lead byte together with whatever byte follows it -- a newline too -- as `?`
 *       (U+003F), without an error.
 * @endif
 */
template <typename TInt>
    requires std::is_same_v<TInt, wchar_t> ||
                (std::is_same_v<TInt, char32_t> &&
                 wchar_t_is_utf32)
struct codecvt_kernel<char, TInt>
{
    static_assert(MB_LEN_MAX <= (std::numeric_limits<unsigned>::max)(),
                  "MB_LEN_MAX exceeds unsigned range");

    /**
     * @lang{ZH}
     * 以指定的区域设置名称构造转换内核，并初始化编码转换状态。
     *
     * @param name 区域设置名称（如 "zh_CN.UTF-8"），传递给 clocale_wrapper。
     *
     * @throws cvt_error 若 C 库无法实例化该名字（`clocale_wrapper` 报的 `io_error` 在此转成
     *         `cvt_error`：对转换器而言这就是建不起来，流据此置 `cvtfailbit`），或区域设置报告
     *         `MB_CUR_MAX == 0`（通常意味着区域设置配置异常）。
     * @endif
     *
     * @lang{EN}
     * Construct the conversion kernel with the specified locale name and initialize
     * the encoding conversion state.
     *
     * @param name Locale name (e.g., "zh_CN.UTF-8"), passed to clocale_wrapper.
     *
     * @throws cvt_error If the C library cannot instantiate the name (the `io_error` from
     *                   `clocale_wrapper` becomes a `cvt_error` here: to a converter that is
     *                   failing to be built, and a stream sets `cvtfailbit` for it), or the
     *                   locale reports `MB_CUR_MAX == 0` (which typically indicates a
     *                   misconfigured locale).
     * @endif
     */
    explicit codecvt_kernel(const std::string& name)
        : m_inter_locale([&] {
            // A name the C library rejects is a converter that cannot be built.
            try { return clocale_wrapper(name); }
            catch (const io_error& e) { throw cvt_error(e.what()); }
        }())
    {
        const detail::clocale_ops ops(m_inter_locale);

        // there are no known constant-length encodings
        // m_epc == 1 means fixed length
        // Defensive check: the C standard requires MB_CUR_MAX to be a positive
        // integer, but a misconfigured CRT / exotic libc could report 0, which
        // would lead to division-by-zero UB in seek / rseek. Reject it here so
        // m_epc >= 1 holds as a class invariant for any constructed instance.
        const std::size_t cur_max = ops.mb_cur_max();
        if (cur_max == 0) [[unlikely]]
            throw cvt_error("codecvt_kernel: locale reports MB_CUR_MAX == 0");
        m_epc = static_cast<unsigned>(cur_max);

        // Note: on POSIX mbtowc uses internal static state, so concurrent construction of
        // codecvt_kernel instances is NOT thread-safe. However, this is acceptable
        // because this class does not support multi-threaded construction.
        // Once constructed, instance-level operations use explicit mbstate_t (m_state)
        // and are safe for single-instance usage.
        // NOLINTNEXTLINE(cppcoreguidelines-prefer-member-initializer)
        m_is_state_dep = ops.is_state_dep();
        if constexpr (s_has_utf16)
            m_is_utf8 = m_inter_locale.is_utf8();
        init_state();
    }

    /**
     * @lang{ZH}
     * 将编码转换状态（`mbstate_t`，以及 Windows UTF-8 locale 下暂存的半个代理对）重置为初始状态。
     * @endif
     *
     * @lang{EN}
     * Reset the encoding conversion state (`mbstate_t`, and under a UTF-8 locale on Windows
     * the half surrogate pair held) to its initial value.
     * @endif
     */
    void init_state() noexcept
    {
        m_state = std::mbstate_t{};
        if constexpr (s_has_utf16)
            m_utf16.init_state();
    }

    /**
     * Emit the sequence required to return a state-dependent encoding to its
     * initial shift state. The terminating null byte produced by wcrtomb is
     * excluded from the returned length. Under a UTF-8 locale on Windows nothing
     * is written, and a high surrogate still held throws.
     */
    std::size_t unshift(char* to, std::size_t capacity)
    {
        if (to == nullptr || capacity < m_epc)
            throw cvt_error("codecvt_kernel::unshift fail: insufficient output buffer");
        if constexpr (s_has_utf16)
        {
            if (m_is_utf8)
            {
                m_utf16.check_unshift();
                return 0;
            }
        }

        const detail::clocale_ops ops(m_inter_locale);
        const std::size_t count = ops.wcrtomb(std::span<char>(to, capacity), L'\0', m_state);
        if (count == static_cast<std::size_t>(-1)) // NOLINT(modernize-use-integer-sign-comparison)
        {
            init_state();
            throw cvt_error("codecvt_kernel::unshift fail");
        }

        // wcrtomb writes: unshift sequence + terminating null byte.
        return count - 1;
    }

    /**
     * @lang{ZH}
     * 判断编码转换状态是否处于初始状态。
     *
     * @return 若 `mbstate_t` 为初始状态（Windows UTF-8 locale 下还要求没有暂存半个代理对），
     *         返回 `true`；否则返回 `false`。
     * @endif
     *
     * @lang{EN}
     * Check whether the encoding conversion state is in its initial state.
     *
     * @return `true` if `mbstate_t` is in its initial state (and, under a UTF-8 locale on
     *         Windows, no half surrogate pair is held); `false` otherwise.
     * @endif
     */
    [[nodiscard]] bool is_init_state() const
    {
        if constexpr (s_has_utf16)
        {
            if (!m_utf16.is_init_state())
                return false;
        }
        return std::mbsinit(&m_state);
    }

    /**
     * @lang{ZH}
     * 是否暂存着解出而未交出的内部字符。只有 Windows UTF-8 locale 下会暂存（代理对的低位）；
     * 其余情况解出的字符都当场写出，返回 `false`。
     * @endif
     *
     * @lang{EN}
     * Whether a decoded internal character is held back, not yet handed over. Only under a
     * UTF-8 locale on Windows is one held (the low surrogate of a pair); otherwise every
     * character decoded is written at once and this is `false`.
     * @endif
     */
    [[nodiscard]] bool has_pending_get() const noexcept
    {
        if constexpr (s_has_utf16)
            return m_utf16.has_pending_get();
        else
            return false;
    }

    /**
     * @lang{ZH}
     * 返回每个内部字符对应的最大外部字节数（即当前区域设置的 `MB_CUR_MAX`）。
     *
     * @return 最大多字节字节数（External bytes Per internal Character，简称 epc）。
     * @endif
     *
     * @lang{EN}
     * Return the maximum number of external bytes per internal character
     * (i.e., `MB_CUR_MAX` for the current locale).
     *
     * @return Maximum number of multi-byte bytes (External bytes Per internal Character, epc).
     * @endif
     */
    [[nodiscard]] unsigned epc() const { return m_epc; }

    /**
     * @lang{ZH}
     * 判断当前区域设置的编码是否为变长编码。
     * 当 `epc() > 1` 时，视为变长编码。
     *
     * @return 若为变长编码，返回 `true`；若为定长编码（每字符恰好 1 字节），返回 `false`。
     * @endif
     *
     * @lang{EN}
     * Check whether the encoding for the current locale is variable-length.
     * When `epc() > 1`, the encoding is treated as variable-length.
     *
     * @return `true` if the encoding is variable-length; `false` if it is fixed-length
     *         (exactly 1 byte per character).
     * @endif
     */
    [[nodiscard]] bool is_var_length() const { return m_epc != 1; }

    /**
     * @lang{ZH}
     * 判断当前区域设置的编码是否为状态依赖编码（如 Shift-JIS）。
     *
     * @return 若为状态依赖编码，返回 `true`；否则返回 `false`。
     * @endif
     *
     * @lang{EN}
     * Check whether the encoding for the current locale is state-dependent
     * (e.g., Shift-JIS).
     *
     * @return `true` if the encoding is state-dependent; `false` otherwise.
     * @endif
     */
    [[nodiscard]] bool is_state_dep() const { return m_is_state_dep; }

    /**
     * @lang{ZH}
     * 返回本内核实际持有的 locale 的名字（locale 自己解析后的名字，不是构造实参，
     * 见 `clocale_wrapper::ctype_name()`）。
     * @endif
     *
     * @lang{EN}
     * Return the name of the locale this kernel actually holds -- the name the locale
     * resolved to, not the construction argument; see `clocale_wrapper::ctype_name()`.
     * @endif
     */
    [[nodiscard]] std::string code() const { return m_inter_locale.ctype_name(); }

    /**
     * @lang{ZH}
     * 将一段内部字符编码为外部字节序列，能写下多少就写多少，追加到输出缓冲区。
     *
     * 每编码一个字符前要求输出至少还剩 `epc()` 字节，所以一个字符不会被截断；不够时停下。
     * POSIX 上整段只切换一次调用线程的 locale；Windows 上不切换。
     *
     * @param from      指向待编码字符的指针，每编码一个字符向后推进一个。
     * @param from_end  待编码字符的结束指针。
     * @param to        指向输出缓冲区当前写入位置的指针，随写入向后推进。
     * @param to_end    输出缓冲区的结束指针（不可写入此位置）。
     *
     * @return 遇到无法编码的字符时返回 `false`，此时 `from` 停在该字符上，`to` 停在它之前的
     *         字符之后；否则返回 `true`，包括因输出空间不足而停下（`from` 未到 `from_end`）。
     *
     * @throws cvt_error 若指针范围倒置；或某个字符的编码超过 `epc()` 字节（locale 报的
     *         `MB_CUR_MAX` 偏小时会如此），此时该字符不写出任何字节。
     *
     * 分工：数据本身的问题（字符无法编码）用返回值报告，调用方自行决定如何处理；调用方用错
     * 接口或 C 库违背自身约定才抛异常。
     *
     * @note "字符无法编码"的判据**只有 `wcrtomb` 返回 -1 这一条**，本函数不另加码点校验；
     *       `TInt` 为 `char32_t` 时，超出 Unicode 范围的码点未必会被拒。详见类文档的
     *       `@warning`。
     * @note 前置条件：`from`/`from_end` 和 `to`/`to_end` 各自必须指向同一数组，否则行为未定义。
     *       `std::greater` 可在任意指针间建立全序，但后续的指针减法要求两者同源（[expr.add]/5）。
     * @endif
     *
     * @lang{EN}
     * Encode a run of internal characters into external bytes, as many as fit, and
     * append them to the output buffer.
     *
     * Each character is started only with at least `epc()` bytes left, so none is cut
     * off; with less, encoding stops. On POSIX the calling thread's locale is switched
     * once for the whole run; on Windows it is not switched.
     *
     * @param from      Pointer to the characters to encode, advanced past each one encoded.
     * @param from_end  One-past-the-end pointer of the characters to encode.
     * @param to        Pointer to the current write position in the output buffer,
     *                  advanced as bytes are written.
     * @param to_end    One-past-the-end pointer of the output buffer.
     *
     * @return `false` at a character that cannot be encoded: `from` is left on it and `to`
     *         after the characters before it. `true` otherwise, including when encoding
     *         stopped for lack of room (`from` short of `from_end`).
     *
     * @throws cvt_error If a pointer range is inverted, or if a character's encoding
     *         takes more than `epc()` bytes (as with a locale that reports too small a
     *         `MB_CUR_MAX`); that character writes no bytes.
     *
     * The split: a problem with the data (a character that cannot be encoded) is
     * reported through the return value, for the caller to handle as it sees fit; only
     * misuse by the caller, or a C library breaking its own contract, throws.
     *
     * @note "Cannot be encoded" means **exactly one thing: `wcrtomb` returned -1**. No
     *       further code point validation happens here, so with `TInt == char32_t` a value
     *       outside the Unicode range is not necessarily rejected. See the `@warning` on
     *       the class.
     * @note Precondition: `from`/`from_end` and `to`/`to_end` must each point into the
     *       same array; behavior is undefined otherwise. `std::greater` enforces a total
     *       order across pointers regardless of provenance, but the pointer subtractions
     *       below require same-object provenance per [expr.add]/5.
     * @endif
     */
    bool out_helper(const TInt*& from, const TInt* from_end, char*& to, char* to_end)
    {
        if (std::greater<>{}(from, from_end) || std::greater<>{}(to, to_end)) [[unlikely]]
            throw cvt_error("codecvt_kernel::out_helper fail: invalid pointer range");
        if constexpr (s_has_utf16)
        {
            if (m_is_utf8)
                return m_utf16.out_helper(from, from_end, to, to_end);
        }
        const detail::clocale_ops ops(m_inter_locale);

        std::array<char, MB_LEN_MAX> local{};
        while (from != from_end && static_cast<std::size_t>(to_end - to) >= m_epc) // NOLINT(modernize-use-integer-sign-comparison)
        {
            const std::mbstate_t before = m_state;
            const std::size_t conv = ops.wcrtomb(local, *from, m_state);
            if (conv == static_cast<std::size_t>(-1)) // NOLINT(modernize-use-integer-sign-comparison)
            {
                m_state = before;
                return false;
            }
            if (conv > m_epc)
            {
                m_state = before;
                throw cvt_error("codecvt_kernel::out_helper fail: encoding exceeds MB_CUR_MAX");
            }
            to = std::copy_n(local.data(), conv, to);
            ++from;
        }
        return true;
    }

    /**
     * @lang{ZH}
     * 将外部字节序列解码为内部字符，并写入输出缓冲区。
     *
     * @param from      指向输入字节序列当前读取位置的指针（处理后向后推进）。
     * @param from_end  输入字节序列的结束指针。
     * @param to        指向输出缓冲区当前写入位置的指针（写入后向后推进）。
     * @param to_end    输出缓冲区的结束指针。
     *
     * @return 遇到无效字节序列时返回 `false`，否则返回 `true`。写出了多少字符看 `to` 推进了多少。
     *
     * @throws cvt_error 若指针范围倒置。数据本身的问题（无效序列）只用返回值报告，与
     *         `out_helper` 的分工相同。
     *
     * @note 前置条件：`from`/`from_end` 和 `to`/`to_end` 各自必须指向同一数组，否则行为未定义。
     * @note 末尾不完整的多字节序列不消费（`from` 停在它的开头），也不存进 `mbstate_t`：
     *       glibc 的有状态编码（如 ISO-2022-JP）从存着半条序列的状态续接时会丢失移位态。
     *       调用方留着这些字节，等更多输入到来后连同它们整条再交给本函数。
     *       遇到无效序列时 `from` 同样停在它的开头，跳过多少由调用方决定。
     *       只含移位序列的一段会消费字节、推进状态，但不产出字符——`mbrtowc` 此时返回正数
     *       却不写 `*pwc`，所以每次调用前都放一个哨兵来识别。
     * @endif
     *
     * @lang{EN}
     * Decode external byte sequences into internal characters and write them to
     * the output buffer.
     *
     * @param from      Pointer to the current read position in the input byte sequence
     *                  (advanced as bytes are consumed).
     * @param from_end  One-past-the-end pointer of the input byte sequence.
     * @param to        Pointer to the current write position in the output buffer
     *                  (advanced as characters are written).
     * @param to_end    One-past-the-end pointer of the output buffer.
     *
     * @return `false` at an invalid byte sequence, `true` otherwise. How many characters
     *         were written is how far `to` advanced.
     *
     * @throws cvt_error If a pointer range is inverted. A problem with the data (an
     *         invalid sequence) is reported only through the return value, the same split
     *         as in `out_helper`.
     *
     * @note Precondition: `from`/`from_end` and `to`/`to_end` must each point into
     *       the same array; behavior is undefined otherwise. `std::greater` enforces
     *       a total order across pointers regardless of provenance, but the pointer
     *       subtractions below require same-object provenance per [expr.add]/5.
     * @note An incomplete multibyte sequence at the end is not consumed (`from` stops at
     *       its start) and not put into `mbstate_t` either: glibc's stateful encodings
     *       (ISO-2022-JP, for one) lose the shift state when they continue from a state
     *       that holds half a sequence. The caller keeps those bytes and hands the
     *       sequence over whole once more input has come. At an invalid sequence `from`
     *       stops at its start as well, and how much to skip is up to the caller.
     *       A run that holds only a shift sequence consumes bytes and advances the
     *       state without producing a character -- `mbrtowc` then returns a positive
     *       count but leaves `*pwc` untouched, so every call is primed with a sentinel.
     * @endif
     */
    bool in_helper(const char*& from, const char* from_end, TInt*& to, TInt* to_end)
    {
        if (std::greater<>{}(from, from_end) || std::greater<>{}(to, to_end)) [[unlikely]]
            throw cvt_error("codecvt_kernel::in_helper fail: invalid pointer range");
        if constexpr (s_has_utf16)
        {
            if (m_is_utf8)
                return m_utf16.in_helper(from, from_end, to, to_end);
        }
        const detail::clocale_ops ops(m_inter_locale);
        // No wchar_t value glibc decodes to: it tells a shift-only run from a character.
        constexpr auto no_char = static_cast<wchar_t>(-1);

        const auto find_nul = [&]
        {
            if (!m_is_state_dep || from >= from_end)
                return from_end;
            const void* p = std::memchr(from, 0, static_cast<std::size_t>(from_end - from));
            return p != nullptr ? static_cast<const char*>(p) : from_end;
        };
        const char* nul = find_nul();

        while (to < to_end && from < from_end)
        {
            if (nul < from)
                nul = find_nul();
            if (*from == '\0')
            {
                ++from;
                m_state = std::mbstate_t{};
                *to++ = TInt{};
                continue;
            }

            const auto avail = static_cast<std::size_t>(nul - from);
            auto tmp_state = m_state;
            wchar_t wch = no_char;
            std::size_t conv = ops.mbrtowc(&wch, from, avail, tmp_state);
            if (m_is_state_dep && (conv == static_cast<std::size_t>(-1) || conv == static_cast<std::size_t>(-2))) // NOLINT(modernize-use-integer-sign-comparison)
            {
                // glibc judges a run that opens with a complete shift sequence as a
                // whole; take that sequence off first, so the error or the incomplete
                // sequence starts behind it.
                for (std::size_t k = 1; k < avail; ++k)
                {
                    auto st = m_state;
                    wchar_t w = no_char;
                    const std::size_t r = ops.mbrtowc(&w, from, k, st);
                    if (r == static_cast<std::size_t>(-2)) continue; // NOLINT(modernize-use-integer-sign-comparison)
                    if (r != static_cast<std::size_t>(-1) && r != 0 && w == no_char) // NOLINT(modernize-use-integer-sign-comparison)
                    {
                        conv = r;
                        tmp_state = st;
                    }
                    break;
                }
            }
            if (conv == static_cast<std::size_t>(-1) || conv == 0) // NOLINT(modernize-use-integer-sign-comparison)
            {
                // Only tmp_state is unspecified after EILSEQ (C11 7.29.6.3.2); m_state
                // still holds the shift state before the bad byte. conv == 0 (a NUL
                // decoded) is rejected the same way.
                return false;
            }
            if (conv == static_cast<std::size_t>(-2)) // NOLINT(modernize-use-integer-sign-comparison)
            {
                // A NUL inside, or longer than any character: not the start of one.
                if (nul != from_end || avail > MB_LEN_MAX)
                    return false;
                break;   // incomplete: left at from for the caller to keep
            }

            m_state = tmp_state;
            from += conv;
            if (wch == no_char)
                continue; // a shift sequence alone
            *to++ = static_cast<TInt>(wch);
        }

        return true;
    }

private:
    clocale_wrapper m_inter_locale; ///< 当前区域设置的包装对象 / Wrapper for the current locale.
    unsigned        m_epc = 0;      ///< 每个内部字符对应的最大外部字节数 / Max external bytes per internal character.
    std::mbstate_t  m_state{};      ///< 多字节转换状态 / Multi-byte conversion state.
    bool            m_is_state_dep = false; ///< 编码是否为状态依赖型 / Whether the encoding is state-dependent.

    // Windows' UTF-8 locales only: whether this is one, and the conversion used there in
    // place of mbrtowc/wcrtomb_s. Takes no room elsewhere. Where wchar_t_is_utf16 holds TInt
    // can only be wchar_t; testing TInt anyway makes the condition depend on it, so the
    // discarded `if constexpr` branches that call m_utf16 are not checked elsewhere.
    static constexpr bool s_has_utf16 = wchar_t_is_utf16 && std::is_same_v<TInt, wchar_t>;
    IOV2_NO_UNIQUE_ADDRESS std::conditional_t<s_has_utf16, detail::utf8_utf16_codec<char>, std::monostate> m_utf16{};
    bool m_is_utf8 = false;
};

/**
 * @lang{ZH}
 * 无状态 UTF-8 编码转换内核（char8_t <-> char32_t/wchar_t）。
 * 直接按照 UTF-8 规范对码点进行编解码，无需区域设置，无转换状态。
 *
 * @note 线程安全性：本类**不是**线程安全的。多线程并发访问同一实例须通过外部同步机制保护。
 *       不同于 `codecvt_kernel<char, TInt>`，多实例的并发构造是安全的（无共享静态状态）。
 * @note 码点合法性由本内核**自己**判定，且按现行 UTF-8（RFC 3629）从严：代理区
 *       [0xD800, 0xDFFF] 与 0x10FFFF 以上一律拒绝，两个方向都是。这一点与
 *       `codecvt_kernel<char, TInt>` 不同——那一侧把判定权交给 locale 的编码集，glibc 会
 *       放行 0x10FFFF 以上的码点。要严格的 USV 语义就用本内核。
 * @endif
 *
 * @lang{EN}
 * Stateless UTF-8 encoding conversion kernel (char8_t <-> char32_t/wchar_t).
 * Encodes and decodes code points directly according to the UTF-8 specification,
 * requiring neither a locale nor any conversion state.
 *
 * @note Thread Safety: This class is NOT thread-safe. Concurrent access to the same
 *       instance from multiple threads requires external synchronization.
 *       Unlike `codecvt_kernel<char, TInt>`, concurrent construction of multiple
 *       instances is safe (no shared static state).
 * @note Code point validity is decided **here**, strictly per current UTF-8 (RFC 3629):
 *       surrogates in [0xD800, 0xDFFF] and anything above 0x10FFFF are rejected, in both
 *       directions. This differs from `codecvt_kernel<char, TInt>`, which leaves the
 *       decision to the locale's charset and where glibc lets code points above 0x10FFFF
 *       through. Use this kernel when strict USV semantics are wanted.
 * @endif
 */
template <typename TInt>
    requires std::is_same_v<TInt, char32_t> ||
                (std::is_same_v<TInt, wchar_t> &&
                 wchar_t_is_utf32)
struct codecvt_kernel<char8_t, TInt>
{
    codecvt_kernel() = default;

    /**
     * @lang{ZH}
     * 重置编码转换状态（UTF-8 无移位状态，什么也不做）。
     * @endif
     *
     * @lang{EN}
     * Reset the conversion state (UTF-8 has no shift state; does nothing).
     * @endif
     */
    void init_state() noexcept {}

    std::size_t unshift(char8_t*, std::size_t) noexcept
    {
        return 0;
    }

    /**
     * @lang{ZH}
     * 判断编码转换状态是否处于初始状态（UTF-8 无移位状态，始终返回 `true`）。
     *
     * @return 始终返回 `true`。
     * @endif
     *
     * @lang{EN}
     * Check whether the encoding conversion state is in its initial state
     * (always `true` for UTF-8, which has no shift state).
     *
     * @return Always `true`.
     * @endif
     */
    [[nodiscard]] bool is_init_state() const { return true; }

    /**
     * @lang{ZH}
     * 是否暂存着解出而未交出的内部字符。本内核解出的字符都当场写出，始终返回 `false`。
     * @endif
     *
     * @lang{EN}
     * Whether a decoded internal character is held back, not yet handed over. This kernel
     * writes every character it decodes at once: always `false`.
     * @endif
     */
    [[nodiscard]] bool has_pending_get() const noexcept { return false; }

    /**
     * @lang{ZH}
     * 返回每个内部字符对应的最大外部字节数（UTF-8 最长 4 字节）。
     *
     * @return 固定返回 `4`。
     * @endif
     *
     * @lang{EN}
     * Return the maximum number of external bytes per internal character
     * (UTF-8 uses at most 4 bytes per code point).
     *
     * @return Always `4`.
     * @endif
     */
    [[nodiscard]] unsigned epc() const { return 4; }

    /**
     * @lang{ZH}
     * 判断编码是否为变长编码（UTF-8 为变长编码，始终返回 `true`）。
     *
     * @return 始终返回 `true`。
     * @endif
     *
     * @lang{EN}
     * Check whether the encoding is variable-length (UTF-8 is always variable-length).
     *
     * @return Always `true`.
     * @endif
     */
    [[nodiscard]] bool is_var_length() const { return true; }

    /**
     * @lang{ZH}
     * 判断编码是否为状态依赖编码（UTF-8 无状态，始终返回 `false`）。
     *
     * @return 始终返回 `false`。
     * @endif
     *
     * @lang{EN}
     * Check whether the encoding is state-dependent (UTF-8 is stateless).
     *
     * @return Always `false`.
     * @endif
     */
    [[nodiscard]] bool is_state_dep() const { return false; }

    /**
     * @lang{ZH}
     * 返回本内核的编码名。本内核不经过任何 locale，自己实现 UTF-8，故返回一个带括号的
     * 伪名字 `"(builtin)UTF-8"`——它**不是** locale 名，`newlocale()` 必然拒绝它。
     *
     * @return 始终返回 `"(builtin)UTF-8"`。
     * @endif
     *
     * @lang{EN}
     * Return this kernel's encoding name. This kernel goes through no locale at all and
     * implements UTF-8 itself, so it returns the parenthesized pseudo-name
     * `"(builtin)UTF-8"` -- which is **not** a locale name and which `newlocale()` is
     * guaranteed to reject.
     *
     * @return Always `"(builtin)UTF-8"`.
     * @endif
     */
    [[nodiscard]] std::string code() const { return "(builtin)UTF-8"; }

    /**
     * @lang{ZH}
     * 将一段内部字符（UTF-32 码点）编码为 UTF-8 字节序列，能写下多少就写多少，追加到输出
     * 缓冲区。拒绝代理码点（[0xD800, 0xDFFF]）及超出 Unicode 范围（> 0x10FFFF）的码点。
     *
     * 每编码一个字符前要求输出至少还剩 4 字节（UTF-8 最长序列），不够时停下。
     *
     * @param from      指向待编码字符的指针，每编码一个字符向后推进一个。
     * @param from_end  待编码字符的结束指针。
     * @param to        指向输出缓冲区当前写入位置的指针，随写入向后推进。
     * @param to_end    输出缓冲区的结束指针（不可写入此位置）。
     *
     * @return 遇到无效码点时返回 `false`，此时 `from` 停在该码点上，`to` 停在它之前的字符
     *         之后；否则返回 `true`，包括因输出空间不足而停下（`from` 未到 `from_end`）。
     *
     * @throws cvt_error 若指针范围倒置。数据本身的问题（无效码点）只用返回值报告：调用方
     *         用错接口才抛异常。
     *
     * @note 前置条件：`from`/`from_end` 和 `to`/`to_end` 各自必须指向同一数组，否则行为未定义。
     * @endif
     *
     * @lang{EN}
     * Encode a run of internal characters (UTF-32 code points) into UTF-8, as many as fit,
     * and append them to the output buffer. Surrogate code points ([0xD800, 0xDFFF]) and
     * values beyond the Unicode range (> 0x10FFFF) are rejected.
     *
     * Each character is started only with at least 4 bytes left (the longest UTF-8
     * sequence); with less, encoding stops.
     *
     * @param from      Pointer to the characters to encode, advanced past each one encoded.
     * @param from_end  One-past-the-end pointer of the characters to encode.
     * @param to        Pointer to the current write position in the output buffer,
     *                  advanced as bytes are written.
     * @param to_end    One-past-the-end pointer of the output buffer.
     *
     * @return `false` at an invalid code point: `from` is left on it and `to` after the
     *         characters before it. `true` otherwise, including when encoding stopped for
     *         lack of room (`from` short of `from_end`).
     *
     * @throws cvt_error If a pointer range is inverted. A problem with the data (an
     *         invalid code point) is reported only through the return value: only misuse
     *         by the caller throws.
     *
     * @note Precondition: `from`/`from_end` and `to`/`to_end` must each point into the
     *       same array; behavior is undefined otherwise. `std::greater` enforces a total
     *       order across pointers regardless of provenance, but the pointer subtractions
     *       below require same-object provenance per [expr.add]/5.
     * @endif
     */
    bool out_helper(const TInt*& from, const TInt* from_end, char8_t*& to, char8_t* to_end)
    {
        if (std::greater<>{}(from, from_end) || std::greater<>{}(to, to_end)) [[unlikely]]
            throw cvt_error("codecvt_kernel::out_helper fail: invalid pointer range");

        while (from != from_end && to_end - to >= 4)
        {
            if (!detail::utf8_encode_one(static_cast<char32_t>(*from), to))
                return false;
            ++from;
        }
        return true;
    }

    /**
     * @lang{ZH}
     * 将 UTF-8 字节序列解码为内部字符（UTF-32 码点），并写入输出缓冲区。
     * 严格验证 UTF-8 格式：拒绝超长编码、代理码点、超出范围的码点，以及格式错误的续接字节。
     *
     * @param from      指向输入 UTF-8 字节序列当前读取位置的指针（处理后向后推进）。
     * @param from_end  输入字节序列的结束指针。
     * @param to        指向输出缓冲区当前写入位置的指针（写入后向后推进）。
     * @param to_end    输出缓冲区的结束指针。
     *
     * @return 遇到无效 UTF-8 序列时返回 `false`，否则返回 `true`。写出了多少字符看 `to`
     *         推进了多少。
     *
     * @throws cvt_error 若指针范围倒置。数据本身的问题（无效序列）只用返回值报告，与
     *         `out_helper` 的分工相同。
     *
     * @note 前置条件：`from`/`from_end` 和 `to`/`to_end` 各自必须指向同一数组，否则行为未定义。
     * @endif
     *
     * @lang{EN}
     * Decode a UTF-8 byte sequence into internal characters (UTF-32 code points)
     * and write them to the output buffer. Strictly validates UTF-8 format: rejects
     * overlong encodings, surrogate code points, out-of-range values, and malformed
     * continuation bytes.
     *
     * @param from      Pointer to the current read position in the input UTF-8 byte
     *                  sequence (advanced as bytes are consumed).
     * @param from_end  One-past-the-end pointer of the input byte sequence.
     * @param to        Pointer to the current write position in the output buffer
     *                  (advanced as characters are written).
     * @param to_end    One-past-the-end pointer of the output buffer.
     *
     * @return `false` at an invalid UTF-8 sequence, `true` otherwise. How many characters
     *         were written is how far `to` advanced.
     *
     * @throws cvt_error If a pointer range is inverted. A problem with the data (an
     *         invalid sequence) is reported only through the return value, the same split
     *         as in `out_helper`.
     *
     * @note Precondition: `from`/`from_end` and `to`/`to_end` must each point into
     *       the same array; behavior is undefined otherwise. `std::greater` enforces
     *       a total order across pointers regardless of provenance, but the pointer
     *       subtractions below require same-object provenance per [expr.add]/5.
     * @endif
     */
    bool in_helper(const char8_t*& from, const char8_t* from_end, TInt*& to, TInt* to_end)
    {
        if (std::greater<>{}(from, from_end) || std::greater<>{}(to, to_end)) [[unlikely]]
            throw cvt_error("codecvt_kernel::in_helper fail: invalid pointer range");

        while (from != from_end && to != to_end)
        {
            char32_t cp{};
            const auto status = detail::utf8_decode_one(from, from_end, cp);
            // An incomplete character at the end (short_input) is left at from, unconsumed,
            // for the caller to keep; so is an invalid one (bad).
            if (status != detail::utf8_status::ok)
                return status != detail::utf8_status::bad;
            *to++ = static_cast<TInt>(cp);
        }
        return true;
    }
};

/**
 * @lang{ZH}
 * UTF-8 与 16 位 `wchar_t`（UTF-16）之间的转换内核，仅在 `wchar_t_is_utf16` 的平台
 * （Windows）上提供。UTF-8 一侧与 `codecvt_kernel<char8_t, char32_t>` 共用同一套严格判法
 * （`detail::utf8_decode_one` / `detail::utf8_encode_one`），本内核只负责码点与 UTF-16
 * 单元之间的拆分与合成。
 *
 * BMP 以外的字符在内部占两个 `wchar_t`（代理对），可能被调用边界切开，内核为此暂存半个：
 * - 写：一段以高位代理结尾时，暂存它、不写字节，与下一段开头的低位代理一起编码；
 * - 读：解出 BMP 以外的字符而输出只剩一个位置时，写高位代理、暂存低位代理，下一次
 *   `in_helper` 先交出它，不消费字节（`has_pending_get()` 为真）。
 * 暂存着半个代理对时 `is_init_state()` 为假，读写切换等因此被拒绝；
 * 关闭输出流时（`unshift`）还暂存着高位代理，按不完整的输入抛出。
 *
 * @note 线程安全性：本类**不是**线程安全的。多线程并发访问同一实例须通过外部同步机制保护。
 * @endif
 *
 * @lang{EN}
 * Conversion kernel between UTF-8 and 16-bit `wchar_t` (UTF-16), provided only where
 * `wchar_t_is_utf16` holds (Windows). The UTF-8 side shares its strict rules with
 * `codecvt_kernel<char8_t, char32_t>` (`detail::utf8_decode_one` /
 * `detail::utf8_encode_one`); this kernel only splits code points into UTF-16 units and
 * joins them back.
 *
 * A character outside the BMP takes two `wchar_t`s internally (a surrogate pair), which a
 * call boundary can split, so the kernel holds half of one back:
 * - writing: a run that ends in a high surrogate has it held, writing no bytes, and
 *   encoded with the low surrogate that opens the next run;
 * - reading: a character outside the BMP decoded with one place left in the output has
 *   its high surrogate written and its low one held; the next `in_helper` hands that over
 *   first, consuming no bytes (`has_pending_get()` is true).
 * While half a pair is held, `is_init_state()` is false, so switching direction and the
 * like are refused; closing an output stream (`unshift`) with a high surrogate held
 * throws, the input being incomplete.
 *
 * @note Thread safety: this class is NOT thread-safe. Concurrent access to one instance
 *       from several threads requires external synchronization.
 * @endif
 */
template <typename TInt>
    requires (std::is_same_v<TInt, wchar_t> && wchar_t_is_utf16)
struct codecvt_kernel<char8_t, TInt>
{
    codecvt_kernel() = default;

    /**
     * @lang{ZH} 回到初始状态：丢弃暂存的半个代理对。 @endif
     * @lang{EN} Return to the initial state, dropping any half surrogate pair held. @endif
     */
    void init_state() noexcept { m_codec.init_state(); }

    /**
     * @lang{ZH}
     * 关闭输出流。UTF-8 无移位状态，不写任何字节，返回 0。
     *
     * @throws cvt_error 若还暂存着高位代理（最后一个字符不完整）。
     * @endif
     *
     * @lang{EN}
     * Close an output stream. UTF-8 has no shift state: nothing is written and 0 is
     * returned.
     *
     * @throws cvt_error If a high surrogate is still held (the last character is
     *         incomplete).
     * @endif
     */
    std::size_t unshift(char8_t*, std::size_t) const
    {
        m_codec.check_unshift();
        return 0;
    }

    /**
     * @lang{ZH} 是否处于初始状态：没有暂存半个代理对。 @endif
     * @lang{EN} Whether in the initial state: no half surrogate pair held. @endif
     */
    [[nodiscard]] bool is_init_state() const noexcept { return m_codec.is_init_state(); }

    /**
     * @lang{ZH} 是否暂存着解出而未交出的低位代理，下一次 `in_helper` 先交出它。 @endif
     * @lang{EN}
     * Whether a decoded low surrogate is held back, for the next `in_helper` to hand over
     * first.
     * @endif
     */
    [[nodiscard]] bool has_pending_get() const noexcept { return m_codec.has_pending_get(); }

    /**
     * @lang{ZH} 每个内部单元最多对应 4 字节（低位代理带出整个 4 字节序列）。 @endif
     * @lang{EN}
     * At most 4 bytes per internal unit (a low surrogate brings out the whole 4-byte
     * sequence).
     * @endif
     */
    [[nodiscard]] unsigned epc() const noexcept { return 4; }

    /**
     * @lang{ZH} UTF-8 为变长编码，始终返回 `true`。 @endif
     * @lang{EN} UTF-8 is variable-length: always `true`. @endif
     */
    [[nodiscard]] bool is_var_length() const noexcept { return true; }

    /**
     * @lang{ZH} UTF-8 无移位状态，始终返回 `false`。 @endif
     * @lang{EN} UTF-8 has no shift state: always `false`. @endif
     */
    [[nodiscard]] bool is_state_dep() const noexcept { return false; }

    /**
     * @lang{ZH} 编码名，与 `codecvt_kernel<char8_t, char32_t>` 相同：`"(builtin)UTF-8"`。 @endif
     * @lang{EN} The encoding name, as for `codecvt_kernel<char8_t, char32_t>`: `"(builtin)UTF-8"`. @endif
     */
    [[nodiscard]] std::string code() const { return "(builtin)UTF-8"; }

    /**
     * @lang{ZH}
     * 将一段 UTF-16 单元编码为 UTF-8，能写下多少就写多少。每个字符开始前要求输出至少还剩
     * 4 字节。代理对通常在同一段里配对；一段以高位代理结尾时暂存它（`from` 越过它，
     * 不写字节）。
     *
     * @return 遇到无法编码的单元时返回 `false`：孤立的低位代理，或高位代理后面跟的不是
     *         低位代理（`from` 停在高位代理上；若高位代理是上一段暂存的，则停在本段第一个
     *         单元上，暂存随之丢弃）。否则返回 `true`，包括因输出空间不足而停下。
     * @throws cvt_error 若指针范围倒置。数据本身的问题只用返回值报告。
     * @endif
     *
     * @lang{EN}
     * Encode a run of UTF-16 units into UTF-8, as many as fit. Each character is started
     * only with at least 4 bytes left. A surrogate pair is usually paired within the run;
     * a run that ends in a high surrogate has it held (`from` moves past it, no bytes
     * written).
     *
     * @return `false` at a unit that cannot be encoded: a lone low surrogate, or a high
     *         surrogate not followed by a low one (`from` is left on the high surrogate;
     *         if that was held from the previous run, on this run's first unit, and the
     *         held one is dropped). `true` otherwise, including when encoding stopped
     *         for lack of room.
     * @throws cvt_error If a pointer range is inverted. A problem with the data is
     *         reported only through the return value.
     * @endif
     */
    bool out_helper(const TInt*& from, const TInt* from_end, char8_t*& to, char8_t* to_end)
    {
        if (std::greater<>{}(from, from_end) || std::greater<>{}(to, to_end)) [[unlikely]]
            throw cvt_error("codecvt_kernel::out_helper fail: invalid pointer range");
        return m_codec.out_helper(from, from_end, to, to_end);
    }

    /**
     * @lang{ZH}
     * 将 UTF-8 字节解码为 UTF-16 单元。先交出上次暂存的低位代理（不消费字节）；BMP
     * 以外的字符而输出只剩一个位置时，写高位代理、暂存低位代理。末尾不完整的字符与无效
     * 序列都不消费（`from` 停在它的开头）。
     *
     * @return 遇到无效 UTF-8 序列时返回 `false`，否则返回 `true`。写出了多少单元看 `to`
     *         推进了多少。
     * @throws cvt_error 若指针范围倒置。数据本身的问题只用返回值报告。
     * @endif
     *
     * @lang{EN}
     * Decode UTF-8 bytes into UTF-16 units. A low surrogate held from the previous call
     * comes first, consuming no bytes; a character outside the BMP met with one place left
     * in the output has its high surrogate written and its low one held. An incomplete
     * character at the end and an invalid sequence are left unconsumed (`from` stops at
     * its start).
     *
     * @return `false` at an invalid UTF-8 sequence, `true` otherwise. How many units were
     *         written is how far `to` advanced.
     * @throws cvt_error If a pointer range is inverted. A problem with the data is
     *         reported only through the return value.
     * @endif
     */
    bool in_helper(const char8_t*& from, const char8_t* from_end, TInt*& to, TInt* to_end)
    {
        if (std::greater<>{}(from, from_end) || std::greater<>{}(to, to_end)) [[unlikely]]
            throw cvt_error("codecvt_kernel::in_helper fail: invalid pointer range");
        return m_codec.in_helper(from, from_end, to, to_end);
    }

private:
    detail::utf8_utf16_codec<char8_t> m_codec; ///< UTF-8 与 UTF-16 的转换及暂存的半个代理对 / The conversion and the half surrogate pair held.
};

/**
 * @lang{ZH}
 * 用于查询转换器当前编码名的状态对象。
 * 将此对象传入 `code_cvt::retrieve()` 后，`code` 字段将被填充。
 *
 * 填入的值有两种形态：
 * - 走 locale 的内核（`codecvt_kernel<char, TInt>`）填 locale 名，可再交给 `newlocale()`；
 * - 不走 locale 的内核（`codecvt_kernel<char8_t, TInt>`）填带括号的伪名字，如
 *   `"(builtin)UTF-8"`，它**不是** locale 名，`newlocale()` 必然拒绝。
 *
 * 两种形态都非空，因此拿回空串只意味着一件事：链上没有 `code_cvt`，没人回答。
 *
 * @note locale 名填的是 locale 自己解析后的名字，不是构造或 `code_cvt_switch` 时给的
 *       实参，见 `clocale_wrapper::ctype_name()`。
 * @endif
 *
 * @lang{EN}
 * Status object for querying the converter's current encoding name.
 * After passing this object to `code_cvt::retrieve()`, the `code` field is populated.
 *
 * What is written takes one of two shapes:
 * - a kernel that goes through a locale (`codecvt_kernel<char, TInt>`) writes a locale
 *   name, which can be handed back to `newlocale()`;
 * - a kernel that does not (`codecvt_kernel<char8_t, TInt>`) writes a parenthesized
 *   pseudo-name such as `"(builtin)UTF-8"`, which is **not** a locale name and which
 *   `newlocale()` is guaranteed to reject.
 *
 * Neither shape is ever empty, so an empty string back means one thing only: there is no
 * `code_cvt` in the chain and nobody answered.
 *
 * @note A locale name is the name the locale resolved to, not the argument given at
 *       construction or to `code_cvt_switch`; see `clocale_wrapper::ctype_name()`.
 * @endif
 */
struct code_cvt_access : cvt_status
{
    std::string code; ///< 查询结果：转换器当前的区域设置名称 / Query result: the converter's current locale name.
};

/**
 * @lang{ZH}
 * 字符编码转换器，在底层内核的外部字符类型与本层的内部字符类型之间进行转换。
 *
 * `code_cvt` 继承自 `abs_cvt`，将编码转换任务委托给
 * `codecvt_kernel<external_type, internal_type>` 实例。
 *
 * @tparam KernelType 底层 I/O 转换器类型，须满足 `io_converter` 概念；
 *                    其 `internal_type` 须与 `codecvt_kernel` 所支持的外部类型匹配。
 * @tparam CharType   本层的内部字符类型（如 `wchar_t`、`char32_t`）。
 *
 * @note 线程安全性：本类**不是**线程安全的。多线程并发访问同一实例须通过外部同步机制保护。
 * @note **转换状态里存着半个字符的编码（如 UTF-7）**：解码出错后 `m_state` 照常保留（这对
 *       ISO-2022-JP 之类只记移位状态的编码是对的），但其中残缺的比特会与出错之后的字节拼接，
 *       续读可能交出输入里没有的字符（`a+Ti\x80b` 读成 `a`、出错、U+4E26）；截断在这样的
 *       半个字符中间时，到 EOF 不报错（`a+T` 读成 `a` 后即 eof）。两者都源于 `mbstate_t` 不透明，
 *       本类分不出编码属于哪一类、也看不到还剩几个比特；glibc `fgetwc` 在前者永远报错，
 *       在后者同样静默得 eof。
 * @endif
 *
 * @lang{EN}
 * Character encoding converter that transforms between the external character type
 * of an underlying kernel and the internal character type at this layer.
 *
 * `code_cvt` inherits from `abs_cvt` and delegates encoding conversion
 * to a `codecvt_kernel<external_type, internal_type>` instance.
 *
 * @tparam KernelType Underlying I/O converter type, must satisfy the `io_converter`
 *                    concept; its `internal_type` must match the external type
 *                    supported by `codecvt_kernel`.
 * @tparam CharType   Internal character type at this layer (e.g., `wchar_t`, `char32_t`).
 *
 * @note Thread Safety: This class is NOT thread-safe. Concurrent access to the same
 *       instance from multiple threads requires external synchronization.
 * @note **Encodings whose conversion state holds part of a character (UTF-7, say)**: after
 *       a decoding error `m_state` is kept as usual (right for encodings such as ISO-2022-JP,
 *       whose state records only the shift), but the leftover bits in it join the bytes after
 *       the error, so reading on may hand out a character the input does not contain
 *       (`a+Ti\x80b` reads as `a`, an error, U+4E26); input cut off inside such a partial
 *       character reaches EOF without an error (`a+T` reads as `a`, then eof). Both come from
 *       `mbstate_t` being opaque: this class can tell neither which kind an encoding is nor
 *       how many bits are left. glibc's `fgetwc` fails for good on the first and also reaches
 *       a silent eof on the second.
 * @endif
 */
template <io_converter KernelType, typename CharType>
class code_cvt : public abs_cvt<KernelType, CharType, true, true>
{
    using BT = abs_cvt<KernelType, CharType, true, true>;
    friend BT; // for put_main, get_main, and private hooks

public:
    using device_type = typename KernelType::device_type;   ///< 底层设备类型 / Underlying device type.
    using internal_type = CharType;                          ///< 本层内部字符类型 / Internal character type at this layer.
    using external_type = typename KernelType::internal_type; ///< 底层内核的内部类型（即本层外部类型）/ Internal type of the underlying kernel (external type at this layer).

private:
    /// 内部字符与外部字节的大小比（用于缓冲区计算）/ Size ratio of internal to external type (for buffer sizing).
    constexpr static std::size_t s_ie_ratio = sizeof(internal_type) / sizeof(external_type);
    /// 内部缓冲区最大大小 / Maximum size of the internal buffer.
    constexpr static std::size_t s_max_buf_size = std::max<std::size_t>(MB_LEN_MAX * 16, s_ie_ratio);

    static_assert(sizeof(internal_type) >= sizeof(external_type));
    static_assert((sizeof(internal_type) % sizeof(external_type)) == 0);
    static_assert(s_max_buf_size % s_ie_ratio == 0);

public:
    /**
     * @lang{ZH}
     * 以指定的底层内核和编码内核参数构造 `code_cvt`。
     *
     * @param kernel   底层 I/O 转换器实例（移动传入）。
     * @param params   转发给 `codecvt_kernel` 构造函数的额外参数
     *                 （例如，对于 locale-based 内核，为区域设置名称字符串）。
     * @endif
     *
     * @lang{EN}
     * Construct a `code_cvt` with the specified underlying kernel and encoding
     * kernel parameters.
     *
     * @param kernel   Underlying I/O converter instance (moved in).
     * @param params   Additional parameters forwarded to the `codecvt_kernel` constructor
     *                 (e.g., a locale name string for the locale-based kernel).
     * @endif
     */
    template <typename ... TParams>
    code_cvt(KernelType kernel, TParams&&... params)
        : BT(std::move(kernel))
        , m_cvt_kernel(std::forward<TParams>(params)...)
    {}

    /**
     * @lang{ZH}
     * 拷贝构造函数（仅当 `KernelType` 满足 `std::copy_constructible` 时可用）。
     * @endif
     *
     * @lang{EN}
     * Copy constructor (available only when `KernelType` satisfies `std::copy_constructible`).
     * @endif
     */
    code_cvt(const code_cvt& val)
        requires (std::copy_constructible<KernelType>)
        : BT(val)
        , m_cvt_kernel(val.m_cvt_kernel)
        , m_accu_len(val.m_accu_len)
    {}

    /**
     * @lang{ZH}
     * 拷贝赋值运算符（仅当 `KernelType` 满足 `std::copy_constructible` 时可用）。
     * 通过拷贝后移动实现强异常安全保证。
     * @endif
     *
     * @lang{EN}
     * Copy assignment operator (available only when `KernelType` satisfies
     * `std::copy_constructible`). Implemented via copy-then-move to provide
     * the strong exception safety guarantee.
     * @endif
     */
    code_cvt& operator=(const code_cvt& val)
        requires (std::copy_constructible<KernelType>)
    {
        if (this == &val) return *this;
        code_cvt tmp(val);
        *this = std::move(tmp);
        return *this;
    }

    /**
     * @lang{ZH}
     * 移动构造函数。源对象移动后处于有效但未指定的状态（`m_accu_len` 重置为 0）。
     * @endif
     *
     * @lang{EN}
     * Move constructor. The source object is left in a valid but unspecified state
     * after the move (`m_accu_len` is reset to 0).
     * @endif
     */
    // BT's move constructor takes only the base subobject; this class's members are still
    // val's to move from afterwards.
    // NOLINTBEGIN(bugprone-use-after-move)
    code_cvt(code_cvt&& val) noexcept
        : BT(std::move(val))
        , m_cvt_kernel(std::move(val.m_cvt_kernel))
        , m_accu_len(val.m_accu_len)
    {
        val.m_accu_len = 0;
    }
    // NOLINTEND(bugprone-use-after-move)

    /**
     * @lang{ZH}
     * 移动赋值运算符。源对象移动后处于有效但未指定的状态（`m_accu_len` 重置为 0）。
     * @endif
     *
     * @lang{EN}
     * Move assignment operator. The source object is left in a valid but unspecified
     * state after the move (`m_accu_len` is reset to 0).
     * @endif
     */
    code_cvt& operator=(code_cvt&& val) noexcept
    {
        if (this == &val) return *this;

        // Finalize this object's old encoding stream before replacing it.
        try { close_stream(); }
        catch (...) {} // NOLINT(bugprone-empty-catch)

        BT::operator=(std::move(val));
        m_cvt_kernel = std::move(val.m_cvt_kernel);
        m_accu_len = val.m_accu_len;
        val.m_accu_len = 0;
        return *this;
    }

    ~code_cvt() noexcept
    {
        try { close_stream(); }
        catch (...) {} // NOLINT(bugprone-empty-catch)
    }

private:
    /**
     * @lang{ZH}
     * `abs_cvt::detach()` 的钩子，在 kernel 层 `detach()` 之前调用。
     *
     * 负责执行 `code_cvt` 层面的清理（`close_stream()`），并将捕获到的异常以
     * `exception_ptr` 形式返回；调用方（`abs_cvt::detach()`）负责按 first-failure-wins
     * 与 kernel 层异常合并。本函数为 `noexcept`，此约束由 `abs_cvt` 的 `static_assert` 强制。
     *
     * @return 捕获到的首个清理异常；无异常时为 `nullptr`。
     * @endif
     *
     * @lang{EN}
     * Hook for `abs_cvt::detach()`, called before the kernel-level `detach()`.
     *
     * Performs `code_cvt`-layer cleanup (`close_stream()`) and returns any captured
     * exception as an `exception_ptr`; the caller (`abs_cvt::detach()`) merges it
     * with the kernel-layer exception under first-failure-wins.
     * Must be `noexcept` — enforced by a `static_assert` in `abs_cvt`.
     *
     * @return The first captured cleanup exception, or `nullptr` if none.
     * @endif
     */
    std::exception_ptr detach_impl() noexcept
    {
        std::exception_ptr local_err = nullptr;
        try { close_stream(); }
        catch (...) { local_err = std::current_exception(); }
        return local_err;
    }

    /**
     * @lang{ZH}
     * `abs_cvt::main_cont_beg()` 的钩子，在 kernel 层 `main_cont_beg()` 之后调用。
     *
     * 负责重置编码转换状态并清零累计字符计数，使主内容阶段从干净状态开始。
     * 允许抛出异常；调用方会将 `m_io_status` 重置为 `neutral` 并设置污染标志后透传。
     * @endif
     *
     * @lang{EN}
     * Hook for `abs_cvt::main_cont_beg()`, called after the kernel-level
     * `main_cont_beg()`.
     *
     * Resets the codec conversion state and clears the accumulated character count
     * so the main-content phase begins from a clean state.
     * May throw; the caller resets `m_io_status` to `neutral` and sets the taint
     * flag before rethrowing.
     * @endif
     */
    void main_cont_beg_impl()
    {
        m_cvt_kernel.init_state();
        m_accu_len = 0;
    }

    /**
     * @lang{ZH}
     * `abs_cvt::retrieve()` 的钩子，在 kernel 层 `retrieve()` 之前调用。
     *
     * 认识 `code_cvt_access`：填入本层内核的编码名（`m_cvt_kernel.code()`）。
     * @endif
     *
     * @lang{EN}
     * Hook for `abs_cvt::retrieve()`, called before the kernel-level `retrieve()`.
     *
     * Recognizes `code_cvt_access`: fills in this layer's kernel's encoding name
     * (`m_cvt_kernel.code()`).
     * @endif
     */
    void retrieve_impl(cvt_status& s) const
    {
        if (auto* ptr = dynamic_cast<code_cvt_access*>(&s); ptr)
            ptr->code = m_cvt_kernel.code();
    }

    /**
     * @lang{ZH}
     * 将内部字符序列编码为外部字节并写入底层缓冲区（由 `abs_cvt::put` 调用）。
     * 按块调用编码内核的 `out_helper()`：每块预留 `字符数 × epc()` 字节，保证整块写得下；
     * 成功后更新累计字符计数。
     * @endif
     *
     * @lang{EN}
     * Encode the internal character sequence to external bytes and write them to
     * the underlying buffer (called by `abs_cvt::put`).
     * Invokes the encoding kernel's `out_helper()` chunk by chunk, reserving
     * `characters × epc()` bytes per chunk so the whole chunk fits, and updates the
     * accumulated character count on success.
     * @endif
     */
    void put_main(const internal_type* to, std::size_t to_size)
        requires (cvt_cpt::support_put<KernelType>)
    {
        auto writer = BT::kernel_writer();
        writer.reset(s_max_buf_size);
        const std::size_t epc = m_cvt_kernel.epc();
        const internal_type* cur = to;
        const internal_type* const end = to + to_size;
        while (cur != end)
        {
            const std::size_t n = std::min<std::size_t>(static_cast<std::size_t>(end - cur),
                                                         s_max_buf_size / epc);
            const std::size_t buf_len = n * epc;
            external_type* out_beg = writer.put_buf(buf_len);
            external_type* out_next = out_beg;
            put_buf_guard guard{writer, buf_len};

            // Room for n * epc bytes: the kernel stops early only at a character it
            // cannot encode.
            const bool ok = m_cvt_kernel.out_helper(cur, cur + n, out_next, out_beg + buf_len);
            guard.used(static_cast<std::size_t>(out_next - out_beg));
            if (!ok)
                throw cvt_error("code_cvt::put fail: input character cannot be encoded");
        }
        // commit() is the responsibility of abs_cvt::put; m_accu_len is
        // updated only on success so that a thrown encoding error leaves
        // it untouched (the converter will be tainted by abs_cvt::put,
        // so further reads of m_accu_len are blocked anyway).
        m_accu_len += to_size;
    }

    /**
     * @lang{ZH}
     * 从底层缓冲区读取外部字节并解码为内部字符（由 `abs_cvt::get` 调用）。
     *
     * 已交出字符之后遇到无效序列或输入截断在字符中间时，不消费那些字节、不报错，先返回已交出的
     * 字符，下一次 `get` 从那里重新解码时自然报出；一个字符都没交出时当场抛出，无效序列只跳过
     * 首字节。下层抛出的异常经返回值带回（见 `abs_cvt` 对 `get_main` 的约定）。
     * 内核上次已解码、因输出位置不够而暂存的字符（`has_pending_get()`，如代理对的低位）
     * 最先交出。
     *
     * @return `first` 为实际读取并解码的内部字符数量，`second` 为遇到的错误（无错误为 `nullptr`）。
     * @endif
     *
     * @lang{EN}
     * Read external bytes from the underlying buffer and decode them into
     * internal characters (called by `abs_cvt::get`).
     *
     * An invalid sequence, or input cut off inside a character, met after characters were
     * delivered is left unconsumed and unreported: this call returns the characters, and the
     * next `get` reports it when it decodes from there. With nothing delivered it throws at
     * once, and an invalid sequence has only its first byte skipped. Exceptions from the layer
     * below travel back through the return value (see what `abs_cvt` requires of `get_main`).
     * A character the kernel decoded last time but held back for lack of room
     * (`has_pending_get()`, the low surrogate of a pair, say) is handed over first.
     *
     * @return `first` is the number of internal characters actually read and decoded,
     *         `second` the error hit (`nullptr` if none).
     * @endif
     */
    std::pair<std::size_t, std::exception_ptr>
    get_main(internal_type* to, std::size_t to_max) noexcept
        requires (cvt_cpt::support_get<KernelType>)
    {
        std::size_t total_size = 0;
        try
        {
            if (to_max == 0) return {0, nullptr};
            if (m_cvt_kernel.has_pending_get())
            {
                // A character the kernel fully decoded last time but had no room for (the
                // low surrogate of a pair) needs no bytes, only room: an empty input hands
                // it over. Without this, at EOF the loop below returns before asking.
                const external_type* none = nullptr;
                const internal_type* const to_before = to;
                (void)m_cvt_kernel.in_helper(none, none, to, to + to_max);
                total_size = static_cast<std::size_t>(to - to_before);
                m_accu_len += total_size;
            }
            auto reader = BT::kernel_reader();
            reader.reset(s_max_buf_size);

            std::size_t prev_rollback = 0;
            while (total_size < to_max)
            {
                std::size_t dest_size = std::min<std::size_t>(to_max - total_size, s_max_buf_size);
                dest_size = (std::max)(dest_size, prev_rollback + 1);

                if (dest_size > s_max_buf_size) [[unlikely]]
                    throw cvt_error("code_cvt::get fail: input sequence too long");

                auto [ptr, cur_size] = reader.get_buf(dest_size);
                if (cur_size == prev_rollback)
                {
                    // Nothing more below. An incomplete sequence goes back where it was:
                    // every later get finds it again, until a reposition drops it.
                    if (prev_rollback != 0)
                        reader.rollback(prev_rollback);
                    if (prev_rollback == 0 || total_size != 0)
                        return {total_size, nullptr};
                    throw cvt_error("code_cvt::get fail: partial input sequence");
                }

                auto ext_cur = ptr;
                const internal_type* const to_before = to;
                const bool succ = m_cvt_kernel.in_helper(ext_cur, ptr + cur_size, to, to + to_max - total_size);
                const auto int_len = static_cast<std::size_t>(to - to_before);

                // in_helper may have written `int_len` chars into `to` before hitting an
                // invalid byte: count them before anything can throw.
                m_accu_len += int_len;
                total_size += int_len;

                if (!succ)
                {
                    // ext_cur is at the start of the bad sequence. With characters to hand
                    // over, leave it there for the next get to find and report. Otherwise
                    // report it now and skip its first byte, as block reads always did.
                    if (total_size != 0)
                    {
                        if (ext_cur != ptr + cur_size)
                            reader.rollback(ptr + cur_size - ext_cur);
                        return {total_size, nullptr};
                    }
                    const auto* resume = (std::min)(ext_cur + 1, ptr + cur_size);
                    if (resume != ptr + cur_size)
                        reader.rollback(ptr + cur_size - resume);
                    throw cvt_error("code_cvt::get fail: invalid external sequence");
                }

                if (ext_cur == ptr + cur_size)
                    prev_rollback = 0;
                else
                {
                    prev_rollback = ptr + cur_size - ext_cur;
                    reader.rollback(prev_rollback);
                }
            }
            return {total_size, nullptr};
        }
        catch (...)
        {
            return {total_size, std::current_exception()};
        }
    }

    /**
     * @lang{ZH}
     * `abs_cvt::is_eof` 的派生层 hook：内核还暂存着已解码而未交出的字符时不算到达末尾，
     * 否则与默认的 `kernel_is_eof()` 相同。
     * @endif
     *
     * @lang{EN}
     * Derived-layer hook for `abs_cvt::is_eof`: while the kernel holds a decoded character
     * back, not yet handed over, the end is not reached; otherwise as the default
     * `kernel_is_eof()`.
     * @endif
     */
    [[nodiscard]] bool is_eof_impl()
        requires (cvt_cpt::support_get<KernelType>)
    {
        return !m_cvt_kernel.has_pending_get() && BT::kernel_is_eof();
    }

    /**
     * @lang{ZH}
     * 切换至输入（读取）模式的派生层前置检查 hook。
     * 从输出模式切换时，要求编码转换状态为初始状态。
     *
     * @throws cvt_error 若不满足上述前置条件。
     * @endif
     *
     * @lang{EN}
     * Derived-layer precondition hook for switching to input (reading) mode.
     * When switching from output mode, the encoding conversion state must be
     * in its initial state.
     *
     * @throws cvt_error If the preconditions above are not met.
     * @endif
     */
    void switch_to_get_impl()
        requires (cvt_cpt::support_io_switch<KernelType>)
    {
        if (BT::m_io_status == io_status::output)
        {
            if (!m_cvt_kernel.is_init_state())
                throw cvt_error("code_cvt::switch_to_get fail: converter not in initial state");
        }
    }

    /**
     * @lang{ZH}
     * 切换至输出（写入）模式的派生层前置检查 hook。
     * 调用之前 `abs_cvt::switch_to_put` 已把取数区还给下层（见该函数）。
     * 从输入模式切换时，要求编码转换状态为初始状态；对于变长或状态依赖编码，还要求已到达 EOF
     * （`is_eof()`：没有待报的错误、下层也到了末尾），否则再写入会影响写入内容之后的解析。
     * 定长编码可以读到一半就切换：若底层的位置与调用方读到的逻辑位置不一致（出错时跳过的
     * 坏字节不计入逻辑位置），先重定位到逻辑位置（`seek_impl(m_accu_len)`），再切换；
     * 写入从逻辑位置开始。重定位之后若下层切换失败，本层仍处于读模式、停在逻辑位置，再读会
     * 重新读到那些字节（坏字节则再次报错），与切换前看不出差别。
     *
     * @throws cvt_error 若不满足上述前置条件。
     * @endif
     *
     * @lang{EN}
     * Derived-layer precondition hook for switching to output (writing) mode.
     * By the time it runs, `abs_cvt::switch_to_put` has handed the read area back to the
     * layer below (see there). When switching from input mode, the encoding conversion state
     * must be in its initial state; for variable-length or state-dependent encodings, EOF must
     * also have been reached (`is_eof()`: no pending error, the layer below at its end), since
     * writing earlier would change how what follows the written text decodes.
     * A fixed-length encoding may switch halfway through reading: if the layer below stands
     * elsewhere than the logical position the caller has read to (a bad byte skipped on an
     * error does not count towards it), it is first repositioned to the logical position
     * (`seek_impl(m_accu_len)`); writing then starts there. Should the layer below fail to
     * switch after the repositioning, this layer is still reading, at the logical position,
     * and reads those bytes again (a bad byte fails again): nothing to tell it from before
     * the attempt.
     *
     * @throws cvt_error If the preconditions above are not met.
     * @endif
     */
    void switch_to_put_impl()
        requires (cvt_cpt::support_io_switch<KernelType>)
    {
        if (BT::m_io_status == io_status::input)
        {
            if (!m_cvt_kernel.is_init_state())
                throw cvt_error("code_cvt::switch_to_put fail: internal state is not neutral");

            if (m_cvt_kernel.is_var_length() || m_cvt_kernel.is_state_dep())
            {
                if (!this->is_eof())
                    throw cvt_error("code_cvt::switch_to_put fail: internal buffer not empty");
            }
            else if constexpr (cvt_cpt::support_positioning<KernelType>)
            {
                // Write where the caller stopped reading.
                if (BT::kernel_tell() != m_accu_len * m_cvt_kernel.epc())
                    seek_impl(m_accu_len);
            }
        }
    }

    /**
     * @lang{ZH}
     * 返回当前流中已处理的内部字符总数（即逻辑位置）。
     *
     * @return 已处理的内部字符数量。
     * @endif
     *
     * @lang{EN}
     * Return the total number of internal characters processed so far in the stream
     * (i.e., the logical position).
     *
     * @return Number of internal characters processed.
     * @endif
     */
    [[nodiscard]] std::size_t tell_impl() const
        requires (cvt_cpt::support_positioning<KernelType>)
    {
        return m_accu_len;
    }

    /**
     * @lang{ZH}
     * 将流定位至指定的绝对内部字符位置。
     * 对于变长或状态依赖编码，仅允许 `seek(0)`（定位至流起始）且须处于输入模式。
     *
     * @param pos 目标内部字符位置。
     *
     * @throws cvt_error 若当前使用变长或状态依赖编码且不满足上述条件，
     *                   或目标位置导致底层设备字节偏移溢出。
     * @endif
     *
     * @lang{EN}
     * Position the stream to the specified absolute internal character position.
     * For variable-length or state-dependent encodings, only `seek(0)` (repositioning
     * to the beginning of the stream) in input mode is permitted.
     *
     * @param pos Target internal character position.
     *
     * @throws cvt_error If the encoding is variable-length or state-dependent and the
     *                   above conditions are not met, or if the target position causes
     *                   a byte-offset overflow in the underlying device.
     * @endif
     */
    void seek_impl(std::size_t pos)
        requires (cvt_cpt::support_positioning<KernelType>)
    {
        const bool needs_state_reset =
            m_cvt_kernel.is_var_length() || m_cvt_kernel.is_state_dep();

        if (needs_state_reset && (pos != 0 || BT::m_io_status == io_status::output))
            throw cvt_error("code_cvt::seek fail: cannot seek with dependent converter");

        const unsigned epc = m_cvt_kernel.epc();
        if (pos > (std::numeric_limits<std::size_t>::max)() / epc)
            throw cvt_error("code_cvt::seek fail: position overflow");

        // Commit lower layer first. If it throws, this object is unchanged
        // (strong exception guarantee). After this point the remaining
        // mutations are noexcept (mbstate_t reset / scalar assignment), so
        // we cannot end up half-updated.
        BT::kernel_seek(pos * epc);

        if (needs_state_reset)
            m_cvt_kernel.init_state();
        m_accu_len = pos;
    }

    /**
     * @lang{ZH}
     * 将流重新定位至底层设备相对字节位置所对应的内部字符位置。
     * 仅支持定长且状态无关的编码；否则抛出异常。
     * 调用完成后验证底层设备新位置必须是编码单元大小的整数倍（对齐检查）。
     *
     * @param pos 传递给底层内核 `rseek` 的相对外部字节位置。
     *
     * @throws cvt_error 若编码为变长或状态依赖型、位置溢出，或底层设备新位置未对齐。
     * @endif
     *
     * @lang{EN}
     * Reposition the stream to the internal character position corresponding to the
     * specified relative external byte position in the underlying device.
     * Only fixed-length, state-independent encodings are supported; throws otherwise.
     * After the call, validates that the resulting device byte position is aligned
     * to the encoding unit size.
     *
     * @param pos Relative external byte position passed to the underlying kernel's `rseek`.
     *
     * @throws cvt_error If the encoding is variable-length or state-dependent, if the
     *                   position overflows, or if the resulting device position is misaligned.
     * @endif
     */
    void rseek_impl(std::size_t pos)
        requires (cvt_cpt::support_positioning<KernelType>)
    {
        if (m_cvt_kernel.is_var_length() || m_cvt_kernel.is_state_dep())
            throw cvt_error("code_cvt::rseek fail: cannot seek with dependent converter");

        const unsigned epc = m_cvt_kernel.epc();
        if (pos > (std::numeric_limits<std::size_t>::max)() / epc)
            throw cvt_error("code_cvt::rseek fail: position overflow");

        const std::size_t saved_dev_pos = BT::kernel_tell();
        BT::kernel_rseek(pos * epc);
        const std::size_t new_dev_pos = BT::kernel_tell();

        if (new_dev_pos % epc != 0)
        {
            // Restore device so this call appears atomic. If the restore
            // itself throws, suppress it — the caller already gets a
            // cvt_error and is expected to re-seek before further use;
            // surfacing a different exception here would only obscure the
            // failure mode.
            try { BT::kernel_seek(saved_dev_pos); } catch (...) {} // NOLINT(bugprone-empty-catch)
            throw cvt_error("code_cvt::rseek fail: partial sequence");
        }

        m_accu_len = new_dev_pos / epc;
        m_cvt_kernel.init_state();
    }

private:
    /**
     * @lang{ZH}
     * 关闭流：将编码转换状态重置为初始状态，将 I/O 方向恢复为 `neutral`，
     * 并清除 BOS 标志和累计字符计数。
     * 由 `attach()` 和 `detach()` 在替换底层设备前内部调用。
     * @endif
     *
     * @lang{EN}
     * Close the stream: reset the encoding conversion state to its initial value,
     * revert the I/O direction to `neutral`, and clear both the BOS flag and the
     * accumulated character count.
     * Called internally by `attach()` and `detach()` before replacing the underlying device.
     * @endif
     */
    void close_stream()
    {
        struct state_guard
        {
            code_cvt& self;

            explicit state_guard(code_cvt& value) noexcept : self(value) {}
            state_guard(const state_guard&) = delete;
            state_guard& operator=(const state_guard&) = delete;
            state_guard(state_guard&&) = delete;
            state_guard& operator=(state_guard&&) = delete;

            ~state_guard() noexcept
            {
                self.m_cvt_kernel.init_state();
                self.BT::m_io_status = io_status::neutral;
                self.BT::m_is_bos_done = false;
                self.m_accu_len = 0;
            }
        } guard{*this};

        if constexpr (cvt_cpt::support_put<KernelType>)
        {
            if (BT::m_io_status == io_status::output)
            {
                std::array<external_type, MB_LEN_MAX> buffer{};
                const std::size_t count = m_cvt_kernel.unshift(buffer.data(), buffer.size());

                if (count != 0)
                {
                    auto writer = BT::kernel_writer();
                    writer.reset(count);
                    std::copy_n(buffer.data(), count, writer.put_buf(count));
                    writer.commit();
                }
            }
        }
    }

protected:
    // NOLINTNEXTLINE(cppcoreguidelines-non-private-member-variables-in-classes)
    codecvt_kernel<external_type, internal_type> m_cvt_kernel; ///< 编码转换内核实例 / Encoding conversion kernel instance.

private:
    std::size_t m_accu_len = 0; ///< 已处理的内部字符总数（逻辑位置）/ Total internal characters processed (logical position).
};

/**
 * @lang{ZH}
 * 编码转换工厂类的主模板前向声明（不提供通用实现）。
 * 仅为以下特化版本提供实现：
 * - `code_cvt_creator<char, TInt>`：创建基于区域设置的 `code_cvt` 实例。
 * - `code_cvt_creator<char8_t, TInt>`：创建 UTF-8 `code_cvt` 实例。
 * @endif
 *
 * @lang{EN}
 * Primary template forward declaration for the encoding converter factory class
 * (no generic implementation is provided). Only the following specializations
 * are implemented:
 * - `code_cvt_creator<char, TInt>`: Creates locale-based `code_cvt` instances.
 * - `code_cvt_creator<char8_t, TInt>`: Creates UTF-8 `code_cvt` instances.
 * @endif
 */
template <typename TExt, typename TInt>
class code_cvt_creator;

/**
 * @lang{ZH}
 * 基于区域设置（locale）的 `code_cvt` 工厂类（char <-> wchar_t/char32_t）。
 * 持有一个区域设置名称，并通过 `create()` 方法为给定底层内核生成 `code_cvt` 实例。
 * 满足 `cvt_creator` 概念。
 *
 * @warning 由本工厂建出的转换器**不做 Unicode 标量值校验**，能不能编码全看 locale 的编码集；
 *          glibc 的 UTF-8 会静默接受 0x10FFFF 以上的码点。判据与后果见
 *          `codecvt_kernel<char, TInt>` 的 `@warning`；需要严格判据请改用
 *          `code_cvt_creator<char8_t, TInt>`。
 * @endif
 *
 * @lang{EN}
 * Factory class for locale-based `code_cvt` instances (char <-> wchar_t/char32_t).
 * Holds a locale name and creates `code_cvt` instances for a given underlying
 * kernel via the `create()` method. Satisfies the `cvt_creator` concept.
 *
 * @warning Converters built by this factory perform **no Unicode Scalar Value
 *          validation**; what can be encoded is up to the locale's charset, and glibc's
 *          UTF-8 silently accepts code points above 0x10FFFF. See the `@warning` on
 *          `codecvt_kernel<char, TInt>` for the rule and its consequences; for strict
 *          semantics use `code_cvt_creator<char8_t, TInt>` instead.
 * @endif
 */
template <typename TInt>
    requires std::is_same_v<TInt, wchar_t> ||
                (std::is_same_v<TInt, char32_t> &&
                 wchar_t_is_utf32)
class code_cvt_creator<char, TInt>
{
public:
    using category = CvtCreatorCategory;

    /**
     * @lang{ZH}
     * 以指定的区域设置名称构造工厂实例。
     *
     * @param name 区域设置名称，将在每次调用 `create()` 时传递给所创建的 `code_cvt`。
     * @endif
     *
     * @lang{EN}
     * Construct the factory with the specified locale name.
     *
     * @param name Locale name to be passed to each `code_cvt` instance created by `create()`.
     * @endif
     */
    explicit code_cvt_creator(std::string name)
        : m_name(std::move(name)) {}

    code_cvt_creator(const code_cvt_creator&) = default;
    code_cvt_creator(code_cvt_creator&&) = default;
    code_cvt_creator& operator=(const code_cvt_creator&) = default;

    // Not defaulted: a self-move would empty the name. Self-move changes nothing.
    code_cvt_creator& operator=(code_cvt_creator&& val) noexcept
    {
        if (this != &val)
            m_name = std::move(val.m_name);
        return *this;
    }

    /**
     * @lang{ZH}
     * 为指定的底层内核创建一个 `code_cvt` 实例。
     * 要求 `TKernel::internal_type` 为 `char`（由 `static_assert` 在编译期强制检查）。
     *
     * @tparam TKernel 底层 I/O 转换器类型，须满足 `io_converter` 概念。
     * @param  kernel  底层转换器实例（完美转发）。
     *
     * @return 已配置区域设置的 `code_cvt<TKernel, TInt>` 实例。
     * @endif
     *
     * @lang{EN}
     * Create a `code_cvt` instance for the specified underlying kernel.
     * Requires `TKernel::internal_type` to be `char` (enforced by `static_assert`
     * at compile time).
     *
     * @tparam TKernel Underlying I/O converter type, must satisfy the `io_converter` concept.
     * @param  kernel  Underlying converter instance (perfect-forwarded).
     *
     * @return A `code_cvt<TKernel, TInt>` instance configured with the stored locale name.
     * @endif
     */
    template <io_converter TKernel>
    auto create(TKernel&& kernel) const
    {
        static_assert(std::is_same_v<typename TKernel::internal_type, char>);
        return code_cvt<TKernel, TInt>{std::forward<TKernel>(kernel), m_name};
    }
private:
    std::string m_name; ///< 区域设置名称 / Locale name.
};

/**
 * @lang{ZH}
 * UTF-8 编码的 `code_cvt` 工厂类（char8_t <-> char32_t/wchar_t）。
 * 无状态，不需要区域设置。通过 `create()` 方法为给定底层内核生成 `code_cvt` 实例。
 * 满足 `cvt_creator` 概念。`wchar_t` 在 `wchar_t_is_utf32` 的平台上是 UTF-32，在
 * `wchar_t_is_utf16` 的平台（Windows）上是 UTF-16，两者都不是的平台（如 macOS）不提供。
 * @endif
 *
 * @lang{EN}
 * Factory class for UTF-8 `code_cvt` instances (char8_t <-> char32_t/wchar_t).
 * Stateless; no locale is required. Creates `code_cvt` instances for a given
 * underlying kernel via the `create()` method. Satisfies the `cvt_creator` concept.
 * `wchar_t` is UTF-32 where `wchar_t_is_utf32` holds and UTF-16 where `wchar_t_is_utf16`
 * holds (Windows); where neither does (macOS, say) it is not provided.
 * @endif
 */
template <typename TInt>
    requires std::is_same_v<TInt, char32_t> ||
                (std::is_same_v<TInt, wchar_t> &&
                 (wchar_t_is_utf32 || wchar_t_is_utf16))
class code_cvt_creator<char8_t, TInt>
{
public:
    using category = CvtCreatorCategory;
    code_cvt_creator() = default;

    /**
     * @lang{ZH}
     * 为指定的底层内核创建一个 UTF-8 `code_cvt` 实例。
     * 要求 `TKernel::internal_type` 为 `char8_t`（由 `static_assert` 在编译期强制检查）。
     *
     * @tparam TKernel 底层 I/O 转换器类型，须满足 `io_converter` 概念。
     * @param  kernel  底层转换器实例（完美转发）。
     *
     * @return 使用无状态 UTF-8 内核的 `code_cvt<TKernel, TInt>` 实例。
     * @endif
     *
     * @lang{EN}
     * Create a UTF-8 `code_cvt` instance for the specified underlying kernel.
     * Requires `TKernel::internal_type` to be `char8_t` (enforced by `static_assert`
     * at compile time).
     *
     * @tparam TKernel Underlying I/O converter type, must satisfy the `io_converter` concept.
     * @param  kernel  Underlying converter instance (perfect-forwarded).
     *
     * @return A `code_cvt<TKernel, TInt>` instance using the stateless UTF-8 kernel.
     * @endif
     */
    template <io_converter TKernel>
    auto create(TKernel&& kernel) const
    {
        static_assert(std::is_same_v<typename TKernel::internal_type, char8_t>);
        return code_cvt<TKernel, TInt>{std::forward<TKernel>(kernel)};
    }
};
}
