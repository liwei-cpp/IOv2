// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file prefix_tree.h
 * @lang{ZH}
 * 前缀树（Trie）实现，用于字符串匹配。
 * @endif
 * @lang{EN}
 * Prefix tree (Trie) implementation for string matching.
 * @endif
 */

#pragma once

#include <IOv2/common/iochannel_defs.h>
#include <IOv2/common/metafunctions.h>

#include <cassert>
#include <concepts>
#include <cstddef>
#include <forward_list>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace IOv2
{
/**
 * @lang{ZH}
 * 做最长前缀匹配的前缀树（Trie），用于 IOv2 内部组件。
 *
 * @tparam CharT 字符类型，满足 `unordered_key`：哈希与 `==` 不抛出，结果分别就是 `std::size_t`
 *               与 `bool`。还须有 `std::char_traits<CharT>`：`char`、`wchar_t`、`char8_t`、
 *               `char16_t`、`char32_t` 自带，程序自己的类型须特化它；`unsigned char` 等没有标准的
 *               特化，libc++ 上编译不过或报弃用
 * @tparam TValue 与字符串关联的值类型，必须可复制（`add` 与 `max_match` 复制赋值它）、可比较
 *
 * @note 此类供内部使用，不提供完整的公共接口（如 remove、clear、size）。
 * @note 线程兼容：const 成员（`max_match`）可在多个线程上并发调用同一棵树，修改（`add`、
 *       赋值）须独占。库内依赖这一点：timeio 的时区树全进程一份、facet 里的树在 locale 之间
 *       共享，都由多个线程同时查找。
 * @note 查找用的迭代器不必以 `CharT` 为值类型：`max_match` 允许输入范围是别的字符类型，
 *       逐字符转换为 `CharT` 后比对，但只比对 ASCII 字符（0 到 0x7F），遇到别的字符匹配就此
 *       结束。这让一棵以字节为键的树可以直接用于宽字符输入，只是只有 ASCII 条目能这样命中：
 *       非 ASCII 条目在树里是 UTF-8 的各个字节，宽字符流里没有哪个码点代表其中一个字节，窄化
 *       后数值碰巧相同的码点也不是同一个字符。`add` 不做这项检查，插入时的窄化是静默的。
 *
 * @par 示例
 * @code
 * prefix_tree<char, int> tree;
 * tree.add("hello", 1);
 * tree.add("help", 2);
 *
 * std::string input = "helper";
 * prefix_tree<char, int>::match_out_type result;
 * auto end_it = tree.max_match(input.begin(), input.end(), result);
 * // result == 2 ("help" 是最长匹配)
 * // end_it 指向 "er"
 * @endcode
 * @endif
 *
 * @lang{EN}
 * A prefix tree (trie) for longest-prefix matching, used by IOv2's internal components.
 *
 * @tparam CharT Character type, satisfying `unordered_key`: its hash and `==` do not throw,
 *               and yield `std::size_t` and `bool` themselves. It needs a
 *               `std::char_traits<CharT>` too: `char`, `wchar_t`, `char8_t`, `char16_t` and
 *               `char32_t` have one, and a program's own type has to specialize it; the standard
 *               has none for `unsigned char` and the like, which on libc++ do not compile or are
 *               reported as deprecated
 * @tparam TValue Value type associated with strings, must be copyable (`add` and `max_match`
 *                copy-assign it) and equality comparable
 *
 * @note This class is intended for internal use and does not provide a comprehensive
 *       set of public interfaces (e.g., remove, clear, size).
 * @note Thread-compatible: the const members (`max_match`) may be called on one tree from
 *       several threads at once, while a change (`add`, assignment) needs it to itself. The
 *       library relies on this: timeio's time zone tree, one per process, and the trees in a
 *       facet shared between locales are all searched by several threads at once.
 * @note The iterators used for lookup need not have `CharT` as their value type:
 *       `max_match` accepts an input range of another character type, converting each
 *       character to `CharT` before comparing, but compares ASCII characters (0 to 0x7F)
 *       only: any other character ends the match. This lets one byte-keyed tree serve wide
 *       input, with only its ASCII entries matching that way: a non-ASCII entry sits in the
 *       tree as the individual bytes of its UTF-8 form, which no code point of a wide stream
 *       stands for, not even one that narrows to the same number. `add` performs no such
 *       check; narrowing on insertion is silent.
 *
 * @par Example
 * @code
 * prefix_tree<char, int> tree;
 * tree.add("hello", 1);
 * tree.add("help", 2);
 *
 * std::string input = "helper";
 * prefix_tree<char, int>::match_out_type result;
 * auto end_it = tree.max_match(input.begin(), input.end(), result);
 * // result == 2 ("help" is the longest match)
 * // end_it points to "er"
 * @endcode
 * @endif
 */
// The MSVC STL's unordered_map allocates in its move constructor, so on Windows moving a tree
// (or a node) can throw bad_alloc; nothing relies on that move being noexcept.
template <unordered_key CharT, typename TValue>
    requires std::copyable<TValue> && std::equality_comparable<TValue>
class prefix_tree   // NOLINT(bugprone-exception-escape)
{
    /// @cond INTERNAL
    struct node   // NOLINT(bugprone-exception-escape): as for prefix_tree above
    {
        // std::equal_to<> is the == unordered_key checks; std::equal_to<CharT> may be specialized.
        std::unordered_map<CharT, std::unique_ptr<node>, std::hash<CharT>, std::equal_to<>> children;
        std::optional<TValue> val;
        std::size_t depth;
        // Links the nodes a destructor has queued (see ~node); empty in every node of a tree.
        std::unique_ptr<node> next_pending;

        node(std::optional<TValue> v, std::size_t d)
            : val(std::move(v))
            , depth(d) {}

        node(const node&) = delete;
        node& operator=(const node&) = delete;
        node(node&&) = default;   // NOLINT(bugprone-exception-escape): as for prefix_tree above

        // Not defaulted: a self-move would leave the tree empty on libc++, whose unordered_map
        // also hands its bucket array back with a size of 0, and would empty a string value on
        // libstdc++. Self-move changes nothing, as for every IOv2 type with state of its own.
        node& operator=(node&& o)
            noexcept(std::is_nothrow_move_assignable_v<decltype(children)> &&
                     std::is_nothrow_move_assignable_v<std::optional<TValue>>)
        {
            if (this != &o)
            {
                children     = std::move(o.children);
                val          = std::move(o.val);
                depth        = o.depth;
                next_pending = std::move(o.next_pending);
            }
            return *this;
        }

        // Taken apart through a list threaded through the nodes: the implicit destructor recursed
        // once per character, and a long enough key overflowed the stack. Nothing is allocated,
        // as a worklist would: under MSVC's iterator debugging even an empty std::vector does, in
        // a noexcept constructor. A node whose children were queued keeps their emptied pointers.
        ~node()
        {
            std::unique_ptr<node> head;
            const auto queue_children = [&head](node& n) {
                for (auto& entry : n.children)
                    if (entry.second)
                    {
                        entry.second->next_pending = std::move(head);
                        head = std::move(entry.second);
                    }
            };
            queue_children(*this);
            while (head)
            {
                const std::unique_ptr<node> cur = std::move(head);
                head = std::move(cur->next_pending);
                queue_children(*cur);
            }
        }
    };
    /// @endcond

public:
    /**
     * @lang{ZH}
     * 匹配结果的输出类型。
     *
     * 对于小类型返回 std::optional<TValue>，对于大类型返回 const TValue*。
     * @endif
     *
     * @lang{EN}
     * Output type for match results.
     *
     * Returns std::optional<TValue> for small types, const TValue* for large types.
     * @endif
     */
    using match_out_type = std::conditional_t<is_small_type_v<TValue>, std::optional<TValue>, const TValue*>;

    /**
     * @lang{ZH}
     * 构造一个空的前缀树。
     * @endif
     *
     * @lang{EN}
     * Constructs an empty prefix tree.
     * @endif
     */
    prefix_tree()
        : m_root(std::nullopt, 0)
    { }

    /**
     * @lang{ZH}
     * 从 C 字符串数组构造前缀树。
     *
     * 每个字符串的值设置为其在数组中的索引。
     *
     * @param strs C 字符串指针数组
     * @throw std::runtime_error 如果数组大小超过 TValue 能表示的最大值
     * @throw std::runtime_error 如果数组中包含空指针
     * @throw std::runtime_error 如果数组中有重复的字符串（`add` 抛出，各字符串的值互不相同）
     * @endif
     *
     * @lang{EN}
     * Constructs a prefix tree from an array of C strings.
     *
     * Each string's value is set to its index in the array.
     *
     * @param strs Array of C string pointers
     * @throw std::runtime_error If array size exceeds TValue's maximum representable value
     * @throw std::runtime_error If the array contains null pointers
     * @throw std::runtime_error If a string occurs twice in the array (`add` throws, as every
     *                           string's value differs)
     * @endif
     */
    explicit prefix_tree(const std::vector<const CharT*>& strs)
        requires std::is_integral_v<TValue>
        : prefix_tree()
    {
        if (strs.size() > 0 &&
            strs.size() - 1 > static_cast<std::size_t>((std::numeric_limits<TValue>::max)()))
            throw std::runtime_error("prefix_tree: too many strings for TValue type");

        for (std::size_t i = 0; i < strs.size(); ++i)
        {
            if (strs[i] == nullptr)
                throw std::runtime_error("prefix_tree: null pointer in input vector");
            add(strs[i], static_cast<TValue>(i));
        }
    }

    /**
     * @lang{ZH}
     * 向前缀树添加字符串及其关联值。
     *
     * @param str 要添加的字符串
     * @param v 与字符串关联的值
     * @throw std::runtime_error 如果字符串已存在且关联不同的值
     * @endif
     *
     * @lang{EN}
     * Adds a string and its associated value to the prefix tree.
     *
     * @param str The string to add
     * @param v The value associated with the string
     * @throw std::runtime_error If the string already exists with a different value
     * @endif
     */
    void add(std::basic_string_view<CharT> str, const TValue& v)
    {
        add(str.begin(), str.end(), v);
    }

    /**
     * @lang{ZH}
     * 向前缀树添加由迭代器范围指定的字符串及其关联值。
     *
     * @tparam TIter 迭代器类型。值类型不是 `CharT` 时按 `static_cast` 窄化，且**不做**
     *               `max_match` 那样的 ASCII 检查：把宽字符串插进以字节为键的树里会静默截断。
     * @param b 范围起始迭代器
     * @param e 范围结束迭代器
     * @param v 与字符串关联的值
     * @throw std::runtime_error 如果字符串已存在且关联不同的值
     * @throw std::runtime_error 如果插入节点失败
     * @endif
     *
     * @lang{EN}
     * Adds a string specified by an iterator range and its associated value.
     *
     * @tparam TIter Iterator type. A value type other than `CharT` is narrowed by
     *               `static_cast` with **no** ASCII check of the kind `max_match` performs:
     *               inserting a wide string into a byte-keyed tree truncates silently.
     * @param b Begin iterator of the range
     * @param e End iterator of the range
     * @param v The value associated with the string
     * @throw std::runtime_error If the string already exists with a different value
     * @throw std::runtime_error If node insertion fails
     * @endif
     */
    template <typename TIter>
    void add(TIter b, TIter e, const TValue& v)
    {
        node* node_ptr = &m_root;
        while (b != e)
        {
            const auto ch = static_cast<CharT>(*b++);

            auto child = node_ptr->children.find(ch);
            if (child == node_ptr->children.end())
            {
                bool insert_suc = false;
                auto c = std::make_unique<node>(std::nullopt, node_ptr->depth + 1);
                std::tie(child, insert_suc) = node_ptr->children.insert(std::pair(ch, std::move(c)));
                if (!insert_suc)
                    throw std::runtime_error("prefix_tree insert fails");
            }
            node_ptr = child->second.get();
        }

        if (node_ptr->val.has_value() && *node_ptr->val != v)
            throw std::runtime_error("duplicate items in prefix_tree");
        node_ptr->val = v;
    }

    /**
     * @lang{ZH}
     * 在输入范围中查找最长匹配的前缀。
     *
     * 此重载适用于能后退的迭代器：双向迭代器（如 std::string::iterator），以及
     * `stamp_input_iterator` 这类单趟但提供 `operator--` 的迭代器。约束直接写成
     * `steppable_back` 而不是 `std::bidirectional_iterator`，理由见该概念的说明。
     *
     * @tparam TIter 能后退的迭代器类型（见 `steppable_back`）；值类型可以不是 `CharT`，
     *               见类说明中关于字符类型转换的注记
     * @tparam TSent 哨兵类型
     * @param b 范围起始迭代器
     * @param e 范围结束迭代器/哨兵
     * @param[out] out 匹配结果，如果没有匹配则为 nullopt/nullptr
     * @return 指向最长匹配之后位置的迭代器
     * @note 抛异常时输入停在哪里：读的途中（`*b`、`++b`）抛出，已读的字符不退回，输入停在
     *       抛出点；后退途中 `--b` 抛出（如 `stamp_input_iterator<ichannel_iterator>` 压回时
     *       内存耗尽），最后读的几个字符已退回，更早读的随 `b` 一起丢弃：输入从已读部分中间接着读。
     * @note 随机访问迭代器一次退回多读的字符，其 `difference_type` 须能表示这个步数；能表示树中最长键的
     *       长度就够了。更窄的不支持（如差值为 `signed char`、要退 128 步以上），返回的位置会是错的。
     *       标准库迭代器的差值都足够宽。
     * @endif
     *
     * @lang{EN}
     * Finds the longest matching prefix in the input range.
     *
     * This overload is for iterators that can step back: bidirectional ones (e.g.,
     * std::string::iterator) as well as single-pass ones providing `operator--`, such as
     * `stamp_input_iterator`. The constraint is spelled `steppable_back` rather than
     * `std::bidirectional_iterator`; see that concept for why.
     *
     * @tparam TIter An iterator that can step back (see `steppable_back`); its value type
     *               need not be `CharT`, see the note on character conversion in the class
     *               documentation
     * @tparam TSent Sentinel type
     * @param b Begin iterator of the range
     * @param e End iterator/sentinel of the range
     * @param[out] out Match result, nullopt/nullptr if no match
     * @return Iterator pointing to the position after the longest match
     * @note Where the input is left on an exception: if reading (`*b`, `++b`) throws, the
     *       characters read are not put back and the input stops where it threw; if `--b`
     *       throws while stepping back (say, `stamp_input_iterator<ichannel_iterator>` running
     *       out of memory putting a character back), the last characters read are back and the
     *       earlier ones are dropped with `b`: the input resumes partway into what was read.
     * @note A random access iterator goes back over the characters read past the match in one
     *       step, a distance its `difference_type` has to hold; one that holds the length of the
     *       tree's longest key does. A narrower one is not supported (`signed char` and 128 steps
     *       or more, say): the position returned is wrong. Those of the standard library's
     *       iterators are all wide enough.
     * @endif
     */
    template <steppable_back TIter, std::sentinel_for<TIter> TSent>
    [[nodiscard]] TIter max_match(TIter b, TSent e, match_out_type& out) const
    {
        // Debug assertion: check for valid range (only for random access iterators)
        if constexpr (std::random_access_iterator<TIter> && std::same_as<TIter, TSent>)
            assert(b <= e && "max_match: invalid iterator range (b > e)");

        if constexpr (is_small_type_v<TValue>)
            out = std::nullopt;
        else
            out = nullptr;

        if (m_root.val.has_value())
        {
            if constexpr (is_small_type_v<TValue>)
                out = m_root.val;
            else
                out = std::addressof(*m_root.val);
        }

        std::size_t found_depth = 0;

        const node* node_ptr = &m_root;
        for (; b != e; ++b)
        {
            auto ch_real = *b;
            auto ch = static_cast<CharT>(ch_real);
            // An input range spelled in another character type (see the note on TIter) is
            // compared in ASCII only: past it, a character and the key unit it narrows to need
            // not be the same character, so the character can only end the match.
            if constexpr (!std::same_as<CharT, std::iter_value_t<TIter>>)
            {
                if (!(0 <= ch_real && ch_real <= 0x7F)) break;
            }
            auto it = node_ptr->children.find(ch);
            if (it == node_ptr->children.end()) break;
            node_ptr = it->second.get();
            if (node_ptr->val.has_value())
            {
                if constexpr (is_small_type_v<TValue>)
                    out = node_ptr->val;
                else
                    out = std::addressof(*node_ptr->val);
                found_depth = node_ptr->depth;
            }
        }

        if (node_ptr->depth != found_depth)
        {
            const std::size_t steps_back = node_ptr->depth - found_depth;
            // Not std::advance / std::ranges::advance: the former dispatches on the C++17
            // iterator_category, the latter requires the bidirectional_iterator concept, and a
            // negative distance violates the precondition of both for a single-pass iterator
            // that merely offers operator-- (see steppable_back). `--` is the primitive every
            // type admitted here provides; random access keeps its O(1) path explicitly.
            if constexpr (std::random_access_iterator<TIter>)
                b -= static_cast<std::iter_difference_t<TIter>>(steps_back);
            else
                for (std::size_t k = 0; k < steps_back; ++k) --b;
        }
        return b;
    }

    /**
     * @lang{ZH}
     * 在输入范围中查找最长匹配的前缀。
     *
     * 此重载适用于 IOv2::ichannel_iterator，使用 putbackc 进行回退。
     *
     * @tparam TIter ichannel_iterator 类型；值类型可以不是 `CharT`，见类说明中关于
     *               字符类型转换的注记
     * @tparam TSent 哨兵类型
     * @param b 范围起始迭代器
     * @param e 范围结束迭代器/哨兵
     * @param[out] out 匹配结果，如果没有匹配则为 nullopt/nullptr
     * @return 指向最长匹配之后位置的迭代器
     * @note 抛异常时输入停在哪里：读的途中抛出（设备或转换器出错，或记下读过的字符时内存耗尽），
     *       已读的字符不退回，输入停在抛出点；压回途中 `putbackc` 抛出（通道的压回区扩容时内存
     *       耗尽），最后读的几个字符已压回，更早读的随本函数自己的记录一起丢失：输入从已读部分中间
     *       接着读。
     * @endif
     *
     * @lang{EN}
     * Finds the longest matching prefix in the input range.
     *
     * This overload is for IOv2::ichannel_iterator, using putbackc for backtracking.
     *
     * @tparam TIter ichannel_iterator type; its value type need not be `CharT`, see the
     *               note on character conversion in the class documentation
     * @tparam TSent Sentinel type
     * @param b Begin iterator of the range
     * @param e End iterator/sentinel of the range
     * @param[out] out Match result, nullopt/nullptr if no match
     * @return Iterator pointing to the position after the longest match
     * @note Where the input is left on an exception: if reading throws (the device or the
     *       converter fails, or recording a character read runs out of memory), the characters
     *       read are not put back and the input stops where it threw; if `putbackc` throws
     *       while putting them back (the channel's putback area running out of memory as it
     *       grows), the last characters read are back and the earlier ones are lost with this
     *       function's own record of them: the input resumes partway into what was read.
     * @endif
     */
    template <specialization_of<ichannel_iterator> TIter, std::sentinel_for<TIter> TSent>
    [[nodiscard]] TIter max_match(TIter b, TSent e, match_out_type& out) const
    {
        if constexpr (is_small_type_v<TValue>)
            out = std::nullopt;
        else
            out = nullptr;

        // The characters read, as read: putting them back needs no conversion.
        std::forward_list<std::iter_value_t<TIter>> checking_chars;

        if (m_root.val.has_value())
        {
            if constexpr (is_small_type_v<TValue>)
                out = m_root.val;
            else
                out = std::addressof(*m_root.val);
        }

        std::size_t found_depth = 0;

        const node* node_ptr = &m_root;
        for (; b != e;)
        {
            auto ch_real = *b;
            auto ch = static_cast<CharT>(ch_real);
            // Same ASCII guard as the steppable_back overload; see the note there.
            // Breaking here leaves the offending character unread, since `++b` is below.
            if constexpr (!std::same_as<CharT, std::iter_value_t<TIter>>)
            {
                if (!(0 <= ch_real && ch_real <= 0x7F)) break;
            }
            auto it = node_ptr->children.find(ch);
            if (it == node_ptr->children.end()) break;
            node_ptr = it->second.get();
            if (node_ptr->val.has_value())
            {
                if constexpr (is_small_type_v<TValue>)
                    out = node_ptr->val;
                else
                    out = std::addressof(*node_ptr->val);
                found_depth = node_ptr->depth;
            }
            checking_chars.push_front(ch_real);
            ++b;
        }

        if (node_ptr->depth != found_depth)
        {
            std::size_t count = node_ptr->depth - found_depth;
            for (std::size_t i = 0; i < count; ++i)
            {
                b.putbackc(checking_chars.front());
                checking_chars.pop_front();
            }
        }
        return b;
    }

private:
    node m_root;
};
}
