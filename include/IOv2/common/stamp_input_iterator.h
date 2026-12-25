// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file stamp_input_iterator.h
 * @lang{ZH}
 * 带回滚功能的输入迭代器包装器。
 * @endif
 * @lang{EN}
 * Input iterator wrapper with rollback capability.
 * @endif
 */

#pragma once

#include <IOv2/common/iochannel_defs.h>
#include <IOv2/common/metafunctions.h>

#include <compare>
#include <concepts>
#include <cstddef>
#include <forward_list>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace IOv2
{
namespace detail
{
// The steps a stamp_input_iterator has taken, counted in a type no narrower than ptrdiff_t.
// std::weakly_incrementable lets a difference_type be any signed integer type, signed char
// included; counted in that, 128 steps forward would wrap to a negative count, and the rollback
// would step forward instead of back. A difference_type at least as wide (an integer-class type
// among them) is kept.
template <typename TDiff>
using stamp_steps_t = std::conditional_t<std::is_integral_v<TDiff> && (sizeof(TDiff) < sizeof(std::ptrdiff_t)),
                                         std::ptrdiff_t, TDiff>;
}

/**
 * @lang{ZH}
 * 可以回滚到起始位置的输入迭代器包装。主模板只有声明：下面三个特化分别对应双向迭代器、单趟但能
 * 后退的迭代器（`steppable_back`）与 `ichannel_iterator`，即 `timeio::get` 接受的迭代器；
 * 其它迭代器类型不能实例化。
 *
 * 此类供库内部使用（`timeio` 解析纪元年份时据此回退），接口可能随版本改变。
 * @endif
 *
 * @lang{EN}
 * An input-iterator wrapper that can roll back to where it started. The primary template is
 * only declared: the three specializations below cover bidirectional iterators, single-pass
 * iterators that can step back (`steppable_back`) and `ichannel_iterator` -- the iterators
 * `timeio::get` takes -- and no other iterator type instantiates it.
 *
 * This class is for the library's internal use (`timeio` backs up with it when parsing an era
 * year), and its interface may change between versions.
 * @endif
 */
template <typename TIter>
struct stamp_input_iterator;

/**
 * @lang{ZH}
 * 双向迭代器的 stamp_input_iterator 特化。
 *
 * 此特化包装双向迭代器，记录位置偏移以支持回滚到初始位置。
 * 适用于随机访问迭代器和普通双向迭代器。
 *
 * @tparam TIter 底层双向迭代器类型
 *
 * @par 示例
 * @code
 * std::vector<int> vec = {1, 2, 3, 4, 5};
 * stamp_input_iterator it(vec.begin());
 * ++it; ++it;  // 前进两步
 * it.rollback();  // 回滚到初始位置
 * // *it == 1
 * @endcode
 * @endif
 *
 * @lang{EN}
 * stamp_input_iterator specialization for bidirectional iterators.
 *
 * This specialization wraps bidirectional iterators and records position offset
 * to support rollback to the initial position. Works with random access iterators
 * and regular bidirectional iterators.
 *
 * @tparam TIter The underlying bidirectional iterator type
 *
 * @par Example
 * @code
 * std::vector<int> vec = {1, 2, 3, 4, 5};
 * stamp_input_iterator it(vec.begin());
 * ++it; ++it;  // Advance two steps
 * it.rollback();  // Rollback to initial position
 * // *it == 1
 * @endcode
 * @endif
 */
template <std::bidirectional_iterator TIter>
struct stamp_input_iterator<TIter>
{
    stamp_input_iterator()
        : m_internal()
        , m_pos(0) {}

    explicit stamp_input_iterator(TIter internal)
        : m_internal(std::move(internal))
        , m_pos(0) {}

    /**
     * @lang{ZH}
     * 以值初始化的底层迭代器构造。
     *
     * @warning 得到的不是末尾：双向迭代器值初始化后通常是奇异的，与它比较是未定义行为。要判断
     *          是否到达末尾，直接写 `it == std::default_sentinel`，由下面的哨兵比较交给底层迭代器；
     *          底层迭代器自己不能与 `std::default_sentinel` 比较时，这样写编译不过。本构造因此是
     *          `explicit` 的，`std::default_sentinel` 不会隐式变成值初始化的迭代器再来比较。
     * @endif
     *
     * @lang{EN}
     * Constructs from a value-initialized underlying iterator.
     *
     * @warning The result is not an end: a value-initialized bidirectional iterator is usually
     *          singular, and comparing with it is undefined. To test for the end, write
     *          `it == std::default_sentinel` and let the sentinel comparison below hand it to
     *          the underlying iterator; where the underlying iterator cannot be compared with
     *          `std::default_sentinel`, that does not compile. Hence this constructor is
     *          `explicit`: `std::default_sentinel` does not turn into a value-initialized
     *          iterator to be compared with instead.
     * @endif
     */
    explicit stamp_input_iterator(std::default_sentinel_t)
        : m_internal()
        , m_pos(0) {}

    stamp_input_iterator(const stamp_input_iterator&) = default;
    stamp_input_iterator& operator=(const stamp_input_iterator&) = default;

    // nothrow as far as the wrapped iterator's move is: one that may throw would otherwise end
    // the process, and std::vector and the like would take the move for safe.
    stamp_input_iterator(stamp_input_iterator&& val) noexcept(std::is_nothrow_move_constructible_v<TIter>)
        : m_internal(std::move(val.m_internal))
        , m_pos(val.m_pos)
    {
        val.m_pos = 0;
    }

    stamp_input_iterator& operator=(stamp_input_iterator&& val) noexcept(std::is_nothrow_move_assignable_v<TIter>)
    {
        if (this != &val)
        {
            m_internal = std::move(val.m_internal);
            m_pos = val.m_pos;
            val.m_pos = 0;
        }
        return *this;
    }

    ~stamp_input_iterator() = default;

    // iterator_concept by the C++20 concept this specialization is constrained on: a view
    // iterator returning by value reports input as its C++17 category, and with that alone the
    // wrapper would be no bidirectional iterator itself (%EY and step_back would treat it as
    // single-pass). The C++17 category is still the wrapped iterator's own, but for one that
    // C++17 takes for random access and C++20 does not (an operator[] returning another type
    // than the reference, say): the wrapper's random-access operations go by the C++20 concept,
    // so it is bidirectional there, or std::distance, std::advance and the like, dispatching on
    // the category, would call operations it lacks.
    using value_type        = std::iter_value_t<TIter>;
    using difference_type   = std::iter_difference_t<TIter>;
    using pointer           = typename std::iterator_traits<TIter>::pointer;
    using reference         = std::iter_reference_t<TIter>;
    using iterator_category = std::conditional_t<
        !std::random_access_iterator<TIter> &&
            std::derived_from<typename std::iterator_traits<TIter>::iterator_category, std::random_access_iterator_tag>,
        std::bidirectional_iterator_tag,
        typename std::iterator_traits<TIter>::iterator_category>;
    using iterator_concept  = std::conditional_t<std::random_access_iterator<TIter>,
                                                 std::random_access_iterator_tag,
                                                 std::bidirectional_iterator_tag>;

    [[nodiscard]] reference operator*() const { return *m_internal; }
    [[nodiscard]] pointer operator->() const
    {
        if constexpr (std::is_pointer_v<TIter>)
            return m_internal;
        else
            return m_internal.operator->();
    }

    [[nodiscard]] reference operator[](difference_type n) const
        requires (std::random_access_iterator<TIter>)
    { return m_internal[n]; }

    stamp_input_iterator& operator++() { ++m_internal; ++m_pos; return *this; }
    [[nodiscard]] stamp_input_iterator operator++(int) { stamp_input_iterator tmp = *this; ++(*this); return tmp; }
    stamp_input_iterator& operator--() { --m_internal; --m_pos; return *this; }
    [[nodiscard]] stamp_input_iterator operator--(int) { stamp_input_iterator tmp = *this; --(*this); return tmp; }

    stamp_input_iterator& operator+=(difference_type n)
        requires (std::random_access_iterator<TIter>)
    {
        m_internal += n;
        m_pos += n;
        return *this;
    }

    stamp_input_iterator& operator-=(difference_type n)
        requires (std::random_access_iterator<TIter>)
    {
        m_internal -= n;
        m_pos -= n;
        return *this;
    }

    friend bool operator==(const stamp_input_iterator& a, const stamp_input_iterator& b) { return a.m_internal == b.m_internal; }

    /**
     * @lang{ZH}
     * 与底层迭代器的哨兵比较，转交给底层迭代器自己的 `==`。
     *
     * 哨兵不先转换成本类，所以 `std::default_sentinel`、`std::unreachable_sentinel` 以及底层
     * 类型的末尾迭代器，都按底层迭代器的定义判断末尾。
     *
     * 是成员函数而不是隐藏友元（三个特化相同）：友元经 ADL 进入一切以本类为模板实参的类型
     * （`std::vector<本类>`、`std::reverse_iterator<本类>`、`std::optional<本类>` 等）的比较，
     * `TSent` 推成那个类型，求 `sentinel_for` 又回到同一个比较，约束依赖自身，g++、clang
     * 报硬错误。成员函数只在本类作操作数时才是候选，`哨兵 == 本类` 由 C++20 的反转候选照样
     * 找到。标准库的 `std::basic_const_iterator` 同样如此（LWG 3769）。
     * @endif
     *
     * @lang{EN}
     * Compares with a sentinel of the underlying iterator, handing it to that iterator's own
     * `==`.
     *
     * The sentinel is not converted to this class first, so `std::default_sentinel`,
     * `std::unreachable_sentinel` and an end iterator of the underlying type all mark the end
     * the way the underlying iterator defines it.
     *
     * A member, not a hidden friend (in all three specializations): a friend takes part, by
     * ADL, in comparing any type that has this class as a template argument
     * (`std::vector<stamp>`, `std::reverse_iterator<stamp>`, `std::optional<stamp>`, ...),
     * `TSent` being deduced as that type, and `sentinel_for` leads back to the same comparison,
     * a constraint depending on itself that g++ and clang reject as a hard error. A member is a
     * candidate only with this class as an operand, and C++20's reversed candidates still find
     * it for `sentinel == stamp`. The standard's `std::basic_const_iterator` does the same
     * (LWG 3769).
     * @endif
     */
    template <typename TSent>
        requires (!std::same_as<TSent, stamp_input_iterator> && std::sentinel_for<TSent, TIter>)
    bool operator==(const TSent& s) const { return m_internal == s; }

    // As std::reverse_iterator does it: a random access iterator need only have the four
    // relational operators (C++17 style), and a <=> deduced from one it lacks would be a hard
    // error wherever the wrapper's ordering is asked, not a candidate quietly dropped.
    friend auto operator<=>(const stamp_input_iterator& a, const stamp_input_iterator& b)
        requires (std::random_access_iterator<TIter> && std::three_way_comparable<TIter>)
    { return a.m_internal <=> b.m_internal; }

    friend bool operator<(const stamp_input_iterator& a, const stamp_input_iterator& b)
        requires (std::random_access_iterator<TIter> && !std::three_way_comparable<TIter>)
    { return a.m_internal < b.m_internal; }

    friend bool operator>(const stamp_input_iterator& a, const stamp_input_iterator& b)
        requires (std::random_access_iterator<TIter> && !std::three_way_comparable<TIter>)
    { return a.m_internal > b.m_internal; }

    friend bool operator<=(const stamp_input_iterator& a, const stamp_input_iterator& b)
        requires (std::random_access_iterator<TIter> && !std::three_way_comparable<TIter>)
    { return a.m_internal <= b.m_internal; }

    friend bool operator>=(const stamp_input_iterator& a, const stamp_input_iterator& b)
        requires (std::random_access_iterator<TIter> && !std::three_way_comparable<TIter>)
    { return a.m_internal >= b.m_internal; }

    [[nodiscard]] friend stamp_input_iterator operator+(const stamp_input_iterator& it, difference_type n)
        requires (std::random_access_iterator<TIter>)
    {
        stamp_input_iterator tmp = it;
        tmp += n;
        return tmp;
    }

    [[nodiscard]] friend stamp_input_iterator operator+(difference_type n, const stamp_input_iterator& it)
        requires (std::random_access_iterator<TIter>)
    {
        return it + n;
    }

    [[nodiscard]] friend stamp_input_iterator operator-(const stamp_input_iterator& it, difference_type n)
        requires (std::random_access_iterator<TIter>)
    {
        stamp_input_iterator tmp = it;
        tmp -= n;
        return tmp;
    }

    [[nodiscard]] friend difference_type operator-(const stamp_input_iterator& lhs, const stamp_input_iterator& rhs)
        requires (std::random_access_iterator<TIter>)
    {
        return lhs.m_internal - rhs.m_internal;
    }

    /**
     * @lang{ZH}
     * 回滚到初始位置。
     *
     * 将迭代器移动回创建时的位置。底层迭代器不是随机访问的，逐步移动：某一步抛出时停在那里。底层迭代器的
     * `--`（或 `++`）抛出时若没有移动，再调用一次可接着移动；若已经移动（如 `std::views::filter` 的
     * 迭代器，谓词抛出时已经退了一步），记下的步数与位置就对不上了，再调用会越过起点，此后不得再回滚。
     * @endif
     *
     * @lang{EN}
     * Rollback to the initial position.
     *
     * Moves the iterator back to the position when it was created. An underlying iterator that is
     * not random access is moved step by step: if a step throws, it stays there. Calling this again
     * carries on if the underlying `--` (or `++`) that threw had not moved. If it had (the iterator
     * of `std::views::filter` has already stepped back when its predicate throws), the count no
     * longer matches the position, another call would go past the start, and this must not be
     * called again.
     * @endif
     */
    void rollback()
    {
        // By the C++20 concept this specialization is constrained on, not iterator_category,
        // which a view iterator returning by value reports as input.
        if constexpr (std::random_access_iterator<TIter>)
        {
            // In pieces the difference_type can hold, as the count may be wider (stamp_steps_t).
            constexpr auto most = static_cast<steps_type>((std::numeric_limits<difference_type>::max)());
            while (m_pos > 0)
            {
                const steps_type n = m_pos < most ? m_pos : most;
                m_internal -= static_cast<difference_type>(n);
                m_pos -= n;
            }
            while (m_pos < 0)
            {
                // Compared before negating: the type's minimum has no negative it can hold.
                const steps_type n = m_pos > -most ? -m_pos : most;
                m_internal += static_cast<difference_type>(n);
                m_pos += n;
            }
        }
        else
        {
            // Counted step by step: should one throw without having moved, the count is still where
            // the iterator is.
            for (; m_pos > 0; --m_pos) --m_internal;
            for (; m_pos < 0; ++m_pos) ++m_internal;
        }
    }

    /**
     * @lang{ZH}
     * 获取底层迭代器。
     *
     * @return 底层迭代器的副本
     * @endif
     *
     * @lang{EN}
     * Get the underlying iterator.
     *
     * @return A copy of the underlying iterator
     * @endif
     */
    [[nodiscard]] TIter internal() const { return m_internal; }
private:
    using steps_type = detail::stamp_steps_t<difference_type>;

    TIter      m_internal;
    steps_type m_pos;
};

/**
 * @lang{ZH}
 * 单趟、但能后退的迭代器（满足 `steppable_back`、不是双向迭代器）的 stamp_input_iterator 特化。
 *
 * 记下前进的步数，回滚时逐步调用底层迭代器的 `--`。与 `ichannel_iterator` 特化一样，后置 `++`
 * 不返回值，没有后置 `--`，也不声明 `iterator_category`：单趟迭代器的副本不保证还读得到原来的
 * 字符，本特化只满足 C++20 的 `std::input_iterator`。
 *
 * 回滚连退的步数等于净前进的步数，所以底层迭代器的 `--` 须能连续调用，一路退回到包装之后读过的
 * 任意位置（即 `steppable_back` 的语义要求）；只保证退一步的迭代器不满足。
 *
 * 移动赋值逐个成员移动，不判断自赋值：自移动赋值后的状态由底层迭代器决定。底层迭代器自移动后会丢掉
 * 内容的（如把读过的字符存在自己的 `std::vector` 里），本特化不支持自移动赋值，之后解引用或回滚会越界。
 *
 * @tparam TIter 底层迭代器类型
 * @endif
 *
 * @lang{EN}
 * stamp_input_iterator specialization for single-pass iterators that can step back
 * (`steppable_back`, but not bidirectional).
 *
 * It counts the steps taken and rolls back by calling the underlying iterator's `--` step by
 * step. As in the `ichannel_iterator` specialization, post-increment returns nothing, there is
 * no post-decrement and no `iterator_category`: a copy of a single-pass iterator need not read
 * what it read before, so this specialization models only the C++20 `std::input_iterator`.
 *
 * A rollback steps back as many times as the net steps forward, so the underlying `--` must be
 * callable again and again, back to any position read since the wrapping (the semantic
 * requirement of `steppable_back`); an iterator that guarantees a single step back does not
 * qualify.
 *
 * Move assignment moves member by member, without checking for self-assignment: what a self-move
 * leaves is up to the underlying iterator. Over one that a self-move empties (one keeping the
 * characters read in a `std::vector` of its own, say), self-move-assignment is not supported:
 * dereferencing or rolling back afterwards goes out of bounds.
 *
 * @tparam TIter The underlying iterator type
 * @endif
 */
template <steppable_back TIter>
    requires (!std::bidirectional_iterator<TIter>)
struct stamp_input_iterator<TIter>
{
    explicit stamp_input_iterator(TIter internal)
        : m_internal(std::move(internal)) {}

    using value_type       = std::iter_value_t<TIter>;
    using difference_type  = std::iter_difference_t<TIter>;
    using iterator_concept = std::input_iterator_tag;

    [[nodiscard]] decltype(auto) operator*() const { return *m_internal; }

    stamp_input_iterator& operator++() { ++m_internal; ++m_pos; return *this; }
    void operator++(int) { ++(*this); }
    stamp_input_iterator& operator--() { --m_internal; --m_pos; return *this; }

    friend bool operator==(const stamp_input_iterator& a, const stamp_input_iterator& b)
        requires (std::equality_comparable<TIter>)
    { return a.m_internal == b.m_internal; }

    /**
     * @lang{ZH}
     * 与底层迭代器的哨兵比较，转交给底层迭代器自己的 `==`（同双向特化，也同样是成员函数）。
     * @endif
     *
     * @lang{EN}
     * Compares with a sentinel of the underlying iterator, handing it to that iterator's own
     * `==` (as in the bidirectional specialization, and a member for the same reason).
     * @endif
     */
    template <typename TSent>
        requires (!std::same_as<TSent, stamp_input_iterator> && std::sentinel_for<TSent, TIter>)
    bool operator==(const TSent& s) const { return m_internal == s; }

    /**
     * @lang{ZH}
     * 回滚到初始位置：按记下的步数逐步调用底层迭代器的 `--`（或 `++`）。
     * @endif
     *
     * @lang{EN}
     * Rollback to the initial position, calling the underlying iterator's `--` (or `++`) once
     * for each step recorded.
     * @endif
     */
    void rollback()
    {
        // Step by step: std::ranges::advance takes a negative count from bidirectional iterators only.
        for (; m_pos > 0; --m_pos) --m_internal;
        for (; m_pos < 0; ++m_pos) ++m_internal;
    }

    /**
     * @lang{ZH}
     * 获取底层迭代器。
     *
     * @return 底层迭代器的副本
     * @endif
     *
     * @lang{EN}
     * Get the underlying iterator.
     *
     * @return A copy of the underlying iterator
     * @endif
     */
    [[nodiscard]] TIter internal() const { return m_internal; }
private:
    TIter                                   m_internal;
    detail::stamp_steps_t<difference_type>  m_pos = 0;
};

/**
 * @lang{ZH}
 * IOv2 ichannel_iterator 的 stamp_input_iterator 特化。
 *
 * 此特化专为 IOv2::ichannel_iterator 设计，不兼容 std::istreambuf_iterator。
 * 主要区别：
 *   1. IOv2 的 putbackc() 返回 void，绑定通道时不会因回退区域满而失败（回退区域不设上限，扩容时
 *      内存耗尽则抛出）；底层迭代器在末尾解引用后即解绑，此后不能再回退
 *   2. std::streambuf 的 sputbackc() 返回 int_type 且可能失败（有限的回退区域）
 *
 * 模板参数约束为 `specialization_of<ichannel_iterator>`，此特化仅匹配 IOv2::ichannel_iterator 的特化。
 *
 * 后置 `++` 不返回值，也没有后置 `--`：所有副本共用同一个通道，步进前复制的副本读到的
 * 已是步进后的字符。因此本特化只满足 C++20 的 `std::input_iterator`，不声明
 * `iterator_category`——C++17 的输入迭代器要求 `*it++` 可用。
 *
 * 通道是共用的，读取记录却是每个副本各一份：拷贝时连同记录一起拷贝。因此同一段读取只能经
 * 其中一个副本 `rollback()`，两个都回滚则字符放回两次；以 `internal()` 另建的内层戳须先于外层
 * 回滚，否则放回的字符次序颠倒。
 *
 * @tparam TIter 必须是 IOv2::ichannel_iterator 的特化
 * @endif
 *
 * @lang{EN}
 * stamp_input_iterator specialization for IOv2 ichannel_iterator.
 *
 * This specialization is designed specifically for IOv2::ichannel_iterator
 * and is NOT compatible with std::istreambuf_iterator. Key differences:
 *   1. IOv2's putbackc() returns void and, while bound to a channel, never fails for a full
 *      putback area (it is unbounded, and growing it throws if memory runs out); an
 *      underlying iterator dereferenced at the end unbinds, and cannot put back after that
 *   2. std::streambuf's sputbackc() returns int_type and may fail (limited putback area)
 *
 * The template parameter is constrained by `specialization_of<ichannel_iterator>`, so this
 * specialization only matches specializations of IOv2::ichannel_iterator.
 *
 * Post-increment returns nothing, and there is no post-decrement: every copy shares the one
 * channel, so a copy taken before a step reads the character after it. This specialization
 * therefore models only the C++20 `std::input_iterator` and declares no `iterator_category`,
 * since a C++17 input iterator must support `*it++`.
 *
 * The channel is shared, but the record of what was read is each copy's own: a copy takes the
 * record along. So a stretch of reading may be rolled back through one of the copies only, as
 * rolling back two puts the characters back twice; and an inner stamp built from `internal()`
 * has to be rolled back before the outer one, or the characters go back out of order.
 *
 * @tparam TIter Must be a specialization of IOv2::ichannel_iterator
 * @endif
 */
template <specialization_of<ichannel_iterator> TIter>
struct stamp_input_iterator<TIter>
{
    stamp_input_iterator()
        : m_internal() {}

    explicit stamp_input_iterator(TIter internal)
        : m_internal(std::move(internal)) {}

    stamp_input_iterator(std::default_sentinel_t)
        : m_internal() {}

    stamp_input_iterator(const stamp_input_iterator&) = default;
    stamp_input_iterator(stamp_input_iterator&&) noexcept = default;

    // Not defaulted: member by member it took the other channel first and then copied the
    // record, so an allocation failing in the copy left this iterator on the other channel with
    // part of the other record, and what it had read from its own channel could no longer be
    // put back. Copied whole first, then moved in without a throw, it is left as it was.
    stamp_input_iterator& operator=(const stamp_input_iterator& val)
    {
        stamp_input_iterator copy(val);
        *this = std::move(copy);
        return *this;
    }

    // Not defaulted: a self-move would empty the record, and rollback() would then put nothing
    // back. Self-move changes nothing, as for every IOv2 type with state of its own.
    stamp_input_iterator& operator=(stamp_input_iterator&& val) noexcept
    {
        if (this != &val)
        {
            m_internal = std::move(val.m_internal);
            m_rec = std::move(val.m_rec);
        }
        return *this;
    }
    ~stamp_input_iterator() = default;

    using value_type        = typename TIter::value_type;
    using difference_type   = typename TIter::difference_type;
    using iterator_concept  = std::input_iterator_tag;

    [[nodiscard]] auto operator*() const { return *m_internal; }
    [[nodiscard]] auto operator->() const
    {
        return m_internal.operator->();
    }

    stamp_input_iterator& operator++()
    {
        m_rec.push_front(*m_internal);
        ++m_internal;
        return *this;
    }
    void operator++(int) { ++(*this); }

    stamp_input_iterator& operator--()
    {
        if (m_rec.empty())
            throw std::runtime_error("stamp_input_iterator fail, cannot move backward");

        m_internal.putbackc(m_rec.front());
        m_rec.pop_front();
        return *this;
    }

    friend bool operator==(const stamp_input_iterator& a, const stamp_input_iterator& b) { return a.m_internal == b.m_internal; }

    /**
     * @lang{ZH}
     * 与底层迭代器的哨兵比较，转交给底层迭代器自己的 `==`（同双向特化，也同样是成员函数）。
     * @endif
     *
     * @lang{EN}
     * Compares with a sentinel of the underlying iterator, handing it to that iterator's own
     * `==` (as in the bidirectional specialization, and a member for the same reason).
     * @endif
     */
    template <typename TSent>
        requires (!std::same_as<TSent, stamp_input_iterator> && std::sentinel_for<TSent, TIter>)
    bool operator==(const TSent& s) const { return m_internal == s; }

    /**
     * @lang{ZH}
     * 回滚到初始位置。
     *
     * 将所有记录的字符放回通道。某个字符压回时抛出（如通道的压回区扩容时内存耗尽），已压回的
     * 留在通道里，其余（较早读的）仍在记录中；再调用一次可接着压回。此时丢弃本迭代器，输入就从
     * 已读部分中间接着读，较早读的那一段丢失。
     * @endif
     *
     * @lang{EN}
     * Rollback to the initial position.
     *
     * Puts back all recorded characters to the channel. If putting one back throws (say, the
     * channel's putback area running out of memory as it grows), the ones already back stay in
     * the channel and the rest, read earlier, stay in the record, and calling this again
     * carries on. Dropping this iterator then makes the input resume partway into what was
     * read, the part read earlier being lost.
     * @endif
     */
    void rollback()
    {
        while (!m_rec.empty())
        {
            m_internal.putbackc(m_rec.front());
            m_rec.pop_front();
        }
    }

    /**
     * @lang{ZH}
     * 获取底层迭代器。
     *
     * @return 底层迭代器的副本
     * @endif
     *
     * @lang{EN}
     * Get the underlying iterator.
     *
     * @return A copy of the underlying iterator
     * @endif
     */
    [[nodiscard]] TIter internal() const { return m_internal; }
private:
    TIter m_internal;
    std::forward_list<value_type> m_rec;
};

/// @cond INTERNAL
template <typename TIter>
stamp_input_iterator(TIter) -> stamp_input_iterator<std::remove_reference_t<TIter>>;

template <typename TIter>
stamp_input_iterator(stamp_input_iterator<TIter>&) -> stamp_input_iterator<TIter>;
/// @endcond
}
