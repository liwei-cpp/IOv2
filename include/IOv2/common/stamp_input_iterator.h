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

#include <compare>
#include <forward_list>
#include <iterator>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace IOv2
{
/**
 * @lang{ZH}
 * stamp_input_iterator 的前向声明。
 *
 * @tparam TIter 底层迭代器类型
 * @endif
 *
 * @lang{EN}
 * Forward declaration of stamp_input_iterator.
 *
 * @tparam TIter The underlying iterator type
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

    stamp_input_iterator(std::default_sentinel_t)
        : m_internal()
        , m_pos(0) {}

    stamp_input_iterator(const stamp_input_iterator&) = default;
    stamp_input_iterator& operator=(const stamp_input_iterator&) = default;

    stamp_input_iterator(stamp_input_iterator&& val) noexcept
        : m_internal(std::move(val.m_internal))
        , m_pos(val.m_pos)
    {
        val.m_pos = 0;
    }

    stamp_input_iterator& operator=(stamp_input_iterator&& val) noexcept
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
    // wrapper would be no bidirectional iterator itself. The C++17 category is still the
    // wrapped iterator's own.
    using value_type        = std::iter_value_t<TIter>;
    using difference_type   = std::iter_difference_t<TIter>;
    using pointer           = typename std::iterator_traits<TIter>::pointer;
    using reference         = std::iter_reference_t<TIter>;
    using iterator_category = typename std::iterator_traits<TIter>::iterator_category;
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
     * 将迭代器移动回创建时的位置。
     * @endif
     *
     * @lang{EN}
     * Rollback to the initial position.
     *
     * Moves the iterator back to the position when it was created.
     * @endif
     */
    void rollback()
    {
        // By the C++20 concept this specialization is constrained on: std::advance goes by
        // iterator_category, which a view iterator returning by value reports as input, and
        // does not take an integer-class difference.
        if (m_pos) std::ranges::advance(m_internal, -m_pos);
        m_pos = 0;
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
    TIter           m_internal;
    difference_type m_pos;
};

/**
 * @lang{ZH}
 * IOv2 ichannel_iterator 的 stamp_input_iterator 特化。
 *
 * 此特化专为 IOv2::ichannel_iterator 设计，不兼容 std::istreambuf_iterator。
 * 主要区别：
 *   1. IOv2 的 putbackc() 返回 void 且永不失败（回退区域不设上限）
 *   2. std::streambuf 的 sputbackc() 返回 int_type 且可能失败（有限的回退区域）
 *
 * ichannel_iterator 概念约束确保此特化仅匹配 IOv2::ichannel_iterator 类型。
 *
 * @tparam TIter 必须满足 is_ichannel_iterator（仅限 IOv2::ichannel_iterator）
 * @endif
 *
 * @lang{EN}
 * stamp_input_iterator specialization for IOv2 ichannel_iterator.
 *
 * This specialization is designed specifically for IOv2::ichannel_iterator
 * and is NOT compatible with std::istreambuf_iterator. Key differences:
 *   1. IOv2's putbackc() returns void and never fails (unbounded putback area)
 *   2. std::streambuf's sputbackc() returns int_type and may fail (limited putback area)
 *
 * The ichannel_iterator concept constraint ensures this specialization
 * only matches IOv2::ichannel_iterator types.
 *
 * @tparam TIter Must satisfy is_ichannel_iterator (IOv2::ichannel_iterator only)
 * @endif
 */
template <is_ichannel_iterator TIter>
struct stamp_input_iterator<TIter>
{
    stamp_input_iterator()
        : m_internal() {}

    explicit stamp_input_iterator(TIter internal)
        : m_internal(std::move(internal)) {}

    stamp_input_iterator(std::default_sentinel_t)
        : m_internal() {}

    stamp_input_iterator(const stamp_input_iterator&) = default;
    stamp_input_iterator& operator=(const stamp_input_iterator&) = default;
    stamp_input_iterator(stamp_input_iterator&&) noexcept = default;
    stamp_input_iterator& operator=(stamp_input_iterator&&) noexcept = default;
    ~stamp_input_iterator() = default;

    using value_type        = typename TIter::value_type;
    using difference_type   = typename TIter::difference_type;
    using iterator_category = typename std::iterator_traits<TIter>::iterator_category;
    using iterator_concept  = typename std::iterator_traits<TIter>::iterator_category;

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
    [[nodiscard]] stamp_input_iterator operator++(int) { stamp_input_iterator tmp = *this; ++(*this); return tmp; }

    stamp_input_iterator& operator--()
    {
        if (m_rec.empty())
            throw std::runtime_error("stamp_input_iterator fail, cannot move backward");

        m_internal.putbackc(m_rec.front());
        m_rec.pop_front();
        return *this;
    }
    [[nodiscard]] stamp_input_iterator operator--(int) { stamp_input_iterator tmp = *this; --(*this); return tmp; }

    friend bool operator==(const stamp_input_iterator& a, const stamp_input_iterator& b) { return a.m_internal == b.m_internal; }

    /**
     * @lang{ZH}
     * 回滚到初始位置。
     *
     * 将所有记录的字符放回通道。
     * @endif
     *
     * @lang{EN}
     * Rollback to the initial position.
     *
     * Puts back all recorded characters to the channel.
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

/**
 * @lang{ZH}
 * 检查类型 T 是否为 stamp_input_iterator 特化。
 *
 * @tparam T 要检查的类型
 * @endif
 *
 * @lang{EN}
 * Checks if type T is a stamp_input_iterator specialization.
 *
 * @tparam T The type to check
 * @endif
 */
template <typename T>
static constexpr bool is_stamp_input_iterator_v = false;

/// @cond INTERNAL
template <typename T>
static constexpr bool is_stamp_input_iterator_v<stamp_input_iterator<T>> = true;
/// @endcond
}
