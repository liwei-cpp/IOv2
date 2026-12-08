// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file numeric.h
 * @lang{ZH}
 * 定义了 `numeric<CharT>` facet 类，提供基于 locale 的数值格式化（输出）与解析（输入）功能。
 * 涵盖整数、浮点数、布尔值和指针类型，支持分组、基数、符号、对齐和精度等格式化控制。
 * @endif
 *
 * @lang{EN}
 * Defines the `numeric<CharT>` facet class, providing locale-aware numeric formatting
 * (output) and parsing (input). Covers integer, floating-point, boolean, and pointer
 * types, with support for grouping, base, sign, alignment, and precision formatting controls.
 * @endif
 */
#pragma once
#include <IOv2/common/clocale_wrapper.h>
#include <IOv2/common/defs.h>
#include <IOv2/common/metafunctions.h>
#include <IOv2/facet/ctype.h>
#include <IOv2/facet/facet_common.h>
#include <IOv2/facet/facet_helper.h>
#include <IOv2/facet/numeric_details.h>
#include <IOv2/io/io_base.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace IOv2
{
/**
 * @lang{ZH}
 * @brief 基于 locale 的数值格式化与解析 facet。
 *
 * 封装了 `numeric_conf<CharT>` 提供的 locale 参数（小数点、千位分隔符、分组规则、布尔名称）
 * 和 `ctype<CharT>` 提供的字符扩宽能力，通过 `put()` 系列重载将数值格式化为字符序列，
 * 通过 `get()` 系列重载从字符流中解析数值。
 *
 * @tparam CharT 字符类型。
 * @endif
 *
 * @lang{EN}
 * @brief A locale-aware numeric formatting and parsing facet.
 *
 * Encapsulates locale parameters from `numeric_conf<CharT>` (decimal point, thousands
 * separator, grouping rules, boolean names) and character-widening from `ctype<CharT>`.
 * Numeric values are formatted into character sequences via `put()` overloads, and
 * parsed from character streams via `get()` overloads.
 *
 * @tparam CharT The character type.
 * @endif
 */
template <typename CharT>
class numeric
{
public:
    /**
     * @lang{ZH}
     * @brief 关联的配置对象创建规则类型。
     * @endif
     *
     * @lang{EN}
     * @brief The creation-rule type for the associated configuration objects.
     * @endif
     */
    using create_rules = facet_create_rule<facet_create_pack<numeric_conf<CharT>, ctype<CharT>>>;

    /**
     * @lang{ZH}
     * @brief 字符类型。
     * @endif
     *
     * @lang{EN}
     * @brief The character type.
     * @endif
     */
    using char_type = CharT;

    /**
     * @lang{ZH}
     * @brief 构造函数，初始化所有 locale 相关参数并预先扩宽输入/输出原子字符集。
     *
     * 从 `numeric_conf` 中复制小数点、千位分隔符、分组规则和布尔名称，
     * 然后通过 `ctype::widen_seq` 与 `ctype::widen` 将各原子字符扩宽为目标字符
     * 类型，分别填充 `m_in`（用于解析）和 `m_out`（用于格式化）。
     * 在 `wchar_t` 和 `char32_t` 类型下，还会在 debug/sanitizer 构建中断言
     * 扩宽结果的单射性。
     *
     * @tparam TConfPtr 满足 `shared_ptr_to<numeric_conf<CharT>>` 约束的共享指针类型。
     * @tparam TCtypePtr 满足 `shared_ptr_to<ctype<CharT>>` 约束的共享指针类型。
     * @param p_obj 指向 `numeric_conf` 配置对象的共享指针，不得为空。
     * @param p_ctype 指向 `ctype` 配置对象的共享指针，不得为空。
     * @throw io_error 若任一指针为空。
     * @endif
     *
     * @lang{EN}
     * @brief Constructor that initializes all locale-related parameters and pre-widens the input/output atom character sets.
     *
     * Copies the decimal point, thousands separator, grouping rules, and boolean names
     * from `numeric_conf`, then widens two ASCII atom character sets to the target
     * character type via `ctype::widen_seq` and `ctype::widen`, populating `m_in`
     * (for parsing) and `m_out` (for formatting). On `wchar_t` and `char32_t`, also asserts
     * the injectivity of the widened results in debug/sanitizer builds.
     *
     * @tparam TConfPtr A shared pointer type satisfying `shared_ptr_to<numeric_conf<CharT>>`.
     * @tparam TCtypePtr A shared pointer type satisfying `shared_ptr_to<ctype<CharT>>`.
     * @param p_obj Shared pointer to the `numeric_conf` configuration object; must not be null.
     * @param p_ctype Shared pointer to the `ctype` configuration object; must not be null.
     * @throw io_error If either pointer is null.
     * @endif
     */
    template <shared_ptr_to<numeric_conf<CharT>> TConfPtr,
              shared_ptr_to<ctype<CharT>> TCtypePtr>
    numeric(TConfPtr p_obj, TCtypePtr p_ctype) : m_ctype(p_ctype)
    {
        if (!p_obj || !p_ctype) throw io_error("shared_ptr is empty");
        m_decimal_point = p_obj->decimal_point();
        m_thousands_sep = p_obj->thousands_sep();
        if (m_decimal_point.empty()) throw io_error("numeric: the decimal point is empty");
        m_true_name = p_obj->truename();
        m_false_name = p_obj->falsename();
        // grouping() is contracted to return the INTERNAL convention
        // (1–255 = group size, 0 = stop, last element implicitly repeats).
        // numeric_conf and any user-derived override are both expected to
        // satisfy this contract — POSIX-style normalisation is done at the
        // POSIX boundary in numeric_conf, not here.
        m_grouping = p_obj->grouping();
        // A user-derived configuration may hand over separators that parsing could not
        // tell apart; grouping goes, as numeric_conf itself does it.
        if (!FacetHelper::punct_distinct<CharT>(m_thousands_sep, m_decimal_point))
            m_grouping.clear();

        // Each alphabet is widened whole and every other atom is widened by
        // name, so nothing here depends on a character sitting at a
        // remembered offset. string_view carries the length, with no trailing
        // '\0' counted; static_assert keeps literal and destination in step.
        constexpr std::string_view hex_lower       = "0123456789abcdef";
        constexpr std::string_view hex_upper       = "0123456789ABCDEF";
        constexpr std::string_view upper_hex_letters = "ABCDEF";
        static_assert(hex_lower.size() == std::tuple_size_v<decltype(out_atoms::lower)>);
        static_assert(hex_upper.size() == std::tuple_size_v<decltype(out_atoms::upper)>);

        m_ctype->widen_seq(hex_lower.data(), hex_lower.data() + hex_lower.size(),
                           m_out.lower.data());
        m_ctype->widen_seq(hex_upper.data(), hex_upper.data() + hex_upper.size(),
                           m_out.upper.data());
        m_out.minus   = m_ctype->widen('-');
        m_out.plus    = m_ctype->widen('+');
        m_out.lower_x = m_ctype->widen('x');
        m_out.upper_x = m_ctype->widen('X');

        // The parser reads a digit's value off the position it matched at, so
        // the two letter cases are laid end to end after the decimal digits:
        // '0'..'9', then 'a'..'f', then 'A'..'F' at s_upper_hex.
        m_ctype->widen_seq(hex_lower.data(), hex_lower.data() + hex_lower.size(),
                           m_in.digits.data());
        m_ctype->widen_seq(upper_hex_letters.data(),
                           upper_hex_letters.data() + upper_hex_letters.size(),
                           m_in.digits.data() + s_upper_hex);
        m_in.minus   = m_out.minus;
        m_in.plus    = m_out.plus;
        m_in.lower_x = m_out.lower_x;
        m_in.upper_x = m_out.upper_x;
        m_in.lower_e = m_ctype->widen('e');
        m_in.upper_e = m_ctype->widen('E');

        if constexpr (std::is_same_v<CharT, wchar_t> ||
                      std::is_same_v<CharT, char32_t>)
        {
            // Distinctness is a property of the whole set a stage works with,
            // so each side is checked as one run: the marks followed by every
            // glyph that side can emit or match.
            std::array<CharT, 26> in_view{m_in.minus, m_in.plus,
                                          m_in.lower_x, m_in.upper_x};
            std::copy(m_in.digits.begin(), m_in.digits.end(), in_view.begin() + 4);
            assert(atoms_pairwise_distinct(in_view.data(), in_view.size()));

            std::array<CharT, 26> out_view{m_out.minus, m_out.plus,
                                           m_out.lower_x, m_out.upper_x};
            std::copy(m_out.lower.begin(), m_out.lower.end(), out_view.begin() + 4);
            std::copy(m_out.upper.begin() + s_hex_letters, m_out.upper.end(),
                      out_view.begin() + 20);
            assert(atoms_pairwise_distinct(out_view.data(), out_view.size()));
        }
    }

public:
    /**
     * @lang{ZH}
     * @brief 返回此 locale 的小数点，可以是多个字符。
     * @return 小数点，非空。
     * @endif
     *
     * @lang{EN}
     * @brief Returns the decimal point for this locale; it may be several characters long.
     * @return The decimal point, never empty.
     * @endif
     */
    const std::basic_string<CharT>& decimal_point() const noexcept { return m_decimal_point; }

    /**
     * @lang{ZH}
     * @brief 返回此 locale 的千位分隔符，可以是多个字符。
     *
     * 只有 `grouping()` 非空时才用到它。
     * @return 千位分隔符，可能为空串。
     * @endif
     *
     * @lang{EN}
     * @brief Returns the thousands separator for this locale; it may be several characters
     *        long.
     *
     * It is used only when `grouping()` is non-empty.
     * @return The thousands separator, possibly empty.
     * @endif
     */
    const std::basic_string<CharT>& thousands_sep() const noexcept { return m_thousands_sep; }

    /**
     * @lang{ZH}
     * @brief 返回此 locale 中 `true` 的文本表示。
     * @return `true` 的文本字符串。
     * @endif
     *
     * @lang{EN}
     * @brief Returns the textual representation of `true` for this locale.
     * @return The text string for `true`.
     * @endif
     */
    const std::basic_string<CharT>& truename() const noexcept { return m_true_name; }

    /**
     * @lang{ZH}
     * @brief 返回此 locale 中 `false` 的文本表示。
     * @return `false` 的文本字符串。
     * @endif
     *
     * @lang{EN}
     * @brief Returns the textual representation of `false` for this locale.
     * @return The text string for `false`.
     * @endif
     */
    const std::basic_string<CharT>& falsename() const noexcept { return m_false_name; }

    /**
     * @lang{ZH}
     * @brief 返回数字分组规则（内部规范化格式）。
     *
     * 向量中每个元素表示一个数字组的位数。若向量为空，则表示不进行分组。
     * @return 数字分组规则向量；为空时表示不分组。
     * @endif
     *
     * @lang{EN}
     * @brief Returns the digit grouping specification in the internal normalized form.
     *
     * Each element in the vector specifies the number of digits in one group.
     * An empty vector indicates that no grouping is applied.
     * @return The digit grouping vector; empty means no grouping.
     * @endif
     */
    [[nodiscard]] const std::vector<uint8_t>& grouping() const noexcept { return m_grouping; }

public:
    /**
     * @lang{ZH}
     * @brief 将布尔值格式化并写入输出迭代器。
     *
     * 若 `boolalpha` 标志未设置，则以整数（0/1）形式格式化，委托给 `insert_int`。
     * 若设置了 `boolalpha`，则使用 locale 的 `truename()`/`falsename()` 文本，
     * 并按 `width()` 和对齐方式插入填充字符。
     *
     * @tparam TIter 输出迭代器类型。
     * @param s 输出迭代器，写入格式化结果。
     * @param io 提供格式标志、宽度和填充字符的流对象。
     * @param v 要格式化的布尔值。
     * @return 写入结束后的输出迭代器。
     * @endif
     *
     * @lang{EN}
     * @brief Formats a boolean value and writes it to the output iterator.
     *
     * Without `boolalpha`, formats as integer 0 or 1 by delegating to `insert_int`.
     * With `boolalpha`, uses the locale's `truename()`/`falsename()` text with width
     * and alignment padding applied.
     *
     * @tparam TIter The output iterator type.
     * @param s Output iterator to receive the formatted result.
     * @param io Stream object providing format flags, width, and fill character.
     * @param v The boolean value to format.
     * @return The output iterator after writing.
     * @endif
     */
    template <typename TIter>
    TIter put(TIter s, ios_base<char_type>& io, bool v) const
    {
        const auto flags = io.flags();
        if ((flags & ios_defs::boolalpha) == 0)
        {
            return insert_int(s, io, static_cast<long>(v));
        }

        const auto& name = v ? m_true_name : m_false_name;
        std::size_t len = name.size();

        const auto w = io.width(0);
        if (w > static_cast<decltype(w)>(len))
        {
            const auto plen = w - len;
            if (plen > ios_defs::max_pad_count)
                throw stream_error("numeric put fail: fill count exceeds max_pad_count");

            // Not fill_alters_reading: the content is a name, not a number, so digits are
            // harmless (setfill('0') << boolalpha is ordinary). What is not is a fill in
            // front that starts either name: "tttrue" would read as a different word.
            const char_type fill = io.fill();
            if ((flags & ios_defs::adjustfield) != ios_defs::left
                && ((!m_true_name.empty() && m_true_name[0] == fill)
                    || (!m_false_name.empty() && m_false_name[0] == fill)))
                throw stream_error("numeric put fail: fill would change the value the field reads as");

            if ((flags & ios_defs::adjustfield) == ios_defs::left)
            {
                s = std::copy(name.begin(), name.end(), s);
                s = std::fill_n(s, plen, fill);
            }
            else
            {
                s = std::fill_n(s, plen, fill);
                s = std::copy(name.begin(), name.end(), s);
            }
            return s;
        }

        return std::copy(name.begin(), name.end(), s);
    }

    /**
     * @lang{ZH}
     * @brief 将整数值格式化并写入输出迭代器，委托给 `insert_int`。
     *
     * @tparam TIter 输出迭代器类型。
     * @tparam TValue 整数类型（非 `bool`）。
     * @param s 输出迭代器，写入格式化结果。
     * @param io 提供格式标志、宽度和填充字符的流对象。
     * @param v 要格式化的整数值。
     * @return 写入结束后的输出迭代器。
     * @endif
     *
     * @lang{EN}
     * @brief Formats an integer value and writes it to the output iterator; delegates to `insert_int`.
     *
     * @tparam TIter The output iterator type.
     * @tparam TValue The integer type (not `bool`).
     * @param s Output iterator to receive the formatted result.
     * @param io Stream object providing format flags, width, and fill character.
     * @param v The integer value to format.
     * @return The output iterator after writing.
     * @endif
     */
    template <typename TIter, typename TValue>
        requires (std::is_integral_v<TValue> && (!std::is_same_v<TValue, bool>))
    TIter put(TIter s, ios_base<char_type>& io, TValue v) const { return insert_int(s, io, v); }

    /**
     * @lang{ZH}
     * @brief 将浮点值格式化并写入输出迭代器，委托给 `insert_float`。
     *
     * 先加宽到 `float_carrier_t` 选出的标准浮点类型，再据其选择 `snprintf` 修饰符：
     * `long double` 用 `'L'`，其他用空修饰符。
     *
     * @tparam TIter 输出迭代器类型。
     * @tparam TValue 浮点类型：`float`、`double`、`long double`，或它们能容纳的扩展浮点类型。
     * @param s 输出迭代器，写入格式化结果。
     * @param io 提供格式标志、宽度、精度和填充字符的流对象。
     * @param v 要格式化的浮点值。
     * @return 写入结束后的输出迭代器。
     * @endif
     *
     * @lang{EN}
     * @brief Formats a floating-point value and writes it to the output iterator; delegates to `insert_float`.
     *
     * The value is first widened to the standard floating-point type `float_carrier_t`
     * selects, which also picks the `snprintf` modifier: `'L'` for `long double`, an empty
     * modifier for the others.
     *
     * @tparam TIter The output iterator type.
     * @tparam TValue The floating-point type: `float`, `double`, `long double`, or an extended
     *         floating-point type one of those represents.
     * @param s Output iterator to receive the formatted result.
     * @param io Stream object providing format flags, width, precision, and fill character.
     * @param v The floating-point value to format.
     * @return The output iterator after writing.
     * @endif
     */
    template <typename TIter, typename TValue>
        requires (std::is_floating_point_v<TValue>)
    TIter put(TIter s, ios_base<char_type>& io, TValue v) const
    {
        // snprintf takes the value as a vararg, which an extended TValue cannot be passed as.
        // See @ref float_carrier_t; the modifier follows the carrier, not TValue.
        using TCarrier = float_carrier_t<TValue>;
        static_assert(represents_v<TCarrier, TValue>,
                      "no standard floating-point type represents TValue exactly");

        if constexpr (std::is_same_v<TCarrier, long double>)
            return insert_float(s, io, static_cast<TCarrier>(v), 'L');
        else
            return insert_float(s, io, static_cast<TCarrier>(v), char());
    }

    /**
     * @lang{ZH}
     * @brief 将指针值以十六进制格式化并写入输出迭代器。
     *
     * 临时将流标志设为 `hex | showbase`（通过 `fmtflags_guard` 保证恢复），
     * 然后将指针值转型为与平台指针大小匹配的无符号整数类型，委托给 `insert_int` 格式化。
     *
     * @tparam TIter 输出迭代器类型。
     * @param s 输出迭代器，写入格式化结果。
     * @param io 提供格式标志、宽度和填充字符的流对象。
     * @param v 要格式化的指针值。
     * @return 写入结束后的输出迭代器。
     * @endif
     *
     * @lang{EN}
     * @brief Formats a pointer value in hexadecimal and writes it to the output iterator.
     *
     * Temporarily sets the stream flags to `hex | showbase` (restored by `fmtflags_guard`),
     * then casts the pointer to a platform-sized unsigned integer type and delegates
     * to `insert_int`.
     *
     * @tparam TIter The output iterator type.
     * @param s Output iterator to receive the formatted result.
     * @param io Stream object providing format flags, width, and fill character.
     * @param v The pointer value to format.
     * @return The output iterator after writing.
     * @endif
     */
    template <typename TIter>
    TIter put(TIter s, ios_base<char_type>& io, const void* v) const
    {
        fmtflags_guard guard(io);
        io.flags((io.flags() & ~(ios_defs::basefield | ios_defs::uppercase))
                 | (ios_defs::hex | ios_defs::showbase));

        return insert_int(s, io, reinterpret_cast<std::uintptr_t>(v)); // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
    }

    /**
     * @lang{ZH}
     * @brief 从字符流中解析布尔值。
     *
     * 若 `boolalpha` 标志未设置，则将输入解析为 `long`（有效值为 0 或 1），
     * 超出范围则按 LWG 23 将结果设为 `true` 并失败。
     * 若设置了 `boolalpha`，则将输入字符与 `truename()`/`falsename()` 逐字符前缀匹配，
     * 以最长匹配确定结果；若无法确定，则按 LWG 23 将结果设为 `false` 并失败。
     * 名字之前的流填充字符先被跳过，除非它就是某个名字的首字符。
     * 解析失败时抛出异常。
     *
     * @tparam TIter 输入迭代器类型。
     * @tparam TSent 哨兵类型，满足 `std::sentinel_for<TIter>`。
     * @param beg 输入范围的起始迭代器。
     * @param end 输入范围的结束哨兵。
     * @param io 提供格式标志与填充字符的流对象。
     * @param v 解析成功后写入结果的布尔值引用。
     * @return 消费输入后的迭代器。
     * @throw stream_error 若解析失败。
     * @endif
     *
     * @lang{EN}
     * @brief Parses a boolean value from the character stream.
     *
     * Without `boolalpha`, the input is parsed as a `long` (valid values are 0 or 1);
     * out-of-range values set the result to `true` and fail per LWG 23.
     * With `boolalpha`, the input is matched character by character against
     * `truename()`/`falsename()` using the longest-match rule; if no match is
     * determined, the result is set to `false` and fails per LWG 23.
     * The stream's fill character is skipped in front of the name first, unless it is the
     * first character of either name.
     * Throws on parse failure.
     *
     * @tparam TIter The input iterator type.
     * @tparam TSent The sentinel type satisfying `std::sentinel_for<TIter>`.
     * @param beg Start iterator of the input range.
     * @param end End sentinel of the input range.
     * @param io Stream object providing format flags and the fill character.
     * @param v Reference to the boolean variable to receive the parsed result.
     * @return The iterator after consuming the parsed input.
     * @throw stream_error If parsing fails.
     * @endif
     */
    template <typename TIter, std::sentinel_for<TIter> TSent>
    TIter get(TIter beg, TSent end, ios_base<char_type>& io, bool& v) const
    {
        bool success = true;

        if (!(io.flags() & ios_defs::boolalpha))
        {
            // Numeric form: read the field as a `long` and accept only 0/1.
            long l = -1;
            std::tie(success, beg) = extract_int(beg, end, io, l);

            if (l == 0 || l == 1) v = static_cast<bool>(l);
            else
            {
                // LWG 23 resolved that a field which does not fit the target
                // still stores a value rather than leaving it untouched: the
                // most positive representable one, which for bool is `true`.
                v = true;
                success = false;
            }
        }
        else
        {
            // `boolalpha` form: match the input against the two locale names.
            //
            // Both names race for the input. A name stays in the running only
            // while every character read so far is a prefix of it, and only
            // while it still has a character left to offer; extraction stops
            // the moment no name can take the next character, which is what
            // keeps the facet from consuming more than it needs.
            const std::basic_string<CharT>& fname = m_false_name;
            const std::basic_string<CharT>& tname = m_true_name;

            // Fill in front of the name is `right` padding. The writer refuses a fill
            // that starts either name, so one that does is left to the match instead.
            const CharT fill = io.fill();
            if ((fname.empty() || fname[0] != fill) && (tname.empty() || tname[0] != fill))
                while (beg != end && *beg == fill)
                    ++beg;

            bool f_live = true;
            bool t_live = true;
            std::size_t n = 0;

            while (beg != end)
            {
                const bool f_open = f_live && n < fname.size();
                const bool t_open = t_live && n < tname.size();
                if (!f_open && !t_open)
                    break;

                const CharT c = *beg;
                const bool f_takes = f_open && fname[n] == c;
                const bool t_takes = t_open && tname[n] == c;
                if (!f_takes && !t_takes)
                    break;

                f_live = f_takes;
                t_live = t_takes;
                ++n;
                ++beg;
            }

            // A name won only if it is still live and came out exactly
            // exhausted; `n != 0` keeps an empty name from matching nothing.
            const bool got_false = f_live && n == fname.size() && n != 0;
            const bool got_true  = t_live && n == tname.size() && n != 0;

            // Exactly one name may win. Both winning means the two are
            // indistinguishable on this input; neither winning means nothing
            // matched. The standard asks for `false` plus a failure either way.
            v = got_true && !got_false;
            if (got_false == got_true)
                success = false;
        }

        if (!success) throw stream_error("numeric::get fail: parse boolean fail");
        return beg;
    }

    /**
     * @lang{ZH}
     * @brief 从字符流中解析整数值，委托给 `extract_int`。
     *
     * 解析失败时抛出异常。
     *
     * @tparam TIter 输入迭代器类型。
     * @tparam TSent 哨兵类型，满足 `std::sentinel_for<TIter>`。
     * @tparam TValue 目标整数类型（非 `bool`）。
     * @param beg 输入范围的起始迭代器。
     * @param end 输入范围的结束哨兵。
     * @param io 提供格式标志的流对象。
     * @param v 解析成功后写入结果的整数引用。
     * @return 消费输入后的迭代器。
     * @throw stream_error 若解析失败。
     * @endif
     *
     * @lang{EN}
     * @brief Parses an integer value from the character stream; delegates to `extract_int`.
     *
     * Throws on parse failure.
     *
     * @tparam TIter The input iterator type.
     * @tparam TSent The sentinel type satisfying `std::sentinel_for<TIter>`.
     * @tparam TValue The target integer type (not `bool`).
     * @param beg Start iterator of the input range.
     * @param end End sentinel of the input range.
     * @param io Stream object providing format flags.
     * @param v Reference to the integer variable to receive the parsed result.
     * @return The iterator after consuming the parsed input.
     * @throw stream_error If parsing fails.
     * @endif
     */
    template <typename TIter, std::sentinel_for<TIter> TSent, typename TValue>
        requires (std::is_integral_v<TValue> && (!std::is_same_v<TValue, bool>))
    TIter get(TIter beg, TSent end, ios_base<char_type>& io, TValue& v) const
    {
        auto [succ, res] = extract_int(beg, end, io, v);
        if (!succ) throw stream_error("numeric::get fail: parse integral fail");
        return res;
    }

    /**
     * @lang{ZH}
     * @brief 从字符流中解析指针地址（十六进制整数）。
     *
     * 临时将流标志设为 `hex`，使用与平台指针大小匹配的无符号整数类型调用 `extract_int`，
     * 再将结果转型为 `void*`。解析失败时抛出异常。
     *
     * @tparam TIter 输入迭代器类型。
     * @tparam TSent 哨兵类型，满足 `std::sentinel_for<TIter>`。
     * @param beg 输入范围的起始迭代器。
     * @param end 输入范围的结束哨兵。
     * @param io 提供格式标志的流对象。
     * @param v 解析成功后写入结果的指针引用。
     * @return 消费输入后的迭代器。
     * @throw stream_error 若解析失败。
     * @endif
     *
     * @lang{EN}
     * @brief Parses a pointer address (hexadecimal integer) from the character stream.
     *
     * Temporarily sets the stream flags to `hex`, calls `extract_int` with a
     * platform-sized unsigned integer type, then casts the result to `void*`.
     * Throws on parse failure.
     *
     * @tparam TIter The input iterator type.
     * @tparam TSent The sentinel type satisfying `std::sentinel_for<TIter>`.
     * @param beg Start iterator of the input range.
     * @param end End sentinel of the input range.
     * @param io Stream object providing format flags.
     * @param v Reference to the pointer variable to receive the parsed result.
     * @return The iterator after consuming the parsed input.
     * @throw stream_error If parsing fails.
     * @endif
     */
    template <typename TIter, std::sentinel_for<TIter> TSent>
    TIter get(TIter beg, TSent end, ios_base<char_type>& io, void*& v) const
    {
        fmtflags_guard guard(io);
        io.flags((io.flags() & ~ios_defs::basefield) | ios_defs::hex);

        std::uintptr_t ul = 0;
        auto [succ, res] = extract_int(beg, end, io, ul);

        v = reinterpret_cast<void*>(ul); // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr)

        if (!succ) throw stream_error("numeric::get fail: parse address fail");
        return res;
    }

    /**
     * @lang{ZH}
     * @brief 从字符流中解析浮点值。
     *
     * 先由 `extract_float` 将有效字符提取并规范化为 "C" locale 的 ASCII 字符串，
     * 再由 `convert_to_v` 将其转换为目标浮点类型。解析失败时抛出异常。
     *
     * @tparam TIter 输入迭代器类型。
     * @tparam TSent 哨兵类型，满足 `std::sentinel_for<TIter>`。
     * @tparam TValue 目标浮点类型。
     * @param beg 输入范围的起始迭代器。
     * @param end 输入范围的结束哨兵。
     * @param io 提供格式标志的流对象。
     * @param v 解析成功后写入结果的浮点数引用。
     * @return 消费输入后的迭代器。
     * @throw stream_error 若解析失败。
     * @endif
     *
     * @lang{EN}
     * @brief Parses a floating-point value from the character stream.
     *
     * First, `extract_float` extracts and normalizes the numeric characters into a
     * "C"-locale ASCII string; then `convert_to_v` converts it to the target
     * floating-point type. Throws on parse failure.
     *
     * @tparam TIter The input iterator type.
     * @tparam TSent The sentinel type satisfying `std::sentinel_for<TIter>`.
     * @tparam TValue The target floating-point type.
     * @param beg Start iterator of the input range.
     * @param end End sentinel of the input range.
     * @param io Stream object providing format flags.
     * @param v Reference to the floating-point variable to receive the parsed result.
     * @return The iterator after consuming the parsed input.
     * @throw stream_error If parsing fails.
     * @endif
     */
    template <typename TIter, std::sentinel_for<TIter> TSent, typename TValue>
        requires (std::is_floating_point_v<TValue>)
    TIter get(TIter beg, TSent end, ios_base<char_type>& io, TValue& v) const
    {
        std::string xtrc;
        xtrc.reserve(32);
        auto [succ, res] = extract_float(beg, end, io, xtrc);
        succ &= convert_to_v(xtrc.c_str(), v);

        if (!succ) throw stream_error("numeric::get fail: parse float fail");
        return res;
    }

private:
    /**
     * @lang{ZH}
     * @brief `TStd` 能否精确表示 `TValue` 的每一个值。
     * @endif
     *
     * @lang{EN}
     * @brief Whether `TStd` represents every value of `TValue` exactly.
     * @endif
     */
    template <typename TStd, typename TValue>
    static constexpr bool represents_v =
        std::numeric_limits<TStd>::digits >= std::numeric_limits<TValue>::digits
        && std::numeric_limits<TStd>::max_exponent >= std::numeric_limits<TValue>::max_exponent
        && std::numeric_limits<TStd>::min_exponent <= std::numeric_limits<TValue>::min_exponent;

    /**
     * @lang{ZH}
     * @brief 承载 `TValue` 进出 C 库的标准浮点类型：能精确表示它的最窄的那个。
     *
     * `strtof` / `strtod` / `strtold` 与 `snprintf` 的可变参数都只认识标准的那三个类型。
     * C++23 扩展浮点类型既不参与默认实参提升，也不允许隐式收窄，因此两个方向都在这个载体
     * 类型上与 C 库交互：读入时判完范围才收窄到 `TValue`，写出时先加宽到载体再交给
     * `snprintf`。`TValue` 本身是标准类型时载体就是它自己。
     * @endif
     *
     * @lang{EN}
     * @brief The standard floating-point type that carries `TValue` in and out of the C
     *        library: the narrowest one that represents it exactly.
     *
     * `strtof` / `strtod` / `strtold` and `snprintf`'s varargs know only the three standard
     * types. A C++23 extended floating-point type neither takes part in the default argument
     * promotions nor allows an implicit narrowing, so both directions meet the C library on this
     * carrier: reading narrows to `TValue` only after the range check, and writing widens to the
     * carrier before handing the value to `snprintf`. When `TValue` is itself a standard type
     * the carrier is that same type.
     * @endif
     */
    template <typename TValue>
    using float_carrier_t =
        std::conditional_t<represents_v<float, TValue>, float,
                           std::conditional_t<represents_v<double, TValue>, double, long double>>;

    /**
     * @lang{ZH}
     * @brief RAII 守卫，在析构时自动恢复 `ios_base` 的格式标志。
     *
     * 用于在临时修改格式标志的代码块中，确保即使发生异常也能还原原始标志。
     * @endif
     *
     * @lang{EN}
     * @brief RAII guard that automatically restores the format flags of an `ios_base` object on destruction.
     *
     * Used in code blocks that temporarily modify format flags, ensuring the original
     * flags are restored even if an exception is thrown.
     * @endif
     */
    struct fmtflags_guard
    {
        fmtflags_guard(ios_base<char_type>& i) : m_io(i), m_saved(i.flags()) {}
        ~fmtflags_guard() { m_io.flags(m_saved); }
        fmtflags_guard(const fmtflags_guard&) = delete;
        fmtflags_guard& operator=(const fmtflags_guard&) = delete;
        fmtflags_guard(fmtflags_guard&&) = delete;
        fmtflags_guard& operator=(fmtflags_guard&&) = delete;
    private:
        ios_base<char_type>& m_io;
        ios_defs::fmtflags m_saved;
    };

    /**
     * @lang{ZH}
     * @brief 将浮点值格式化为字符类型序列并写入输出迭代器。
     *
     * 在 "C" locale 下通过 `snprintf` 生成 ASCII 表示（阶段 1），
     * 再用 `ctype::widen_seq` 扩宽为目标字符类型，并将 ASCII 小数点替换为
     * locale 专有字符（阶段 2），按需插入千位分隔符，最后应用对齐填充（阶段 3/4）。
     *
     * @tparam TIter 输出迭代器类型。
     * @tparam TValue 浮点类型。
     * @param s 输出迭代器，写入格式化结果。
     * @param io 提供格式标志、宽度和精度的流对象。
     * @param v 要格式化的浮点值。
     * @param mod `snprintf` 长度修饰符（`'L'` 表示 `long double`，`'\0'` 表示其他类型）。
     * @return 写入结束后的输出迭代器。
     * @throw stream_error 若 `snprintf` 转换失败或输出为空。
     * @endif
     *
     * @lang{EN}
     * @brief Formats a floating-point value as a character-type sequence and writes it to the output iterator.
     *
     * Generates an ASCII representation via `snprintf` under the "C" locale (stage 1),
     * widens it to the target character type via `ctype::widen_seq`, replaces the ASCII
     * decimal point with the locale-specific character (stage 2), inserts grouping
     * separators if needed, then applies alignment padding (stages 3/4).
     *
     * @tparam TIter The output iterator type.
     * @tparam TValue The floating-point type.
     * @param s Output iterator to receive the formatted result.
     * @param io Stream object providing format flags, width, and precision.
     * @param v The floating-point value to format.
     * @param mod The `snprintf` length modifier (`'L'` for `long double`, `'\0'` otherwise).
     * @return The output iterator after writing.
     * @throw stream_error If `snprintf` conversion fails or produces an empty result.
     * @endif
     */
    template <typename TIter, typename TValue>
    TIter insert_float(TIter s, ios_base<char_type>& io, TValue v, char mod) const
    {
        // precision() is now a bounded uint8_t (0-255); there is no negative /
        // out-of-range sentinel to normalise here.
        const std::uint8_t prec = io.precision();
        const int max_digits = std::numeric_limits<TValue>::digits10;

        const std::size_t w = io.width(0);

        // Build the printf conversion spec, then let the C library render the
        // value into a narrow buffer; everything after this is localisation.
        std::size_t len = 0;
        std::array<char, 16> fbuf{};
        format_float(io.flags(), fbuf.data(), mod);

        const ios_defs::fmtflags fltfield = io.flags() & ios_defs::floatfield;

        // First guess at the buffer. Outside `fixed`, three times the decimal
        // digit count leaves room for sign, point, exponent and slack; `fixed`
        // is the notation that can run long, so it gets the full integer part.
        std::size_t cs_size = static_cast<std::size_t>(max_digits) * 3 + 32;
        if (fltfield == ios_defs::fixed)
            cs_size = static_cast<std::size_t>(std::numeric_limits<TValue>::max_exponent10) + static_cast<std::size_t>(prec) + 32;

        // Cap initial allocation to a reasonable size (e.g., 2048) to avoid huge initial pressure.
        if (cs_size > 2048) cs_size = 2048;

        std::vector<char> vec_cs(cs_size);

        {
            clocale_wrapper inter_locale("C");
            clocale_user guard(inter_locale);

            auto do_snprintf = [&](char* buf, std::size_t size) {
                if (fltfield == (ios_defs::fixed | ios_defs::scientific))
                    return snprintf(buf, size, fbuf.data(), v);
                else
                    return snprintf(buf, size, fbuf.data(), static_cast<int>(prec), v);
            };

            // snprintf returns int. Trap negative (encoding error) before
            // promoting to size_t — otherwise -1 becomes SIZE_MAX and
            // bypasses every downstream bound check.
            int n = do_snprintf(vec_cs.data(), cs_size);
            if (n < 0)
                throw stream_error("numeric::put fail: floating-point conversion failed");
            len = static_cast<std::size_t>(n);

            // If buffer was too small, snprintf returns required length.
            if (len >= cs_size)
            {
                cs_size = len + 1;
                vec_cs.resize(cs_size);
                n = do_snprintf(vec_cs.data(), cs_size);
                if (n < 0)
                    throw stream_error("numeric::put fail: floating-point conversion failed");
                len = static_cast<std::size_t>(n);
            }
        }

        // len == 0 is also treated as failure: every well-formed numeric
        // print (including 0, "inf", "nan") emits at least one character,
        // and the downstream path assumes vec_ws(len) has at least one
        // element before dereferencing vec_ws.data().
        if (len == 0 || len >= cs_size)
            throw stream_error("numeric::put fail: floating-point conversion failed");

        const char* cs = vec_cs.data();

        // Widen into char_type, then apply the two things the C locale could
        // not know about: this facet's decimal point, and its grouping.
        // Not `ws`: that would hide the io manipulator, which C4459 reports under /W4.
        std::vector<CharT> vec_ws(len);
        CharT* wide = vec_ws.data();
        m_ctype->widen_seq(cs, cs + len, wide);

        const char* const p = std::find(cs, cs + len, '.');
        const bool has_point = p != cs + len;

        // Only a real number gets grouped -- "inf", "nan" and exponent-only forms
        // like 2e20 must come through untouched. A decimal point settles it
        // outright; failing that, text too short to be one of those words is a
        // number, and so is text whose second and third characters are digits.
        const auto is_digit = [](char c) { return c >= '0' && c <= '9'; };
        const bool numeric_text =
            has_point || len < 3u || (is_digit(cs[1]) && is_digit(cs[2]));
        const bool grouped = !m_grouping.empty() && numeric_text;

        if (has_point || grouped)
        {
            // The field is rebuilt: sign, integer part (grouped per LWG 282, the integer
            // part only), this facet's decimal point for printf's '.', then the rest.
            // Either punctuation may be several characters, so nothing is done in place.
            const std::size_t sign_len = (cs[0] == '-' || cs[0] == '+') ? 1u : 0u;
            const auto        int_end  = static_cast<std::size_t>(p - cs);
            std::vector<CharT> rebuilt((int_end - sign_len) * (1 + m_thousands_sep.size())
                                       + sign_len + m_decimal_point.size() + (len - int_end));
            CharT* out = std::copy_n(wide, sign_len, rebuilt.data());
            if (grouped)
                out = FacetHelper::add_grouping(out, std::basic_string_view<CharT>(m_thousands_sep),
                                                m_grouping, wide + sign_len, wide + int_end);
            else
                out = std::copy(wide + sign_len, wide + int_end, out);
            if (has_point)
            {
                out = std::ranges::copy(m_decimal_point, out).out;
                out = std::copy(wide + int_end + 1, wide + len, out);
            }
            len = static_cast<std::size_t>(out - rebuilt.data());
            vec_ws = std::move(rebuilt);
            wide = vec_ws.data();
        }

        // Pad.
        if (std::cmp_greater(w, len))
        {
            if (w - len > ios_defs::max_pad_count)
                throw stream_error("numeric put fail: fill count exceeds max_pad_count");

            std::vector<CharT> vec_ws3(w);
            CharT* ws3 = vec_ws3.data();
            bool startSign = (wide[0] == m_out.minus) || (wide[0] == m_out.plus);
            bool start0x = (wide[0] == m_out.lower[0]) && (len > 1u) &&
                           ((wide[1] == m_out.lower_x) || (wide[1] == m_out.upper_x));
            const ios_defs::fmtflags adjust = io.flags() & ios_defs::adjustfield;
            pad(io.fill(), w, adjust, io.flags() & ios_defs::basefield,
                ws3, wide, len, startSign, start0x);

            std::swap(vec_ws, vec_ws3);
            wide = vec_ws.data();
        }

        // Nothing is left to decide; hand the finished field to the caller.
        return std::copy(wide, wide + len, s);
    }

    /**
     * @lang{ZH}
     * @brief 将整数值格式化为字符类型序列并写入输出迭代器。
     *
     * 按基数（十进制/八进制/十六进制）将数字写入缓冲区（阶段 1），
     * 按需插入千位分组分隔符，然后前置基数前缀（`0`/`0x`/`0X`）或符号（`+`/`-`），
     * 最后应用对齐填充（阶段 3/4）。
     *
     * @tparam TIter 输出迭代器类型。
     * @tparam TValue 整数类型。
     * @param s 输出迭代器，写入格式化结果。
     * @param io 提供格式标志、宽度和填充字符的流对象。
     * @param v 要格式化的整数值。
     * @return 写入结束后的输出迭代器。
     * @endif
     *
     * @lang{EN}
     * @brief Formats an integer value as a character-type sequence and writes it to the output iterator.
     *
     * Converts digits by radix (decimal/octal/hexadecimal) into a buffer (stage 1),
     * inserts grouping separators as needed, prepends the base prefix (`0`/`0x`/`0X`)
     * or sign (`+`/`-`), then applies alignment padding (stages 3/4).
     *
     * @tparam TIter The output iterator type.
     * @tparam TValue The integer type.
     * @param s Output iterator to receive the formatted result.
     * @param io Stream object providing format flags, width, and fill character.
     * @param v The integer value to format.
     * @return The output iterator after writing.
     * @endif
     */
    template <typename TIter, typename TValue>
    TIter insert_int(TIter s, ios_base<char_type>& io, TValue v) const
    {
        using unsigned_type = std::make_unsigned_t<TValue>;

        const ios_defs::fmtflags flags = io.flags();
        const std::size_t w = io.width(0);

        const ios_defs::fmtflags basefield = flags & ios_defs::basefield;
        const bool dec = (basefield != ios_defs::oct && basefield != ios_defs::hex);

        auto u = static_cast<unsigned_type>(v);
        if constexpr (std::is_signed_v<TValue>)
        {
            if (dec && v < 0)
                u = unsigned_type(0) - u;   // not -u: MSVC warns (C4146) on unary minus of unsigned
        }

        // Even base two would need no more than one character per value bit. Two
        // fixed buffers therefore cover both raw and maximally grouped output while
        // keeping every ordinary integer conversion off the heap.
        constexpr std::size_t digit_capacity = std::numeric_limits<unsigned_type>::digits;
        std::array<char_type, digit_capacity> raw_digits{};
        char_type* const raw_end = raw_digits.data() + raw_digits.size();
        char_type* raw_begin = raw_end;

        if (dec)
        {
            do // NOLINT(cppcoreguidelines-avoid-do-while)
            {
                *--raw_begin = m_out.lower[u % 10];
                u /= 10;
            } while (u != 0);
        }
        else
        {
            const unsigned shift = (basefield == ios_defs::oct) ? 3u : 4u;
            const unsigned_type mask = (unsigned_type{1} << shift) - 1;
            const auto& alphabet = (basefield == ios_defs::hex && (flags & ios_defs::uppercase))
                ? m_out.upper : m_out.lower;
            do // NOLINT(cppcoreguidelines-avoid-do-while)
            {
                *--raw_begin = alphabet[static_cast<std::size_t>(u & mask)];
                u >>= shift;
            } while (u != 0);
        }

        const char_type* digits = raw_begin;
        auto digit_len = static_cast<std::size_t>(raw_end - raw_begin);

        // A separator of up to three characters (U+202F in UTF-8) is grouped on the stack;
        // a longer one, which only a user-derived configuration would give, on the heap.
        constexpr std::size_t inline_sep = 3;
        std::array<char_type, digit_capacity * (1 + inline_sep)> grouped_digits{};
        std::basic_string<char_type> grouped_heap;
        if (!m_grouping.empty())
        {
            char_type* buf = grouped_digits.data();
            if (m_thousands_sep.size() > inline_sep)
            {
                grouped_heap.resize(digit_len * (1 + m_thousands_sep.size()));
                buf = grouped_heap.data();
            }
            char_type* const grouped_end = FacetHelper::add_grouping(
                buf, std::basic_string_view<char_type>(m_thousands_sep), m_grouping, raw_begin, raw_end);
            digits = buf;
            digit_len = static_cast<std::size_t>(grouped_end - digits);
        }

        std::array<char_type, 2> prefix{};
        std::size_t prefix_len = 0;
        if (dec)
        {
            if constexpr (std::is_signed_v<TValue>)
            {
                if (v < 0)
                    prefix[prefix_len++] = m_out.minus;
                else if (flags & ios_defs::showpos)
                    prefix[prefix_len++] = m_out.plus;
            }
        }
        else if (static_cast<bool>(flags & ios_defs::showbase) && v)
        {
            prefix[prefix_len++] = m_out.lower[0];
            if (basefield == ios_defs::hex)
                prefix[prefix_len++] = (flags & ios_defs::uppercase) ? m_out.upper_x : m_out.lower_x;
        }

        const std::size_t len = prefix_len + digit_len;
        if (w <= len)
        {
            s = std::copy_n(prefix.data(), prefix_len, s);
            return std::copy_n(digits, digit_len, s);
        }

        const std::size_t pad_len = w - len;
        if (pad_len > ios_defs::max_pad_count)
            throw stream_error("numeric put fail: fill count exceeds max_pad_count");

        const bool start_sign = prefix_len == 1
            && (prefix[0] == m_out.minus || prefix[0] == m_out.plus);
        const bool start_0x = prefix_len == 2
            && prefix[0] == m_out.lower[0]
            && (prefix[1] == m_out.lower_x || prefix[1] == m_out.upper_x);
        const ios_defs::fmtflags adjust = flags & ios_defs::adjustfield;
        const bool trails_value = adjust == ios_defs::left;
        // Leading zeros would join the first group and break it, so a field that
        // carries a separator is not one a '0' fill may lead.
        const bool separated = digit_len != static_cast<std::size_t>(raw_end - raw_begin);
        const bool leads_digits = !trails_value && !separated
            && (adjust == ios_defs::internal || !(start_sign || start_0x));
        if (fill_alters_reading(io.fill(), basefield, leads_digits, trails_value,
                                prefix_len != 0 && prefix[0] == m_out.minus, false))
            throw stream_error("numeric put fail: fill would change the value the field reads as");

        if (trails_value)
        {
            s = std::copy_n(prefix.data(), prefix_len, s);
            s = std::copy_n(digits, digit_len, s);
            return std::fill_n(s, pad_len, io.fill());
        }

        if (adjust == ios_defs::internal && (start_sign || start_0x))
        {
            s = std::copy_n(prefix.data(), prefix_len, s);
            s = std::fill_n(s, pad_len, io.fill());
            return std::copy_n(digits, digit_len, s);
        }

        s = std::fill_n(s, pad_len, io.fill());
        s = std::copy_n(prefix.data(), prefix_len, s);
        return std::copy_n(digits, digit_len, s);
    }

    /**
     * @lang{ZH}
     * @brief 判断一段填充字符是否会改变该字段读到的数值，或使它无法被读回。
     *
     * @par 为什么需要这个判断
     * 格式化的产物是给人看的。`fill` 只应起补齐字段宽度的作用，不应改变这段文本读起来
     * 是几。`setfill('9') << setw(6) << 42` 写出 `"999942"`，读者读到的是 999942 而不是
     * 42——这段文本本身就已经错了。判据的第一层因此是"人读到的数是否还是原来那个数"。
     * 第二层是读回：本库的提取会认同一个 `fill`（见 `skip_fill`），因此凡是这里放行的
     * 字段，用相同的 locale、flags 与 `fill` 都能读回原值；读不回的组合也在这里拒绝。
     * 命中即由调用方抛出 `stream_error`。
     *
     * @par 判据
     * 危险与否既取决于是哪个字符，也取决于它落在哪里：
     * - **digit**：仅当它是 `'0'` 且紧贴数字之前时安全（前导零按约定不改变读数）；
     *   字段含千位分隔符时也不安全，因为前导零会并入第一组，`"000012,345"` 是不合法的分组。
     *   其余数字在任何位置都危险；`'0'` 落在数值之后（`"42000000"` 读作 42000000）
     *   或落在符号 / 进制前缀之前（`"00000-42"` 读不成任何数）同样危险。
     *   **"是不是 digit"随 `basefield` 变**：十六进制下 `'a'`–`'f'` 与 `'A'`–`'F'` 也是数字，
     *   `setfill('f') << hex << setw(8) << 0xab` 写出的 `"ffffffab"` 读作 4294967211。
     *   两种大小写都要查，因为提取侧接受混合大小写，`uppercase` 是哪个值都挡不住另一半。
     *   其余进制仍是 `'0'`–`'9'`：八进制下 `'8'`/`'9'` 虽然不是合法八进制数字，人读起来
     *   仍是数字（`"88888842"` 读作八千多万），故照样算。
     * - **小数点**：向右与数字结合，故仅当位于数值之后时安全（`"42......"` 仍读作 42）；
     *   落在前面会被读进数值里（`"......42"` 读作 0.42）。
     * - **`'+'` / `'-'`**：落在数值之前时会被读成该数值的符号，故仅当它与数值本身的
     *   符号一致时才安全：`"++++42"` 读作 +42（正确），`"----42"` 读作 −42（而值是
     *   +42，错误）；对负值则正好相反。位于数值之后一律安全（`"42----"` 仍读作 42）。
     * - **数值之后还会被解析接下去的字符**：人读不错，但提取会把它当成数值的延续而失败，
     *   故仅在数值之后拒绝——启用分组时的千位分隔符（`"42,,,,"` 是不合法的分组）、
     *   浮点的 `'e'`/`'E'`（`"4.5eeeee"` 是不完整的指数）、`hex` 整数的 `'x'`/`'X'`
     *   （`"0xxxxx"` 是没有数字的 `0x` 前缀）。
     * - **其余字符**一律安全：
     *   - 数值之前的千位分隔符：它必须左右都有数字才成立，而填充段靠数字的那一侧之外只
     *     可能是符号、进制前缀或字段边界，故它无法与数值结合，提取时作为填充跳过。
     *   - 数值之前的 `'x'`/`'X'`/`'e'`/`'E'`：它们需要其后跟数字才有意义，而"填充段后面
     *     跟数字"这一位置上任何digit填充都已被拒绝。
     * @endif
     *
     * @lang{EN}
     * @brief Decides whether a run of fill characters changes the number the field reads
     * as, or keeps it from being read back.
     *
     * @par Why this test exists
     * Formatted output is meant to be read by people. `fill` is only supposed to pad a
     * field to its width, never to change what number the text says.
     * `setfill('9') << setw(6) << 42` writes `"999942"`, which a reader reads as 999942
     * rather than 42 — that text is already wrong. The first layer of the test is
     * therefore "does a human still read the same number". The second is reading back:
     * this library's extraction honours the same `fill` (see `skip_fill`), so every field
     * let through here reads back as the original value under the same locale, flags and
     * `fill`, and a combination that would not is refused here too. The caller throws
     * `stream_error` on a hit.
     *
     * @par The criterion
     * Danger depends both on which character it is and on where it lands:
     * - **A digit**: safe only when it is `'0'` sitting immediately before the digits
     *   (leading zeros conventionally do not change the reading), and not even then when the
     *   field carries a thousands separator, since the zeros join the first group and
     *   `"000012,345"` is malformed grouping. Every other digit is
     *   dangerous everywhere; `'0'` is equally dangerous after the value
     *   (`"42000000"` reads as 42000000) or before a sign or base prefix
     *   (`"00000-42"` reads as no number at all).
     *   **What counts as a digit follows `basefield`**: in hex `'a'`–`'f'` and `'A'`–`'F'`
     *   are digits too, so `setfill('f') << hex << setw(8) << 0xab` would write
     *   `"ffffffab"`, which reads as 4294967211. Both cases are checked, because the
     *   extractor accepts mixed-case hex and so neither setting of `uppercase` rules the
     *   other half out. Every other base keeps `'0'`–`'9'`: `'8'` and `'9'` are not valid
     *   octal digits but still read as digits to a person (`"88888842"` reads as a number in
     *   the tens of millions), so they count under `oct` too.
     * - **The decimal point**: it binds rightwards to digits, so it is safe only after
     *   the value (`"42......"` still reads as 42); in front it is read into the value
     *   (`"......42"` reads as 0.42).
     * - **`'+'` / `'-'`**: in front of the value they are read as that value's sign, so
     *   they are safe only when they agree with the sign the value actually has:
     *   `"++++42"` reads as +42 (right), while `"----42"` reads as −42 although the
     *   value is +42 (wrong); for a negative value it is the other way round. After the
     *   value they are always safe (`"42----"` still reads as 42).
     * - **What the parser would carry on with after the value**: a person reads it right,
     *   but extraction takes it as a continuation of the number and fails, so it is
     *   refused after the value only — the thousands separator when grouping is on
     *   (`"42,,,,"` is malformed grouping), `'e'`/`'E'` for a floating-point value
     *   (`"4.5eeeee"` is an unfinished exponent), and `'x'`/`'X'` for a `hex` integer
     *   (`"0xxxxx"` is an `0x` prefix with no digits).
     * - **Everything else** is safe:
     *   - The thousands separator in front of the value needs digits on both sides, and
     *     on the far side of a fill run there can only be a sign, a base prefix or the
     *     field edge, so it cannot bind to the value; extraction skips it as fill.
     *   - `'x'`/`'X'`/`'e'`/`'E'` in front of the value are only meaningful with digits
     *     after them, and in the one position where digits do follow the run, any digit
     *     fill is already rejected.
     * @endif
     *
     * @param fill
     * @lang{ZH} 待判断的填充字符。 @endif
     * @lang{EN} The fill character to test. @endif
     *
     * @param basefield
     * @lang{ZH} 该数值写出时所用的进制，即 `flags() & basefield`。决定哪些字形算数字：
     * `hex` 为 16 个，其余一律 10 个。判据问的是"人读起来像不像数字"，不是"该进制收不收
     * 这个字符"，所以八进制下 `'8'`/`'9'` 照样算——`"88888842"` 会被读成八千多万。 @endif
     * @lang{EN} The base the value was written in, i.e. `flags() & basefield`. It decides
     * which glyphs count as digits: 16 under `hex`, 10 otherwise. The test asks whether a
     * character *looks* like a digit to a reader, not whether the base would accept it, so
     * `'8'` and `'9'` still count under `oct` -- `"88888842"` reads as a number in the
     * tens of millions. @endif
     *
     * @param leads_digits
     * @lang{ZH} 该段填充是否紧贴数字之前，中间不隔符号或进制前缀；字段含千位分隔符时
     * 调用方传 `false`，使 `'0'` 也被拒绝。 @endif
     * @lang{EN} Whether the run sits immediately before the digits, with no sign or
     * base prefix in between; callers pass `false` when the field carries a thousands
     * separator, so that `'0'` is refused too. @endif
     *
     * @param trails_value
     * @lang{ZH} 该段填充是否位于数值之后。与 `leads_digits` 互斥；两者皆为 `false`
     * 表示填充位于整个字段之前、与数字之间还隔着符号或进制前缀。 @endif
     * @lang{EN} Whether the run sits after the value. Mutually exclusive with
     * `leads_digits`; both `false` means the run is before the whole field, with a sign
     * or base prefix between it and the digits. @endif
     *
     * @param negative
     * @lang{ZH} 被格式化的数值本身是否为负。仅用于判断符号填充是否与它一致。 @endif
     * @lang{EN} Whether the value being formatted is itself negative. Used only to tell
     * whether a sign-shaped fill agrees with it. @endif
     *
     * @param floating
     * @lang{ZH} 该数值是否为浮点。决定数值之后的 `'e'`/`'E'` 与 `'x'`/`'X'` 哪一对会被
     * 解析接下去。 @endif
     * @lang{EN} Whether the value is floating-point. It decides which of `'e'`/`'E'` and
     * `'x'`/`'X'` the parser would carry on with after the value. @endif
     *
     * @return
     * @lang{ZH} 若这段填充会改变读到的数值、或使字段读不回则返回 `true`。 @endif
     * @lang{EN} `true` if the run changes the number the field reads as, or keeps it from
     * being read back. @endif
     */
    [[nodiscard]] bool fill_alters_reading(char_type fill, ios_defs::fmtflags basefield,
                                           bool leads_digits, bool trails_value,
                                           bool negative, bool floating) const
    {
        const int radix = basefield == ios_defs::hex ? 16 : 10;
        if (is_digit_glyph(fill, radix))
            return !(fill == m_out.lower[0] && leads_digits);

        // Past the value only what the parser would take as a continuation matters.
        // A fill is one character, so it is held against the first of each punctuation.
        if (trails_value)
            return (!m_grouping.empty() && fill == m_thousands_sep.front())
                || (floating ? (fill == m_in.lower_e || fill == m_in.upper_e)
                             : (radix == 16 && (fill == m_in.lower_x || fill == m_in.upper_x)));

        if (fill == m_decimal_point.front())
            return true;
        if (fill == m_out.minus)
            return !negative;
        if (fill == m_out.plus)
            return negative;
        return false;
    }

    /**
     * @lang{ZH}
     * @brief 对格式化缓冲区应用宽度填充，委托给 `pad_impl`。同时将 `len` 更新为填充后的总宽度。
     *
     * @param fill 填充字符。
     * @param w 目标字段宽度。
     * @param adjust 对齐标志（left/right/internal）。
     * @param basefield 数值写出时所用的进制（`flags() & basefield`），转交
     *        `fill_alters_reading` 用于判断哪些字形算数字。
     * @param new_buf 输出缓冲区，容量不小于 `w`。
     * @param cs 原始格式化内容的起始指针。
     * @param len 原始内容的字符数；函数返回后更新为 `w`。
     * @param startSign 原始内容是否以符号字符（`+`/`-`）开头。
     * @param start0x 原始内容是否以 `0x`/`0X` 开头。
     * @endif
     *
     * @lang{EN}
     * @brief Applies width padding to the formatted buffer; delegates to `pad_impl`. Updates `len` to the padded total width.
     *
     * @param fill The fill character.
     * @param w The target field width.
     * @param adjust The alignment flag (left/right/internal).
     * @param basefield The base the value was written in (`flags() & basefield`), handed to
     *        `fill_alters_reading` to decide which glyphs count as digits.
     * @param new_buf Output buffer with capacity of at least `w`.
     * @param cs Pointer to the start of the original formatted content.
     * @param len Number of characters in the original content; updated to `w` on return.
     * @param startSign Whether the original content begins with a sign character (`+`/`-`).
     * @param start0x Whether the original content begins with `0x`/`0X`.
     *
     * @throw stream_error If `fill` would change the number the padded field reads as;
     * see `fill_alters_reading`.
     * @endif
     */
    void pad(char_type fill, std::size_t w, ios_defs::fmtflags adjust, // NOLINT(bugprone-easily-swappable-parameters)
             ios_defs::fmtflags basefield,
             char_type* new_buf, const char_type* cs, std::size_t& len,
             bool startSign, bool start0x) const
    {
      // Fill is about to be written, so this is where it gets vetted: a fill character
      // that would change the number this field reads as is rejected outright. Where
      // the run lands decides what is safe, and `pad_impl` below fixes that: `left`
      // appends it after the value; `internal`, and `right` on content that starts with
      // a digit, put it directly in front of the digits; `right` on content that starts
      // with a sign or `0x` leaves that prefix between the fill and the digits.
      // The check belongs here rather than at the top of the insert functions because
      // `fill` is sticky stream state: a stream carrying setfill('1') must keep working
      // for every output whose width leaves nothing to pad.
      const bool trails_value = (adjust == ios_defs::left);
      // Leading zeros would join the first group and break it, so a field that
      // carries a separator is not one a '0' fill may lead.
      const bool separated = !m_grouping.empty()
          && std::basic_string_view<char_type>(cs, len).find(m_thousands_sep)
                 != std::basic_string_view<char_type>::npos;
      const bool leads_digits = !trails_value && !separated
          && (adjust == ios_defs::internal || !(startSign || start0x));
      if (fill_alters_reading(fill, basefield, leads_digits, trails_value,
                              cs[0] == m_out.minus, true))
          throw stream_error("numeric put fail: fill would change the value the field reads as");

      // The field is short of `w`, so the fill run gets placed.
      pad_impl(adjust, fill, new_buf, cs, w, len, startSign, start0x);
      len = w;
    }

    /**
     * @lang{ZH}
     * @brief 按对齐方式将原始内容与填充字符合并到新缓冲区中。
     *
     * - 左对齐：内容在前，填充在后。
     * - 右对齐：填充在前，内容在后。
     * - 内部对齐：若内容以符号字符开头则将其保留在最前，若以 `0x`/`0X` 开头则保留两字符，
     *   之后插入填充，最后是剩余内容。
     *
     * @param adjust 对齐标志。
     * @param fill 填充字符。
     * @param news 输出缓冲区起始指针。
     * @param olds 原始内容起始指针。
     * @param newlen 填充后的总字符数（即字段宽度）。
     * @param oldlen 原始内容的字符数。
     * @param startSign 原始内容是否以符号字符开头。
     * @param start0x 原始内容是否以 `0x`/`0X` 开头。
     * @endif
     *
     * @lang{EN}
     * @brief Merges the original content and fill characters into a new buffer according to the alignment.
     *
     * - Left-align: content first, fill last.
     * - Right-align: fill first, content last.
     * - Internal: if the content begins with a sign character it is placed first; if it
     *   begins with `0x`/`0X` those two characters are placed first; then fill is inserted,
     *   followed by the remaining content.
     *
     * @param adjust The alignment flag.
     * @param fill The fill character.
     * @param news Pointer to the start of the output buffer.
     * @param olds Pointer to the start of the original content.
     * @param newlen Total character count after padding (i.e., the field width).
     * @param oldlen Character count of the original content.
     * @param startSign Whether the original content begins with a sign character.
     * @param start0x Whether the original content begins with `0x`/`0X`.
     * @endif
     */
    void pad_impl(ios_defs::fmtflags adjust, char_type fill,
                   char_type* news, const char_type* olds,
                   std::size_t newlen, std::size_t oldlen,
                   bool startSign, bool start0x) const
    {

        const std::size_t plen = newlen - oldlen;

        if (adjust == ios_defs::left)
        {
            // Fill trails the value.
            std::copy_n(olds, oldlen, news);
            std::fill_n(news + oldlen, plen, fill);
            return;
        }

        // Every other adjustment puts the fill ahead of the digits, and the two
        // that remain differ only in what gets held back at the left edge:
        // `internal` pins whatever announces the number -- a sign, or a `0x` /
        // `0X` base marker -- and lets the fill slot in behind it, while `right`
        // pins nothing at all. A pinned run of length zero makes that one case,
        // so both are served by a single three-step write.
        std::size_t pinned = 0;
        if (adjust == ios_defs::internal)
        {
            // At most two characters, so they go across by hand: handing a
            // length of 0-2 to a range algorithm costs a memmove call that
            // dwarfs the copy itself, and `right` would pay it for nothing.
            if (startSign)
            {
                news[0] = olds[0];
                pinned = 1;
            }
            else if (start0x)
            {
                news[0] = olds[0];
                news[1] = olds[1];
                pinned = 2;
            }
        }

        std::fill_n(news + pinned, plen, fill);
        std::copy_n(olds + pinned, oldlen - pinned, news + pinned + plen);
    }

    /**
     * @lang{ZH}
     * @brief 根据 `ios_base` 格式标志构造 `snprintf` 用的格式字符串，写入 `fptr`。
     *
     * 按照 C++ 标准 [22.2.2.2.2] 表 58/60 的规则，将 `showpos`、`showpoint`、
     * `floatfield` 和 `uppercase` 等标志翻译为对应的 `printf` 格式说明符。
     *
     * @param flags 当前流的格式标志。
     * @param fptr 写入格式字符串的字符缓冲区，调用者保证容量足够（至少 16 字节）。
     * @param mod 长度修饰符（`'L'` 或 `'\0'`）。
     * @endif
     *
     * @lang{EN}
     * @brief Builds the `snprintf` format string from the `ios_base` format flags, writing to `fptr`.
     *
     * Translates `showpos`, `showpoint`, `floatfield`, and `uppercase` flags into the
     * corresponding `printf` format specifiers following C++ standard [22.2.2.2.2] tables 58/60.
     *
     * @param flags The current stream format flags.
     * @param fptr Character buffer to receive the format string; the caller guarantees sufficient capacity (at least 16 bytes).
     * @param mod The length modifier (`'L'` or `'\0'`).
     * @endif
     */
    void format_float(ios_defs::fmtflags flags, char* fptr, char mod) const noexcept
    {
        // The notation picks the conversion letter, and with it the one thing
        // that is not a free choice: hexfloat carries no explicit precision,
        // because `%a` without one prints the value exactly (glibc and macOS
        // with as few hex digits as it needs, the UCRT with all 13 a double
        // has) and pinning a precision on it would round the result away.
        // Every other notation takes its precision as a `*` argument, which is
        // what LWG 231 asked for -- unconditionally, rather than only under
        // `fixed` or a non-zero precision as an earlier reading had it.
        const ios_defs::fmtflags notation = flags & ios_defs::floatfield;
        const bool hexfloat = (notation == (ios_defs::fixed | ios_defs::scientific));

        char conv = 'g';
        if (notation == ios_defs::fixed)           conv = 'f';
        else if (notation == ios_defs::scientific) conv = 'e';
        else if (hexfloat)                         conv = 'a';

        // `f` has no upper-case spelling; the other three do, and they sit a
        // fixed case-distance apart in ASCII.
        if (conv != 'f' && (flags & ios_defs::uppercase))
            conv = static_cast<char>(conv - ('a' - 'A'));

        // Assemble in the order printf's own grammar fixes: introducer, flags,
        // precision, length modifier, conversion.
        *fptr++ = '%';
        if (flags & ios_defs::showpos)   *fptr++ = '+';
        if (flags & ios_defs::showpoint) *fptr++ = '#';
        if (!hexfloat)                 { *fptr++ = '.'; *fptr++ = '*'; }
        if (mod)                         *fptr++ = mod;
        *fptr++ = conv;
        *fptr   = '\0';
    }

    /**
     * @lang{ZH}
     * @brief 判断某个字符在本 locale 中是否担任标点角色（千位分隔符或小数点）。
     *
     * 两个提取器都要在多处问同一个问题：符号位、前导零扫描、数字累加循环、指数符号。
     * locale 完全可以指派一个同时也是符号或数字字形的字符来当分隔符或小数点；一旦如此，
     * **标点身份优先**。把判断收在一处，四个调用点就不会各自跑偏。
     *
     * `m_grouping` 为空时不启用分组，此时 `m_thousands_sep` 无意义，故只检查小数点。
     * 标点可以是多个字符，这里比的是它的第一个字符：问的是"这里会不会开始一个标点"。
     * @endif
     *
     * @lang{EN}
     * @brief Tests whether a character serves a punctuation role in this locale --
     * thousands separator or decimal point.
     *
     * Both extractors ask this in several places: at the sign, during the
     * leading-zero scan, inside the digit loop, and at the exponent sign. A locale
     * is free to nominate a character that also spells a sign or a digit, and where
     * it does, **the punctuation role is the one that counts**. Keeping the test in
     * one place stops the four call sites from drifting apart.
     *
     * An empty `m_grouping` means grouping is off, which makes `m_thousands_sep`
     * meaningless, so only the decimal point is considered. Punctuation may be several
     * characters long, and this compares its first: the question is whether one could
     * start here.
     * @endif
     *
     * @param ch
     * @lang{ZH} 待判断的字符。 @endif
     * @lang{EN} The character to test. @endif
     *
     * @return
     * @lang{ZH} 若 `ch` 是生效的千位分隔符或小数点则为 `true`。 @endif
     * @lang{EN} `true` if `ch` is the active thousands separator or the decimal point. @endif
     */
    [[nodiscard]] bool is_punct(char_type ch) const noexcept
    {
        return (!m_grouping.empty() && ch == m_thousands_sep.front()) || ch == m_decimal_point.front();
    }

    /**
     * @lang{ZH}
     * @brief 判断 `ch` 在给定进制下是否算数字字形。
     *
     * `radix` 为 16 时 `'a'`–`'f'` 与 `'A'`–`'F'` 都算，其余进制只算 `'0'`–`'9'`。
     * @endif
     *
     * @lang{EN}
     * @brief Whether `ch` counts as a digit glyph in the given base.
     *
     * With `radix` 16 both `'a'`–`'f'` and `'A'`–`'F'` count; every other base counts
     * `'0'`–`'9'` only.
     * @endif
     *
     * @param ch
     * @lang{ZH} 待判断的字符。 @endif
     * @lang{EN} The character to test. @endif
     *
     * @param radix
     * @lang{ZH} 进制，10 或 16。 @endif
     * @lang{EN} The base, 10 or 16. @endif
     *
     * @return
     * @lang{ZH} 若 `ch` 是该进制的数字字形则为 `true`。 @endif
     * @lang{EN} `true` if `ch` is a digit glyph of that base. @endif
     */
    [[nodiscard]] bool is_digit_glyph(char_type ch, int radix) const noexcept
    {
        const char_type* const lower = m_out.lower.data();
        const char_type* const upper = m_out.upper.data();
        return std::find(lower, lower + radix, ch) != lower + radix
            || std::find(upper, upper + radix, ch) != upper + radix;
    }

    /**
     * @lang{ZH}
     * @brief 跳过一段填充字符，使写出侧补齐的字段能被读回。
     *
     * 写出侧把填充放在三处：字段最前（`right`）、符号或 `0x` 之后（`internal`）、数值之后
     * （`left`）。提取在前两处调用本函数；数值之后的填充不吞，它属于流，由下一次提取在
     * 字段最前跳过——与 `get_money` 一致。
     *
     * 数字（按 `radix`）与小数点永不当作填充：它们原样作为数值读入。这是对的，因为写出侧
     * 只放行紧贴数字之前的 `'0'`，而前导零读回的就是原值；若跳过它，`fill` 为 `'0'` 时
     * 未补齐的 `"0"` 会被吞成一个空字段。
     * @endif
     *
     * @lang{EN}
     * @brief Skips a run of fill characters, so that a field padded on the writing side
     *        reads back.
     *
     * The writing side places fill in three spots: in front of the field (`right`), after
     * a sign or `0x` (`internal`), and after the value (`left`). Extraction calls this in the
     * first two. Fill after the value is not consumed: it belongs to the stream, and the
     * next extraction skips it in front of its own field — as `get_money` does.
     *
     * A digit (per `radix`) or the decimal point is never taken as fill: it is read into the
     * value as it stands. That is right because the writing side lets only a `'0'` sit
     * directly in front of the digits, and leading zeros read back as the original value;
     * skipping it would swallow an unpadded `"0"` whole when `fill` is `'0'`.
     * @endif
     *
     * @tparam TIter
     * @lang{ZH} 输入迭代器类型。 @endif
     * @lang{EN} The input iterator type. @endif
     *
     * @tparam TSent
     * @lang{ZH} 哨兵类型。 @endif
     * @lang{EN} The sentinel type. @endif
     *
     * @param beg
     * @lang{ZH} 当前读取位置，跳过的字符从这里消耗。 @endif
     * @lang{EN} The current read position; skipped characters are consumed from it. @endif
     *
     * @param end
     * @lang{ZH} 输入范围的结束哨兵。 @endif
     * @lang{EN} End sentinel of the input range. @endif
     *
     * @param fill
     * @lang{ZH} 流的填充字符。 @endif
     * @lang{EN} The stream's fill character. @endif
     *
     * @param radix
     * @lang{ZH} 当前已知的进制，决定哪些字形算数字。 @endif
     * @lang{EN} The base known so far, which decides what glyphs count as digits. @endif
     *
     * @return
     * @lang{ZH} 跳过的字符数。 @endif
     * @lang{EN} How many characters were skipped. @endif
     */
    template <typename TIter, std::sentinel_for<TIter> TSent>
    std::size_t skip_fill(TIter& beg, TSent end, char_type fill, int radix) const
    {
        if (is_digit_glyph(fill, radix) || fill == m_decimal_point.front())
            return 0;

        std::size_t n = 0;
        for (; beg != end && *beg == fill; ++beg)
            ++n;
        return n;
    }

    /**
     * @lang{ZH}
     * @brief 从字符流中提取整数字段并解析为 `TValue`。
     *
     * 自动检测基数前缀（`0x`/`0X` 表示十六进制，`0` 表示八进制），
     * 在 `basefield == 0` 时依据输入内容动态确定基数。
     * 字段最前、符号之后与 `0x` 之后的流填充字符按 `skip_fill` 跳过。
     * 在提取过程中同步累计分组信息，提取完成后调用 `FacetHelper::verify_grouping`
     * 校验是否符合 locale 的分组规则。
     * 溢出时按 LWG 23 将结果设为 `numeric_limits` 的极值并返回失败；
     * 溢出信号优先于分组校验失败，以避免将结构合法但数值越界的输入误归类为格式错误。
     *
     * @tparam TIter 输入迭代器类型。
     * @tparam TSent 哨兵类型。
     * @tparam TValue 目标整数类型。
     * @param beg 输入范围的起始迭代器。
     * @param end 输入范围的结束哨兵。
     * @param io 提供格式标志与填充字符的流对象。
     * @param v 解析成功后写入结果的整数引用。
     * @return `{成功标志, 消费后迭代器}` 的 `pair`。
     * @endif
     *
     * @lang{EN}
     * @brief Extracts an integer field from the character stream and parses it into `TValue`.
     *
     * Automatically detects base prefixes (`0x`/`0X` for hexadecimal, `0` for octal),
     * and determines the base dynamically from the input when `basefield == 0`.
     * The stream's fill character is skipped in front of the field, after a sign and
     * after `0x`, as `skip_fill` describes.
     * Grouping information is accumulated during extraction and validated by
     * `FacetHelper::verify_grouping` after extraction. On overflow, the result is clamped
     * to the `numeric_limits` extreme value and failure is returned per LWG 23; the overflow
     * signal takes priority over grouping-check failure to avoid misclassifying
     * structurally valid but out-of-range input as a format error.
     *
     * @tparam TIter The input iterator type.
     * @tparam TSent The sentinel type.
     * @tparam TValue The target integer type.
     * @param beg Start iterator of the input range.
     * @param end End sentinel of the input range.
     * @param io Stream object providing format flags and the fill character.
     * @param v Reference to the integer variable to receive the parsed result.
     * @return A `pair` of `{success flag, iterator after consumed input}`.
     * @endif
     */
    template <typename TIter, std::sentinel_for<TIter> TSent, typename TValue>
    std::pair<bool, TIter> extract_int(TIter beg, TSent end, ios_base<char_type>& io, TValue& v) const
    {
        using unsigned_type = std::make_unsigned_t<TValue>;

        const ios_defs::fmtflags requested_base = io.flags() & ios_defs::basefield;
        const bool infer_base = requested_base == 0;
        int radix = requested_base == ios_defs::hex ? 16
                  : requested_base == ios_defs::oct ? 8
                  : 10;

        // Fill in front of the field is `right` padding. A sign-shaped fill got past the
        // writer only by agreeing with the value, so a run of it is the sign.
        const char_type fill = io.fill();
        const bool sign_fill = (fill == m_in.minus || fill == m_in.plus) && !is_punct(fill);
        bool negative = false;
        if (skip_fill(beg, end, fill, radix) != 0 && sign_fill)
            negative = fill == m_in.minus;
        else if (beg != end)
        {
            const char_type first = *beg;
            const bool has_sign = first == m_in.minus
                               || first == m_in.plus;
            if (has_sign && !is_punct(first))
            {
                negative = first == m_in.minus;
                ++beg;
                skip_fill(beg, end, fill, radix);   // `internal` padding
            }
        }

        // Consume one possible prefix zero up front. Any further zero is handled
        // by the ordinary digit loop, which keeps prefix handling independent of
        // the length of the field and avoids a second digit-scanning phase.
        bool has_digit = false;
        int digits_in_group = 0;
        if (beg != end && *beg == m_in.digits[0] && !is_punct(*beg))
        {
            has_digit = true;
            digits_in_group = 1;
            ++beg;

            if (infer_base)
                radix = 8;
            if (radix == 8)
                digits_in_group = 0;

            if (beg != end && !is_punct(*beg)
                && (*beg == m_in.lower_x || *beg == m_in.upper_x)
                && (infer_base || radix == 16))
            {
                radix = 16;
                has_digit = false;
                digits_in_group = 0;
                ++beg;
                skip_fill(beg, end, fill, radix);   // `internal` padding
            }
        }

        const unsigned_type magnitude_limit =
            negative && std::is_signed_v<TValue>
                // not -static_cast<...>: MSVC warns (C4146) on unary minus of unsigned
                ? unsigned_type(0) - static_cast<unsigned_type>((std::numeric_limits<TValue>::min)())
                : static_cast<unsigned_type>((std::numeric_limits<TValue>::max)());
        const auto radix_value = static_cast<unsigned_type>(radix);
        const unsigned_type cutoff = magnitude_limit / radix_value;
        const unsigned_type last_digit_limit = magnitude_limit % radix_value;

        unsigned_type magnitude = 0;
        bool out_of_range = false;
        bool invalid_grouping = false;
        std::vector<uint8_t> group_widths;
        if (!m_grouping.empty())
            group_widths.reserve(32);

        const char_type* const digit_atoms = m_in.digits.data();
        const char_type* const primary_end = digit_atoms + radix;
        const char_type* const uppercase_hex = digit_atoms + s_upper_hex;

        // The separator takes part only while grouping is on.
        const std::basic_string_view<char_type> sep =
            m_grouping.empty() ? std::basic_string_view<char_type>() : m_thousands_sep;

        while (beg != end)
        {
            // Locale punctuation takes precedence even if widening happened to
            // give it the same representation as a sign or digit. A decimal point
            // ends the integer and stays in the input (see take_punct).
            const FacetHelper::punct_kind punct =
                FacetHelper::take_punct(beg, end, sep, std::basic_string_view<char_type>(m_decimal_point), false);
            if (punct == FacetHelper::punct_kind::point || punct == FacetHelper::punct_kind::torn)
                break;
            if (punct == FacetHelper::punct_kind::separator)
            {
                if (digits_in_group == 0
                    || std::cmp_greater(digits_in_group,
                                        (std::numeric_limits<uint8_t>::max)()))
                {
                    // The separator that broke the grouping stays in the input.
                    FacetHelper::step_back(beg, sep, sep.size());
                    invalid_grouping = true;
                    break;
                }

                group_widths.push_back(static_cast<uint8_t>(digits_in_group));
                digits_in_group = 0;
                continue;
            }
            if (beg == end)
                break;

            const char_type current = *beg;
            int digit = -1;
            const char_type* match = std::find(digit_atoms, primary_end, current);
            if (match != primary_end)
                digit = static_cast<int>(match - digit_atoms);
            else if (radix == 16)
            {
                const char_type* upper = std::find(uppercase_hex,
                                                   uppercase_hex + 6, current);
                if (upper != uppercase_hex + 6)
                    digit = static_cast<int>(upper - uppercase_hex) + 10;
            }
            if (digit < 0)
                break;

            has_digit = true;
            if (!out_of_range)
            {
                const auto next = static_cast<unsigned_type>(digit);
                if (magnitude > cutoff)
                    out_of_range = true;
                else if (magnitude == cutoff && next > last_digit_limit)
                {
                    // Preserve the established counter semantics: when the
                    // previous magnitude is exactly at the cutoff, this digit
                    // is counted before the group width freezes.
                    out_of_range = true;
                    ++digits_in_group;
                }
                else
                {
                    magnitude = magnitude * radix_value + next;
                    ++digits_in_group;
                }
            }
            ++beg;
        }

        bool success = true;
        if (!group_widths.empty())
        {
            if (std::cmp_greater(digits_in_group,
                                 (std::numeric_limits<uint8_t>::max)()))
                invalid_grouping = true;
            else
            {
                group_widths.push_back(static_cast<uint8_t>(digits_in_group));
                success = FacetHelper::verify_grouping(m_grouping, group_widths);
            }
        }

        // LWG 23 (Num_get overflow result): when the field overflows, v must be
        // set to numeric_limits::max() / min() with failbit.
        //
        // `out_of_range` is tested BEFORE `invalid_grouping` by design. Once the
        // digit loop sets `out_of_range`, ++digits_in_group is skipped for every
        // later digit, so the counter freezes. A subsequent, otherwise
        // well-formed thousands_sep then fails the grouping check and sets
        // `invalid_grouping` -- but that is a side effect of the overflow
        // short-circuit, not an independent structural error in the input.
        //
        // Letting `invalid_grouping` win in that overlap would map a
        // structurally valid, numerically out-of-range field (say
        // "12,345,678,901,234,567" read into uint32_t under grouping "\3") to
        // v = 0 instead of v = max, contradicting LWG 23. We diverge from
        // libstdc++'s ordering here -- it has the same latent issue -- to keep
        // the overflow signal dominant whenever it fires.
        if (out_of_range)
        {
            v = negative && std::is_signed_v<TValue>
                    ? (std::numeric_limits<TValue>::min)()
                    : (std::numeric_limits<TValue>::max)();
            success = false;
        }
        else if (!has_digit || invalid_grouping)
        {
            v = 0;
            success = false;
        }
        else
            // Negated in unsigned_type: -INT_MIN would overflow int, and MSVC warns (C4146) on -magnitude.
            v = negative ? unsigned_type(0) - magnitude : magnitude;

        return {success, beg};
    }

    /**
     * @lang{ZH}
     * @brief 从字符流中提取浮点数字段，将其规范化为 "C" locale 的 ASCII 字符串。
     *
     * 依次识别符号、前导零、整数部分（含千位分隔符和分组校验）、小数点、
     * 小数部分以及科学计数法指数（含指数符号）。
     * 所有识别到的字符都被转换为对应的 ASCII 字符并追加到 `xtrc`，
     * 以便随后由 `convert_to_v` 在 "C" locale 下调用 `strtof`/`strtod`/`strtold` 解析。
     * 符号前后的流填充字符按 `skip_fill` 跳过。
     *
     * @tparam TIter 输入迭代器类型。
     * @tparam TSent 哨兵类型。
     * @param beg 输入范围的起始迭代器。
     * @param end 输入范围的结束哨兵。
     * @param io 提供填充字符的流对象。
     * @param xtrc 接收规范化 ASCII 字符串的输出字符串；调用前应已预留容量。
     * @return `{成功标志, 消费后迭代器}` 的 `pair`。
     * @endif
     *
     * @lang{EN}
     * @brief Extracts a floating-point field from the character stream and normalizes it into a "C"-locale ASCII string.
     *
     * Recognizes, in order: sign, leading zeros, integer part (including grouping
     * separators and grouping validation), decimal point, fractional digits, and
     * scientific-notation exponent (including exponent sign). All recognized characters
     * are translated to their ASCII equivalents and appended to `xtrc`, ready for
     * `strtof`/`strtod`/`strtold` under the "C" locale inside `convert_to_v`.
     * The stream's fill character is skipped around the sign as `skip_fill` describes.
     *
     * @tparam TIter The input iterator type.
     * @tparam TSent The sentinel type.
     * @param beg Start iterator of the input range.
     * @param end End sentinel of the input range.
     * @param io Stream object providing the fill character.
     * @param xtrc Output string that receives the normalized ASCII representation; should have reserved capacity before the call.
     * @return A `pair` of `{success flag, iterator after consumed input}`.
     * @endif
     */
    template <typename TIter, std::sentinel_for<TIter> TSent>
    std::pair<bool, TIter> extract_float(TIter beg, TSent end, ios_base<char_type>& io, std::string& xtrc) const
    {
        char_type c = char_type();
        bool at_end = beg == end;

        std::vector<uint8_t> groups_seen;
        if (!m_grouping.empty())
            groups_seen.reserve(32);

        // A sign is recognised in two places -- in front of the mantissa and in
        // front of the exponent -- and behaves identically in both, so the test
        // and the transcription live here rather than being spelled twice.
        const auto take_sign = [&](char_type ch) -> bool
        {
            const bool plus = ch == m_in.plus;
            if ((plus || ch == m_in.minus) && !is_punct(ch))
            {
                xtrc += plus ? '+' : '-';
                return true;
            }
            return false;
        };

        // Closing a group records how many digits it held. Widths are stored as
        // bytes, so one too wide to record abandons the field rather than
        // wrapping silently; the caller breaks out on a false return.
        int group_len = 0;
        const auto close_group = [&]() -> bool
        {
            if (std::cmp_greater(group_len, (std::numeric_limits<uint8_t>::max)()))
                return false;
            groups_seen.push_back(static_cast<uint8_t>(group_len));
            return true;
        };

        const auto advance = [&]()
        {
            if (++beg != end) c = *beg;
            else at_end = true;
        };

        // -- padding and mantissa sign -------------------------------------
        // As in extract_int: fill in front is `right` padding, a sign-shaped run of it is
        // the sign, and `internal` padding follows a sign.
        const char_type fill = io.fill();
        const bool sign_fill = (fill == m_in.minus || fill == m_in.plus) && !is_punct(fill);
        if (skip_fill(beg, end, fill, 10) != 0 && sign_fill)
            xtrc += fill == m_in.plus ? '+' : '-';
        else if (beg != end && take_sign(*beg))
        {
            ++beg;
            skip_fill(beg, end, fill, 10);
        }
        at_end = beg == end;
        if (!at_end)
            c = *beg;

        // -- leading zeros -------------------------------------------------
        // They all count towards the first group, but only one reaches `xtrc`:
        // strtod does not care how many were written, and keeping them would
        // just make the buffer longer.
        bool saw_digit = false;
        while (!at_end && !is_punct(c) && c == m_in.digits[0])
        {
            if (!saw_digit)
            {
                xtrc += '0';
                saw_digit = true;
            }
            ++group_len;
            advance();
        }

        // -- mantissa, decimal point and exponent --------------------------
        bool saw_point = false;
        bool saw_exp   = false;
        const char_type* const digit_table = m_in.digits.data();

        const std::basic_string_view<char_type> sep =
            m_grouping.empty() ? std::basic_string_view<char_type>() : m_thousands_sep;
        const std::basic_string_view<char_type> point = m_decimal_point;

        while (!at_end)
        {
            // Punctuation is tested before the digit table, because a locale
            // may well have nominated a character that appears in both. Both
            // belong to the integer part alone: past a point or an exponent
            // neither is looked for, and one there simply ends the field.
            const bool in_integer = !saw_point && !saw_exp;
            const FacetHelper::punct_kind punct = FacetHelper::take_punct(
                beg, end, in_integer ? sep : std::basic_string_view<char_type>(),
                in_integer ? point : std::basic_string_view<char_type>(), true);
            if (punct == FacetHelper::punct_kind::torn)
                break;
            if (punct == FacetHelper::punct_kind::separator)
            {
                // A separator has to close a group that holds digits, which rules
                // out a leading separator and two in a row alike.
                if (group_len == 0 || !close_group())
                {
                    // Leaving `xtrc` empty is what tells convert_to_v to fail. The
                    // separator that broke the grouping stays in the input.
                    FacetHelper::step_back(beg, sep, sep.size());
                    xtrc.clear();
                    break;
                }
                group_len = 0;
            }
            else if (punct == FacetHelper::punct_kind::point)
            {
                // A grouping check only happens if the input used grouping at
                // all, so the run of digits before the point is worth recording
                // only when some separator already opened the tally.
                if (!groups_seen.empty() && !close_group())
                {
                    xtrc.clear();
                    break;
                }
                xtrc += '.';
                saw_point = true;
            }
            if (punct != FacetHelper::punct_kind::none)
            {
                // take_punct has read past it already.
                at_end = beg == end;
                if (!at_end)
                    c = *beg;
                continue;
            }

            const char_type* q = std::find(digit_table, digit_table + 10, c);
            if (q != digit_table + 10)
            {
                xtrc += static_cast<char>('0' + (q - digit_table));
                saw_digit = true;
                ++group_len;
            }
            else if ((c == m_in.lower_e || c == m_in.upper_e)
                    && !saw_exp && saw_digit)
            {
                // The exponent ends the integer part too, so an open tally
                // is closed here for the same reason as at a decimal point
                // -- unless a point already did it.
                if (!groups_seen.empty() && !saw_point && !close_group())
                {
                    xtrc.clear();
                    break;
                }
                xtrc += 'e';
                saw_exp = true;

                if (++beg == end)
                {
                    at_end = true;
                    break;
                }
                c = *beg;
                if (!take_sign(c))
                    // No exponent sign after all, so `c` is already the next
                    // character to judge: go round again without advancing.
                    continue;
            }
            else
                break;

            advance();
        }

        bool success = true;
        // A grouping check only applies to input that actually used grouping.
        // When it did, the final group still has to be closed -- unless a point
        // or an exponent closed it already.
        if (!groups_seen.empty())
        {
            if (!saw_point && !saw_exp && !close_group())
                success = false;
            else
                success = FacetHelper::verify_grouping(m_grouping, groups_seen);
        }

        return std::pair(success, beg);
    }

    /**
     * @lang{ZH}
     * @brief 将 "C" locale 格式的 ASCII 浮点字符串转换为浮点值。
     *
     * 在 "C" locale 守卫下调用 `strtof`/`strtod`/`strtold`。`TValue` 是 C++23 扩展浮点类型时，
     * 解析仍在能精确表示它的最窄标准浮点类型上完成，判定越界之后才收窄到 `TValue`。
     * 按 LWG 23 处理特殊情况：结果超出 `TValue` 的有限范围（含无穷大）时映射为
     * `numeric_limits<TValue>::max()` 的有限极值并返回失败；
     * 转换失败（`parse_end == s` 或字符串未完全消耗）时将 `v` 设为 0 并返回失败；
     * NaN 作为完整、非无穷的转换结果原样保留。
     *
     * @tparam TValue 浮点类型：`float`、`double`、`long double`，或它们能容纳的扩展浮点类型。
     * @param s 以 `'\0'` 结尾的 "C" locale ASCII 浮点字符串。
     * @param v 转换成功后写入结果的浮点数引用。
     * @return 若字符串被完整转换且结果落在 `TValue` 的有限范围内则返回 `true`（包括 NaN），
     * 否则返回 `false`。
     * @endif
     *
     * @lang{EN}
     * @brief Converts a "C"-locale ASCII floating-point string to a floating-point value.
     *
     * Calls `strtof`/`strtod`/`strtold` under a "C" locale guard. When `TValue` is a C++23
     * extended floating-point type the parse still happens in the narrowest standard
     * floating-point type that represents it exactly, and the narrowing to `TValue` follows the
     * range check rather than preceding it.
     * Handles special cases per LWG 23: a result outside the finite range of `TValue`
     * (infinity included) is mapped to the finite extreme value `numeric_limits<TValue>::max()`
     * and failure is returned; conversion failure (when `parse_end == s` or the string is not
     * fully consumed) sets `v` to 0 and returns failure; a fully converted NaN is retained as a
     * successful result.
     *
     * @tparam TValue The floating-point type: `float`, `double`, `long double`, or an extended
     *         floating-point type one of those represents.
     * @param s Null-terminated "C"-locale ASCII floating-point string.
     * @param v Reference to the floating-point variable to receive the converted result.
     * @return `true` if the whole string converted and the result is within the finite range of
     * `TValue` (including NaN); `false` otherwise.
     * @endif
     */
    template <typename TValue>
    bool convert_to_v(const char* s, TValue& v) const
    {
        // The parse happens on the carrier, and the narrowing back to TValue is deferred to
        // the end, where the range has been checked. See @ref float_carrier_t.
        using TCarrier = float_carrier_t<TValue>;
        static_assert(represents_v<TCarrier, TValue>,
                      "no standard floating-point type represents TValue exactly");

        TCarrier parsed{};
        char* parse_end = nullptr;

        {
            clocale_wrapper inter_locale("C");
            clocale_user guard(inter_locale);

            if constexpr (std::is_same_v<TCarrier, float>)
                parsed = strtof(s, &parse_end);
            else if constexpr (std::is_same_v<TCarrier, double>)
                parsed = strtod(s, &parse_end);
            else
                parsed = strtold(s, &parse_end);
        }

        // Decide the semantic result before committing it to the caller. A malformed
        // field becomes zero, overflow becomes the matching finite extreme, and NaN
        // remains a successful conversion just as it was before this refactoring.
        if (parse_end == s || *parse_end != '\0')
        {
            v = TValue(0);
            return false;
        }

        const TValue limit = (std::numeric_limits<TValue>::max)();
        const auto bound = static_cast<TCarrier>(limit);
        if (std::isinf(parsed) || parsed > bound || parsed < -bound)
        {
            v = std::signbit(parsed) ? -limit : limit;
            return false;
        }

        v = static_cast<TValue>(parsed);
        return true;
    }

    /**
     * @lang{ZH}
     * @brief 断言辅助函数：验证宽字符原子数组中所有元素两两不同。
     *
     * `extract_int`/`extract_float` 将输入宽字符与 `m_in` 中的条目直接比较，
     * `insert_int`/`insert_float` 依据位置索引从 `m_out` 的字母表发出字形；
     * 两者均假设 `ctype::widen` 在各自那 26 个字符的集合上是单射的。
     * 若某个非 ASCII locale 的 `widen` 使 `widen('a') == widen('A')` 之类的碰撞发生，
     * 则某些数字在输入侧将不可达，在输出侧会产生语义上不同位置的相同字形。
     * C++ 标准库对此集合的单射性隐式依赖，但不作显式保证；
     * IOv2 在构造时通过此函数在 debug/覆盖率/sanitizer 构建中捕获违规。
     *
     * @param p 原子字符数组的起始指针。
     * @param n 数组元素个数。
     * @return 若所有元素两两不同则返回 `true`，否则返回 `false`。
     * @endif
     *
     * @lang{EN}
     * @brief Assertion helper that verifies all elements in a wide-character atom array are pairwise distinct.
     *
     * `extract_int`/`extract_float` compare incoming wide characters directly against
     * entries in `m_in`, and `insert_int`/`insert_float` emit glyphs from `m_out`'s
     * alphabets by position index; both assume `ctype::widen` is injective on the
     * 26-character set each side works with. If an exotic locale's `widen` produces a collision such
     * as `widen('a') == widen('A')`, certain digits become unreachable on the input
     * side and semantically distinct output positions emit identical glyphs. The C++
     * standard library implicitly relies on injectivity over this set without an
     * explicit guarantee; IOv2 catches violations at construction time in
     * debug/coverage/sanitizer builds via this function.
     *
     * @param p Pointer to the start of the atom character array.
     * @param n Number of elements in the array.
     * @return `true` if all elements are pairwise distinct; `false` otherwise.
     * @endif
     */
    static bool atoms_pairwise_distinct(const CharT* p, std::size_t n)
    {
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = i + 1; j < n; ++j)
                if (p[i] == p[j]) return false;
        return true;
    }

public:
    numeric(const numeric&) = default;
    numeric(numeric&&) = default;
    numeric& operator=(const numeric&) = default;

    // Not defaulted: a self-move would empty the strings and the grouping. Self-move changes
    // nothing, as for every IOv2 type with state of its own.
    numeric& operator=(numeric&& val)
        noexcept(std::is_nothrow_move_assignable_v<decltype(m_ctype)> &&
                 std::is_nothrow_move_assignable_v<decltype(m_decimal_point)> &&
                 std::is_nothrow_move_assignable_v<decltype(m_thousands_sep)> &&
                 std::is_nothrow_move_assignable_v<decltype(m_true_name)> &&
                 std::is_nothrow_move_assignable_v<decltype(m_false_name)> &&
                 std::is_nothrow_move_assignable_v<decltype(m_grouping)> &&
                 std::is_nothrow_move_assignable_v<decltype(m_out)> &&
                 std::is_nothrow_move_assignable_v<decltype(m_in)>)
    {
        if (this != &val)
        {
            m_ctype         = std::move(val.m_ctype);
            m_decimal_point = std::move(val.m_decimal_point);
            m_thousands_sep = std::move(val.m_thousands_sep);
            m_true_name     = std::move(val.m_true_name);
            m_false_name    = std::move(val.m_false_name);
            m_grouping      = std::move(val.m_grouping);
            m_out           = std::move(val.m_out);
            m_in            = std::move(val.m_in);
        }
        return *this;
    }

private:
    std::shared_ptr<const ctype<CharT>> m_ctype;        ///< @lang{ZH} 用于字符扩宽的 `ctype` facet 共享指针。 @endif @lang{EN} Shared pointer to the `ctype` facet used for character widening. @endif
    std::basic_string<CharT> m_decimal_point;           ///< @lang{ZH} 小数点，从 `numeric_conf` 缓存，非空。 @endif @lang{EN} Decimal point, cached from `numeric_conf`; never empty. @endif
    std::basic_string<CharT> m_thousands_sep;           ///< @lang{ZH} 千位分隔符，从 `numeric_conf` 缓存；只在 `m_grouping` 非空时使用。 @endif @lang{EN} Thousands separator, cached from `numeric_conf`; used only when `m_grouping` is non-empty. @endif
    std::basic_string<CharT>  m_true_name;              ///< @lang{ZH} `true` 的文本表示，从 `numeric_conf` 缓存。 @endif @lang{EN} Textual representation of `true`, cached from `numeric_conf`. @endif
    std::basic_string<CharT>  m_false_name;             ///< @lang{ZH} `false` 的文本表示，从 `numeric_conf` 缓存。 @endif @lang{EN} Textual representation of `false`, cached from `numeric_conf`. @endif
    std::vector<uint8_t>      m_grouping;               ///< @lang{ZH} 数字分组规则（内部规范化格式），从 `numeric_conf` 缓存；为空时不分组。 @endif @lang{EN} Digit grouping rules (internal normalized form), cached from `numeric_conf`; empty means no grouping. @endif

private:
    ///< @lang{ZH}
    ///< 格式化时发出的宽字符。两张十六进制字母表各自完整（`'0'..'9'` 加六个
    ///< 字母），按大小写整表选取，数字的值就是它在表中的下标。
    ///< @endif
    ///< @lang{EN}
    ///< The widened characters the formatter emits. Each hex alphabet is
    ///< complete on its own (`'0'..'9'` plus six letters) and is chosen whole
    ///< by case; a digit's value is its index into the table.
    ///< @endif
    struct out_atoms
    {
        CharT minus{};                   ///< @lang{ZH} `'-'`。 @endif @lang{EN} `'-'`. @endif
        CharT plus{};                    ///< @lang{ZH} `'+'`。 @endif @lang{EN} `'+'`. @endif
        CharT lower_x{};                 ///< @lang{ZH} `0x` 前缀中的 `'x'`。 @endif @lang{EN} The `'x'` of an `0x` prefix. @endif
        CharT upper_x{};                 ///< @lang{ZH} `0X` 前缀中的 `'X'`。 @endif @lang{EN} The `'X'` of an `0X` prefix. @endif
        std::array<CharT, 16> lower{};   ///< @lang{ZH} `'0'..'9','a'..'f'`。 @endif @lang{EN} `'0'..'9','a'..'f'`. @endif
        std::array<CharT, 16> upper{};   ///< @lang{ZH} `'0'..'9','A'..'F'`。 @endif @lang{EN} `'0'..'9','A'..'F'`. @endif
    };

    ///< @lang{ZH}
    ///< 解析时用于比对的宽字符。`digits` 把两种字母大小写接在十进制数字之后
    ///< 排成一串，解析取匹配位置作为数字的值，`s_upper_hex` 之后的一段再补
    ///< 回 10 的偏移。
    ///< @endif
    ///< @lang{EN}
    ///< The widened characters the parser matches against. `digits` lays both
    ///< letter cases after the decimal digits in one run; a parse takes the
    ///< matched position as the digit's value, adding the offset of 10 back
    ///< for the run at `s_upper_hex`.
    ///< @endif
    struct in_atoms
    {
        CharT minus{};                   ///< @lang{ZH} `'-'`。 @endif @lang{EN} `'-'`. @endif
        CharT plus{};                    ///< @lang{ZH} `'+'`。 @endif @lang{EN} `'+'`. @endif
        CharT lower_x{};                 ///< @lang{ZH} `0x` 前缀中的 `'x'`。 @endif @lang{EN} The `'x'` of an `0x` prefix. @endif
        CharT upper_x{};                 ///< @lang{ZH} `0X` 前缀中的 `'X'`。 @endif @lang{EN} The `'X'` of an `0X` prefix. @endif
        CharT lower_e{};                 ///< @lang{ZH} 指数标记 `'e'`。 @endif @lang{EN} The exponent marker `'e'`. @endif
        CharT upper_e{};                 ///< @lang{ZH} 指数标记 `'E'`。 @endif @lang{EN} The exponent marker `'E'`. @endif
        std::array<CharT, 22> digits{};  ///< @lang{ZH} `'0'..'9','a'..'f','A'..'F'`。 @endif @lang{EN} `'0'..'9','a'..'f','A'..'F'`. @endif
    };

    static constexpr std::size_t s_hex_letters = 10;  ///< @lang{ZH} 十六进制字母表中 `'a'`/`'A'` 的下标。 @endif @lang{EN} Index of `'a'`/`'A'` within a hex alphabet. @endif
    static constexpr std::size_t s_upper_hex   = 16;  ///< @lang{ZH} `in_atoms::digits` 中 `'A'..'F'` 一段的起始下标。 @endif @lang{EN} Index at which the `'A'..'F'` run begins in `in_atoms::digits`. @endif

    out_atoms m_out{};                   ///< @lang{ZH} 格式化用的宽字符，构造时填充。 @endif @lang{EN} Widened characters for formatting, filled in at construction. @endif
    in_atoms  m_in{};                    ///< @lang{ZH} 解析用的宽字符，构造时填充。 @endif @lang{EN} Widened characters for parsing, filled in at construction. @endif
};

template<typename TConfPtr, typename TCtypePtr>
    requires (std::is_same_v<typename TConfPtr::element_type::char_type,
                             typename TCtypePtr::element_type::char_type>)
numeric(TConfPtr, TCtypePtr) -> numeric<typename TConfPtr::element_type::char_type>;
}
