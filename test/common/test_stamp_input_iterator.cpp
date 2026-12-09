// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

#include <IOv2/common/metafunctions.h>
#include <IOv2/common/stamp_input_iterator.h>
#include <IOv2/device/mem_device.h>
#include <IOv2/io/iochannel.h>
#include <IOv2/io/iochannel_iterator.h>

#include <gtest/gtest.h>

#include <compare>
#include <cstddef>
#include <iterator>
#include <list>
#include <ranges>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using namespace IOv2;

namespace
{
    struct TestPoint
    {
        int x;
        int y;
    };
}

TEST(StampInputIterator, Basic)
{
    std::vector<TestPoint> points = {{1, 2}, {3, 4}};
    IOv2::stamp_input_iterator it(points.begin());

    EXPECT_EQ(it->x, 1);
    EXPECT_EQ(it->y, 2);

    ++it;
    EXPECT_EQ(it->x, 3);
    EXPECT_EQ(it->y, 4);

    it.rollback();
    EXPECT_EQ(it->x, 1);
}

TEST(StampInputIterator, IchannelArrowOperator)
{
    IOv2::mem_device dev("abc");
    IOv2::ichannel buf(dev);
    IOv2::ichannel_iterator is_it(buf);
    IOv2::stamp_input_iterator s_it(is_it);

    char c = *s_it;
    EXPECT_EQ(c, 'a');

    // Testing operator-> if possible (ichannel_iterator usually points to char)
    // Here we just ensure it compiles and behaves correctly
    EXPECT_EQ(*(s_it.operator->()), 'a');
}

TEST(StampInputIterator, RawPointer)
{
    TestPoint points[] = {{10, 20}, {30, 40}};
    IOv2::stamp_input_iterator it(&points[0]);

    EXPECT_EQ(it->x, 10);
    EXPECT_EQ(it->y, 20);

    ++it;
    EXPECT_EQ(it->x, 30);
    EXPECT_EQ(it->y, 40);
}

TEST(StampInputIterator, MoveConstruction)
{
    std::vector<int> vec = {1, 2, 3, 4};
    IOv2::stamp_input_iterator it1(vec.begin());
    ++it1;
    ++it1; // m_pos = 2

    auto it2 = std::move(it1);
    // it1.m_pos should be 0 now
    it1.rollback(); // Should be no-op

    it2.rollback();
    EXPECT_EQ(*it2, 1);
}

TEST(StampInputIterator, MoveAssignment)
{
    std::vector<int> vec = {1, 2, 3, 4};
    IOv2::stamp_input_iterator it1(vec.begin());
    ++it1;
    ++it1; // m_pos = 2

    auto it3 = IOv2::stamp_input_iterator(vec.begin());
    it3 = std::move(it1);

    it1.rollback(); // Should be no-op
    it3.rollback();
    EXPECT_EQ(*it3, 1);
}

TEST(StampInputIterator, SelfMoveAssignment)
{
    std::vector<int> vec = {1, 2, 3, 4};
    IOv2::stamp_input_iterator it1(vec.begin());
    ++it1; // m_pos = 1

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wself-move"
#endif
    it1 = std::move(it1);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
    EXPECT_EQ(*it1, 2);
    it1.rollback();
    EXPECT_EQ(*it1, 1);
}

TEST(StampInputIterator, IchannelMoveConstruction)
{
    IOv2::mem_device dev("abc");
    IOv2::ichannel buf(dev);
    IOv2::ichannel_iterator is_it(buf);
    IOv2::stamp_input_iterator s_it1(is_it);

    ++s_it1;
    ++s_it1; // m_rec has 2 elements

    auto s_it2 = std::move(s_it1);
    s_it1.rollback(); // Should be no-op as m_rec is empty

    s_it2.rollback();
    EXPECT_EQ(*s_it2, 'a');
}

TEST(StampInputIterator, ArithmeticAndComparisons)
{
    std::vector<int> vec = {1, 2, 3, 4, 5};
    IOv2::stamp_input_iterator it1(vec.begin());
    IOv2::stamp_input_iterator it2(vec.begin());

    EXPECT_EQ(it1, it2);
    EXPECT_FALSE(it1 != it2);

    (void)it1++;
    EXPECT_EQ(*it1, 2);
    EXPECT_NE(it1, it2);
    EXPECT_GT(it1, it2);
    EXPECT_GE(it1, it2);
    EXPECT_LT(it2, it1);
    EXPECT_LE(it2, it1);

    it1 += 2;
    EXPECT_EQ(*it1, 4);

    it1 -= 1;
    EXPECT_EQ(*it1, 3);

    auto it3 = it1 + 1;
    EXPECT_EQ(*it3, 4);

    auto it4 = 1 + it1;
    EXPECT_EQ(*it4, 4);

    auto it5 = it1 - 1;
    EXPECT_EQ(*it5, 2);

    EXPECT_EQ(it1 - it2, 2);

    EXPECT_EQ(it1[1], 4);

    (void)it1--;
    EXPECT_EQ(*it1, 2);

    it1.rollback();
    EXPECT_EQ(*it1, 1);

    EXPECT_EQ(it1.internal(), vec.begin());
}

TEST(StampInputIterator, IchannelSteppingBack)
{
    IOv2::mem_device dev("abc");
    IOv2::ichannel buf(dev);
    IOv2::ichannel_iterator is_it(buf);
    IOv2::stamp_input_iterator s_it(is_it);

    (void)s_it++;
    (void)s_it++;
    EXPECT_EQ(*s_it, 'c');

    --s_it;
    EXPECT_EQ(*s_it, 'b');

    (void)s_it--;
    EXPECT_EQ(*s_it, 'a');

    // Already at the oldest recorded position, so there is nothing to step to.
    EXPECT_THROW(--s_it, std::runtime_error);

    (void)s_it++;
    s_it.rollback();
    EXPECT_EQ(*s_it, 'a');
}

TEST(StampInputIterator, Constructors)
{
    IOv2::stamp_input_iterator<std::vector<int>::iterator> it_default;
    // it_default is default initialized, internal iterator is value initialized.

    IOv2::stamp_input_iterator<std::vector<int>::iterator> it_sentinel{std::default_sentinel};
    // Similar to default

    std::vector<int> vec = {1};
    IOv2::stamp_input_iterator it(vec.begin());
    IOv2::stamp_input_iterator it_copy(it);
    EXPECT_EQ(it_copy, it);

    IOv2::stamp_input_iterator it_assign = it;
    EXPECT_EQ(it_assign, it);

    // Test traits
    EXPECT_TRUE(is_stamp_input_iterator_v<decltype(it)>);
    EXPECT_FALSE(is_stamp_input_iterator_v<int>);
}

TEST(StampInputIterator, IchannelRollbackAndInternal)
{
    IOv2::mem_device dev("abc");
    IOv2::ichannel buf(dev);
    IOv2::ichannel_iterator is_it(buf);
    IOv2::stamp_input_iterator s_it(is_it);

    // rollback when empty
    s_it.rollback();
    EXPECT_EQ(*s_it, 'a');

    EXPECT_EQ(s_it.internal(), is_it);

    IOv2::stamp_input_iterator s_it2(is_it);
    s_it2 = std::move(s_it);
    EXPECT_EQ(*s_it2, 'a');
}

TEST(StampInputIterator, CategoryConsistency)
{
    IOv2::mem_device dev("abc");
    IOv2::ichannel buf(dev);
    IOv2::ichannel_iterator raw(buf);
    IOv2::stamp_input_iterator s_it(raw);

    using raw_t   = decltype(raw);
    using stamp_t = decltype(s_it);

    // Both tags are stated, and both report the wrapped iterator's category. Leaving them
    // unstated is not neutral: iterator_traits would synthesize input_iterator_tag while
    // ITER_CONCEPT, finding no member, falls back to random_access_iterator_tag -- the
    // C++20 concepts would then call this type bidirectional while the C++17 traits call
    // it input, and an algorithm dispatching on the latter takes the wrong branch.
    static_assert(std::is_same_v<std::iterator_traits<stamp_t>::iterator_category,
                                 std::input_iterator_tag>);
    static_assert(std::input_iterator<stamp_t>);
    static_assert(!std::forward_iterator<stamp_t>);
    static_assert(!std::bidirectional_iterator<stamp_t>);

    // It steps back all the same, which is what steppable_back names.
    static_assert(IOv2::steppable_back<stamp_t>);
    static_assert(!IOv2::steppable_back<raw_t>);              // ichannel_iterator has no --
    static_assert(IOv2::steppable_back<std::string::iterator>); // bidirectional is subsumed

    ++s_it;
    ++s_it;
    EXPECT_EQ(*s_it, 'c');
    --s_it;
    EXPECT_EQ(*s_it, 'b');
    --s_it;
    EXPECT_EQ(*s_it, 'a');
}

namespace
{
    // A random access iterator written in the C++17 style: the four relational operators and
    // no <=>.
    struct legacy_ra_iter
    {
        using value_type        = char;
        using difference_type   = std::ptrdiff_t;
        using pointer           = const char*;
        using reference         = const char&;
        using iterator_category = std::random_access_iterator_tag;

        const char* p = nullptr;

        reference operator*() const { return *p; }
        pointer operator->() const { return p; }
        reference operator[](difference_type n) const { return p[n]; }
        legacy_ra_iter& operator++() { ++p; return *this; }
        legacy_ra_iter operator++(int) { legacy_ra_iter tmp = *this; ++p; return tmp; }
        legacy_ra_iter& operator--() { --p; return *this; }
        legacy_ra_iter operator--(int) { legacy_ra_iter tmp = *this; --p; return tmp; }
        legacy_ra_iter& operator+=(difference_type n) { p += n; return *this; }
        legacy_ra_iter& operator-=(difference_type n) { p -= n; return *this; }
        friend legacy_ra_iter operator+(legacy_ra_iter a, difference_type n) { return a += n; }
        friend legacy_ra_iter operator+(difference_type n, legacy_ra_iter a) { return a += n; }
        friend legacy_ra_iter operator-(legacy_ra_iter a, difference_type n) { return a -= n; }
        friend difference_type operator-(legacy_ra_iter a, legacy_ra_iter b) { return a.p - b.p; }
        friend bool operator==(legacy_ra_iter a, legacy_ra_iter b) { return a.p == b.p; }
        friend bool operator<(legacy_ra_iter a, legacy_ra_iter b) { return a.p < b.p; }
        friend bool operator>(legacy_ra_iter a, legacy_ra_iter b) { return a.p > b.p; }
        friend bool operator<=(legacy_ra_iter a, legacy_ra_iter b) { return a.p <= b.p; }
        friend bool operator>=(legacy_ra_iter a, legacy_ra_iter b) { return a.p >= b.p; }
    };
    static_assert(std::random_access_iterator<legacy_ra_iter>);
    static_assert(!std::three_way_comparable<legacy_ra_iter>);
}

// Wrapping a view iterator returning by value keeps it what the C++20 concept says it is. The
// wrapper used to take its tag from the C++17 category alone (input), so it was no
// bidirectional iterator, and rollback() went through std::advance by that category.
TEST(StampInputIterator, AViewIteratorReturningByValueStaysBidirectionalWrapped)
{
    const auto by_value = [](char c) { return c; };

    const std::string str = "abc";
    const auto over_string = str | std::views::transform(by_value);
    using string_stamp = IOv2::stamp_input_iterator<decltype(over_string.begin())>;
    static_assert(std::is_same_v<string_stamp::iterator_concept, std::random_access_iterator_tag>);
    static_assert(std::is_same_v<string_stamp::iterator_category, std::input_iterator_tag>);
    static_assert(std::random_access_iterator<string_stamp>);

    const std::list<char> lst(str.begin(), str.end());
    const auto over_list = lst | std::views::transform(by_value);
    using list_stamp = IOv2::stamp_input_iterator<decltype(over_list.begin())>;
    static_assert(std::is_same_v<list_stamp::iterator_concept, std::bidirectional_iterator_tag>);
    static_assert(std::is_same_v<list_stamp::iterator_category, std::input_iterator_tag>);
    static_assert(std::bidirectional_iterator<list_stamp>);
    static_assert(!std::random_access_iterator<list_stamp>);

    // A copy reads on by itself, as a multi-pass iterator's does.
    list_stamp a(over_list.begin());
    list_stamp b = a;
    ++b;
    EXPECT_EQ(*a, 'a');
    EXPECT_EQ(*b, 'b');
    EXPECT_FALSE(a == b);
    b.rollback();
    EXPECT_TRUE(a == b);
}

// A random access iterator with the four relational operators and no <=> could not be ordered
// through the wrapper: its <=> was deduced from the wrapped iterator's, a hard error wherever
// the wrapper's ordering was asked, std::random_access_iterator among them.
TEST(StampInputIterator, ARandomAccessIteratorWithoutThreeWayComparisonIsOrdered)
{
    using stamp_t = IOv2::stamp_input_iterator<legacy_ra_iter>;
    static_assert(std::random_access_iterator<stamp_t>);
    static_assert(std::totally_ordered<stamp_t>);

    const std::string str = "abc";
    stamp_t a(legacy_ra_iter{str.data()});
    stamp_t b = a + 2;
    const legacy_ra_iter base{str.data()};
    EXPECT_TRUE(b.internal() == base + 2);
    EXPECT_TRUE(b.internal() == 2 + base);
    EXPECT_TRUE((b - 1).internal() == base + 2 - 1);
    EXPECT_TRUE(a < b);
    EXPECT_TRUE(b > a);
    EXPECT_TRUE(a <= b);
    EXPECT_TRUE(a <= a);
    EXPECT_FALSE(a >= b);
    EXPECT_EQ(b - a, 2);
    EXPECT_EQ(*b, 'c');
    b.rollback();
    EXPECT_TRUE(a == b);

    // One with <=> keeps it.
    using pointer_stamp = IOv2::stamp_input_iterator<const char*>;
    static_assert(std::three_way_comparable<pointer_stamp>);
    EXPECT_TRUE(pointer_stamp(str.data()) <=> pointer_stamp(str.data() + 1) < 0);
}
