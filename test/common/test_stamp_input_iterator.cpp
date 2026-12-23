// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

#include <IOv2/common/metafunctions.h>
#include <IOv2/common/stamp_input_iterator.h>
#include <IOv2/device/mem_device.h>
#include <IOv2/io/iochannel.h>
#include <IOv2/io/iochannel_iterator.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <compare>
#include <cstddef>
#include <iterator>
#include <limits>
#include <list>
#include <optional>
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

    // A bidirectional iterator that keeps its own end, as counted_iterator does, and equals
    // std::default_sentinel only there. Value-initialized, it is at no end at all.
    struct bounded_iter
    {
        using value_type        = char;
        using difference_type   = std::ptrdiff_t;
        using iterator_category = std::bidirectional_iterator_tag;
        using reference         = const char&;
        using pointer           = const char*;

        const char* p   = nullptr;
        const char* end = nullptr;

        const char& operator*() const { return *p; }
        bounded_iter& operator++() { ++p; return *this; }
        bounded_iter operator++(int) { bounded_iter tmp = *this; ++p; return tmp; }
        bounded_iter& operator--() { --p; return *this; }
        bounded_iter operator--(int) { bounded_iter tmp = *this; --p; return tmp; }

        bool operator==(const bounded_iter&) const = default;
        friend bool operator==(const bounded_iter& a, std::default_sentinel_t) { return a.p == a.end; }
    };
    static_assert(std::bidirectional_iterator<bounded_iter>);

    // Single-pass, yet it can step back: post-increment returns nothing, there is no
    // post-decrement, and two of them cannot be compared -- only the end can be recognised.
    struct step_back_iter
    {
        using value_type       = char;
        using difference_type  = std::ptrdiff_t;
        using iterator_concept = std::input_iterator_tag;

        const char* p   = nullptr;
        const char* end = nullptr;

        char operator*() const { return *p; }
        step_back_iter& operator++() { ++p; return *this; }
        void operator++(int) { ++p; }
        step_back_iter& operator--() { --p; return *this; }

        friend bool operator==(const step_back_iter& a, std::default_sentinel_t) { return a.p == a.end; }
    };
    static_assert(IOv2::steppable_back<step_back_iter>);
    static_assert(!std::bidirectional_iterator<step_back_iter>);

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

    // Random access to C++17, whose a[n] need only convert to the reference, and bidirectional
    // to C++20, whose j[n] has to be the reference itself.
    struct cpp17_only_ra_iter
    {
        using value_type        = char;
        using difference_type   = std::ptrdiff_t;
        using pointer           = const char*;
        using reference         = const char&;
        using iterator_category = std::random_access_iterator_tag;

        const char* p = nullptr;

        reference operator*() const { return *p; }
        pointer operator->() const { return p; }
        value_type operator[](difference_type n) const { return p[n]; }
        cpp17_only_ra_iter& operator++() { ++p; return *this; }
        cpp17_only_ra_iter operator++(int) { cpp17_only_ra_iter tmp = *this; ++p; return tmp; }
        cpp17_only_ra_iter& operator--() { --p; return *this; }
        cpp17_only_ra_iter operator--(int) { cpp17_only_ra_iter tmp = *this; --p; return tmp; }
        cpp17_only_ra_iter& operator+=(difference_type n) { p += n; return *this; }
        cpp17_only_ra_iter& operator-=(difference_type n) { p -= n; return *this; }
        friend cpp17_only_ra_iter operator+(cpp17_only_ra_iter a, difference_type n) { return a += n; }
        friend cpp17_only_ra_iter operator+(difference_type n, cpp17_only_ra_iter a) { return a += n; }
        friend cpp17_only_ra_iter operator-(cpp17_only_ra_iter a, difference_type n) { return a -= n; }
        friend difference_type operator-(cpp17_only_ra_iter a, cpp17_only_ra_iter b) { return a.p - b.p; }
        friend bool operator==(cpp17_only_ra_iter a, cpp17_only_ra_iter b) { return a.p == b.p; }
        friend auto operator<=>(cpp17_only_ra_iter a, cpp17_only_ra_iter b) { return a.p <=> b.p; }
    };
    static_assert(std::bidirectional_iterator<cpp17_only_ra_iter>);
    static_assert(!std::random_access_iterator<cpp17_only_ra_iter>);

    // A bidirectional iterator whose copy throws while armed and which has no move of its own,
    // so moving it copies.
    struct throwing_copy_iter
    {
        using value_type        = char;
        using difference_type   = std::ptrdiff_t;
        using iterator_category = std::bidirectional_iterator_tag;
        using reference         = const char&;
        using pointer           = const char*;

        static inline bool armed = false;
        const char* p = nullptr;

        throwing_copy_iter() = default;
        explicit throwing_copy_iter(const char* q) : p(q) {}
        throwing_copy_iter(const throwing_copy_iter& o) : p(o.p)
        {
            if (armed)
                throw std::runtime_error("copy");
        }
        throwing_copy_iter& operator=(const throwing_copy_iter& o)
        {
            if (armed)
                throw std::runtime_error("copy");
            p = o.p;
            return *this;
        }
        ~throwing_copy_iter() = default;

        const char& operator*() const { return *p; }
        throwing_copy_iter& operator++() { ++p; return *this; }
        throwing_copy_iter operator++(int) { throwing_copy_iter tmp = *this; ++p; return tmp; }
        throwing_copy_iter& operator--() { --p; return *this; }
        throwing_copy_iter operator--(int) { throwing_copy_iter tmp = *this; --p; return tmp; }
        bool operator==(const throwing_copy_iter& o) const { return p == o.p; }
    };
    static_assert(std::bidirectional_iterator<throwing_copy_iter>);
    static_assert(!std::is_nothrow_move_constructible_v<throwing_copy_iter>);
    static_assert(!std::is_nothrow_move_assignable_v<throwing_copy_iter>);

    template <typename T>
    concept post_decrementable = requires (T i) { i--; };

    template <typename T>
    concept has_cpp17_category = requires { typename std::iterator_traits<T>::iterator_category; };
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

    ++s_it;
    ++s_it;
    EXPECT_EQ(*s_it, 'c');

    --s_it;
    EXPECT_EQ(*s_it, 'b');

    --s_it;
    EXPECT_EQ(*s_it, 'a');

    // Already at the oldest recorded position, so there is nothing to step to.
    EXPECT_THROW(--s_it, std::runtime_error);

    ++s_it;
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
    EXPECT_TRUE((IOv2::is_specialization_of<decltype(it), IOv2::stamp_input_iterator>));
    EXPECT_FALSE((IOv2::is_specialization_of<int, IOv2::stamp_input_iterator>));
}

// A sentinel goes to the wrapped iterator's own ==. Converted into a wrapper first, as it used
// to be, std::default_sentinel became a value-initialized iterator, which is no end for
// bounded_iter and outside counted_iterator's same-sequence precondition.
TEST(StampInputIterator, ASentinelIsJudgedByTheWrappedIterator)
{
    const char text[] = "ab";

    IOv2::stamp_input_iterator b(bounded_iter{text, text + 2});
    static_assert(std::sentinel_for<std::default_sentinel_t, decltype(b)>);
    EXPECT_TRUE(b != std::default_sentinel);
    ++b;
    ++b;
    EXPECT_TRUE(b == std::default_sentinel);
    EXPECT_TRUE(std::default_sentinel == b);
    b.rollback();
    EXPECT_TRUE(b != std::default_sentinel);
    EXPECT_EQ(*b, 'a');

    IOv2::stamp_input_iterator c(std::counted_iterator(text, 2));
    EXPECT_TRUE(c != std::default_sentinel);
    ++c;
    ++c;
    EXPECT_TRUE(c == std::default_sentinel);

    // An end iterator of the wrapped type, and any other sentinel it accepts, work alike.
    std::vector<int> vec = {1};
    IOv2::stamp_input_iterator v(vec.begin());
    static_assert(std::sentinel_for<std::vector<int>::iterator, decltype(v)>);
    static_assert(std::sentinel_for<std::unreachable_sentinel_t, decltype(v)>);
    // A vector iterator does not take std::default_sentinel, so neither does the wrapper: once
    // it was converted into a value-initialized wrapper and compared with that.
    static_assert(!std::sentinel_for<std::default_sentinel_t, decltype(v)>);
    static_assert(!std::convertible_to<std::default_sentinel_t, decltype(v)>);
    EXPECT_TRUE(v != vec.end());
    ++v;
    EXPECT_TRUE(v == vec.end());
    EXPECT_TRUE(v != std::unreachable_sentinel);

    IOv2::mem_device dev("a");
    IOv2::ichannel buf(dev);
    IOv2::ichannel_iterator raw(buf);
    IOv2::stamp_input_iterator ch(raw);
    using raw_t = decltype(raw);
    static_assert(std::sentinel_for<raw_t, decltype(ch)>);
    EXPECT_TRUE(ch != std::default_sentinel);
    EXPECT_TRUE(ch != raw_t{});
    ++ch;
    EXPECT_TRUE(ch == std::default_sentinel);
    EXPECT_TRUE(ch == raw_t{});
}

// The comparison with a sentinel was a hidden friend template, which ADL brings into comparing
// any type with a wrapper as a template argument: there TSent was deduced as that type, and
// sentinel_for<that type, TIter> came back to the same comparison, a constraint depending on
// itself that g++ and clang reject as a hard error. A vector of wrappers could not be filled or
// walked, nor a reverse_iterator or an optional of one compared. It is a member now.
TEST(StampInputIterator, AContainerOrAdaptorOfWrappersCompiles)
{
    int a[4] = {1, 2, 3, 4};
    using W = IOv2::stamp_input_iterator<int*>;
    static_assert(std::equality_comparable<std::vector<W>::iterator>);
    static_assert(std::equality_comparable<std::reverse_iterator<W>>);
    static_assert(std::random_access_iterator<std::reverse_iterator<W>>);
    static_assert(std::equality_comparable<std::move_iterator<W>>);
    static_assert(std::equality_comparable<std::optional<W>>);

    std::vector<W> v;
    for (int* p = a; p != a + 4; ++p)
        v.push_back(W(p));
    int sum = 0;
    for (const W& w : v)
        sum += *w;
    EXPECT_EQ(sum, 10);
    EXPECT_EQ(std::find(v.begin(), v.end(), W(a + 2)), v.begin() + 2);

    const std::reverse_iterator<W> rb{W(a + 4)}, re{W(a)};
    EXPECT_EQ(*rb, 4);
    EXPECT_EQ(std::ranges::distance(rb, re), 4);
    EXPECT_TRUE(rb != re);
    EXPECT_TRUE(std::optional<W>(W(a)) != std::optional<W>());
    // The member still takes a sentinel on either side.
    EXPECT_TRUE(W(a + 4) == a + 4);
    EXPECT_TRUE(a + 4 == W(a + 4));

    // The single-pass specializations: one wrapping a steppable_back iterator, and the
    // ichannel_iterator one.
    const std::string str = "ab";
    using S = IOv2::stamp_input_iterator<step_back_iter>;
    std::vector<S> sv;
    sv.push_back(S(step_back_iter{str.data(), str.data() + str.size()}));
    for (const S& s : sv)
        EXPECT_EQ(*s, 'a');
    EXPECT_TRUE(sv.front() != std::default_sentinel);

    IOv2::mem_device dev("x");
    IOv2::ichannel buf(dev);
    using C = IOv2::stamp_input_iterator<IOv2::ichannel_iterator<IOv2::ichannel<IOv2::mem_device<char>, char>>>;
    static_assert(std::equality_comparable<std::vector<C>::iterator>);
    static_assert(std::equality_comparable<std::optional<C>>);
    std::vector<C> cv;
    cv.push_back(C(IOv2::ichannel_iterator(buf)));
    for (const C& c : cv)
        EXPECT_EQ(*c, 'x');
    EXPECT_TRUE(std::optional<C>(cv.front()) != std::optional<C>());
    EXPECT_TRUE(std::default_sentinel != cv.front());
}

// A view iterator returning by value is bidirectional (here random access) by the C++20
// concept, but reports input as its C++17 category. Going by the latter, std::advance left it
// where it stood instead of stepping back.
TEST(StampInputIterator, RollbackStepsBackAViewIteratorReturningByValue)
{
    const auto by_value = [](char c) { return c; };

    const std::string str = "abc";
    const auto over_string = str | std::views::transform(by_value);
    using string_it = decltype(over_string.begin());
    static_assert(std::is_same_v<std::iterator_traits<string_it>::iterator_category,
                                 std::input_iterator_tag>);
    static_assert(std::random_access_iterator<string_it>);

    IOv2::stamp_input_iterator s(over_string.begin());
    ++s;
    ++s;
    s.rollback();
    EXPECT_TRUE(s.internal() == over_string.begin());
    EXPECT_EQ(*s, 'a');

    // Bidirectional but not random access: stepping back goes through -- instead of -=.
    const std::list<char> lst(str.begin(), str.end());
    const auto over_list = lst | std::views::transform(by_value);
    IOv2::stamp_input_iterator l(over_list.begin());
    ++l;
    ++l;
    l.rollback();
    EXPECT_TRUE(l.internal() == over_list.begin());
    EXPECT_EQ(*l, 'a');
}

// Wrapping a view iterator returning by value keeps it what the C++20 concept says it is. The
// wrapper used to take its tag from the C++17 category alone (input), so it was no
// bidirectional iterator: %EY failed through it and step_back judged it unable to go back.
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

// An iterator random access to C++17 and bidirectional to C++20 was wrapped as random access by
// its category, while the wrapper's random-access operations go by the C++20 concept: the
// standard algorithms dispatching on the category -- std::distance, std::advance, std::next,
// std::lower_bound -- called a - or a += it lacks, and did not compile. Its category is
// bidirectional now, as its concept is.
TEST(StampInputIterator, AnIteratorRandomAccessToCpp17AloneIsBidirectionalWrapped)
{
    using stamp_t = IOv2::stamp_input_iterator<cpp17_only_ra_iter>;
    static_assert(std::is_same_v<stamp_t::iterator_category, std::bidirectional_iterator_tag>);
    static_assert(std::is_same_v<stamp_t::iterator_concept, std::bidirectional_iterator_tag>);
    static_assert(std::bidirectional_iterator<stamp_t>);

    // Where both say random access, or C++17 says less, the wrapped iterator's category stays.
    static_assert(std::is_same_v<IOv2::stamp_input_iterator<legacy_ra_iter>::iterator_category,
                                 std::random_access_iterator_tag>);
    static_assert(std::is_same_v<IOv2::stamp_input_iterator<const char*>::iterator_category,
                                 std::iterator_traits<const char*>::iterator_category>);
    static_assert(std::is_same_v<IOv2::stamp_input_iterator<bounded_iter>::iterator_category,
                                 std::bidirectional_iterator_tag>);

    // What the C++17 category promises, the iterator itself does.
    const std::string str = "abc";
    const cpp17_only_ra_iter raw{str.data()};
    EXPECT_EQ((raw + 2)[0], 'c');
    EXPECT_EQ(*(1 + raw), 'b');
    EXPECT_EQ(*((raw + 3) - 1), 'c');
    EXPECT_EQ((raw + 3) - raw, 3);
    EXPECT_TRUE(raw < raw + 1);

    const stamp_t b(cpp17_only_ra_iter{str.data()});
    const stamp_t e(cpp17_only_ra_iter{str.data() + str.size()});
    EXPECT_EQ(std::distance(b, e), 3);
    EXPECT_EQ(std::ranges::distance(b, e), 3);
    EXPECT_EQ(*std::next(b, 2), 'c');
    stamp_t it = b;
    std::advance(it, 1);
    EXPECT_EQ(*it, 'b');
    EXPECT_EQ(*std::lower_bound(b, e, 'b'), 'b');
    it.rollback();
    EXPECT_TRUE(it == b);
}

// The moves were noexcept whatever the wrapped iterator's were: one whose move may throw ended
// the process instead of handing the exception on, and std::vector and the like took the move
// for safe. They are noexcept as far as the wrapped iterator's are now.
TEST(StampInputIterator, AWrappedIteratorsThrowingMoveIsHandedOn)
{
    using stamp_t = IOv2::stamp_input_iterator<throwing_copy_iter>;
    static_assert(!std::is_nothrow_move_constructible_v<stamp_t>);
    static_assert(!std::is_nothrow_move_assignable_v<stamp_t>);
    static_assert(std::is_nothrow_move_constructible_v<IOv2::stamp_input_iterator<std::vector<int>::iterator>>);
    static_assert(std::is_nothrow_move_assignable_v<IOv2::stamp_input_iterator<std::vector<int>::iterator>>);
    static_assert(std::is_nothrow_move_constructible_v<IOv2::stamp_input_iterator<const char*>>);

    const std::string str = "abc";
    stamp_t a(throwing_copy_iter{str.data()});
    ++a;
    stamp_t b(throwing_copy_iter{str.data()});

    throwing_copy_iter::armed = true;
    EXPECT_THROW({ stamp_t c(std::move(a)); }, std::runtime_error);
    EXPECT_THROW(b = std::move(a), std::runtime_error);
    throwing_copy_iter::armed = false;

    // Neither move took place: a keeps its position and its step.
    EXPECT_EQ(*a, 'b');
    a.rollback();
    EXPECT_EQ(*a, 'a');
}

// A single-pass iterator that can step back -- steppable_back, not bidirectional -- had no
// specialization to wrap it. The one it has now counts the steps and rolls back through the
// iterator's own --; like the ichannel_iterator one, it states only the C++20 tag.
TEST(StampInputIterator, RollbackStepsBackASinglePassIterator)
{
    const std::string str = "abc";
    IOv2::stamp_input_iterator s(step_back_iter{str.data(), str.data() + str.size()});

    using stamp_t = decltype(s);
    static_assert(std::is_same_v<stamp_t::iterator_concept, std::input_iterator_tag>);
    static_assert(!has_cpp17_category<stamp_t>);
    static_assert(std::is_void_v<decltype(s++)>);
    static_assert(!post_decrementable<stamp_t>);
    static_assert(!std::equality_comparable<stamp_t>);  // as the iterator it wraps
    static_assert(IOv2::steppable_back<stamp_t>);
    static_assert(std::sentinel_for<std::default_sentinel_t, stamp_t>);

    ++s;
    s++;
    EXPECT_EQ(*s, 'c');
    --s;
    EXPECT_EQ(*s, 'b');
    s.rollback();
    EXPECT_EQ(s.internal().p, str.data());
    EXPECT_EQ(*s, 'a');

    ++s;
    ++s;
    ++s;
    EXPECT_TRUE(s == std::default_sentinel);
    s.rollback();
    EXPECT_EQ(*s, 'a');

    // Stepped back past where it started, the rollback steps forward again.
    IOv2::stamp_input_iterator m(step_back_iter{str.data() + 1, str.data() + str.size()});
    --m;
    EXPECT_EQ(*m, 'a');
    m.rollback();
    EXPECT_EQ(*m, 'b');
}

namespace
{
    // Iterators whose difference_type is signed char, which std::weakly_incrementable allows.
    // The steps were counted in it: 128 forward wrapped to -128, and the rollback stepped forward.
    struct narrow_bidi_iter
    {
        using value_type        = char;
        using difference_type   = signed char;
        using iterator_category = std::bidirectional_iterator_tag;
        using reference         = const char&;
        using pointer           = const char*;

        const char* p = nullptr;

        const char& operator*() const { return *p; }
        narrow_bidi_iter& operator++() { ++p; return *this; }
        narrow_bidi_iter operator++(int) { narrow_bidi_iter tmp = *this; ++p; return tmp; }
        narrow_bidi_iter& operator--() { --p; return *this; }
        narrow_bidi_iter operator--(int) { narrow_bidi_iter tmp = *this; --p; return tmp; }
        bool operator==(const narrow_bidi_iter&) const = default;
    };
    static_assert(std::bidirectional_iterator<narrow_bidi_iter>);

    struct narrow_step_back_iter
    {
        using value_type       = char;
        using difference_type  = signed char;
        using iterator_concept = std::input_iterator_tag;

        const char* p = nullptr;

        char operator*() const { return *p; }
        narrow_step_back_iter& operator++() { ++p; return *this; }
        void operator++(int) { ++p; }
        narrow_step_back_iter& operator--() { --p; return *this; }
    };
    static_assert(IOv2::steppable_back<narrow_step_back_iter>);
    static_assert(!std::bidirectional_iterator<narrow_step_back_iter>);
}

TEST(StampInputIterator, RollbackCountsPastANarrowDifferenceType)
{
    const std::string str(600, 'x');
    const char* const mid = str.data() + 300;

    const auto check = [&]<typename TIter>(std::type_identity<TIter>) {
        for (const int steps : {127, 128, 200, 255, 256, 290})
        {
            IOv2::stamp_input_iterator fwd(TIter{mid});
            for (int i = 0; i < steps; ++i) ++fwd;
            fwd.rollback();
            EXPECT_EQ(fwd.internal().p, mid) << steps << " steps forward";

            IOv2::stamp_input_iterator back(TIter{mid});
            for (int i = 0; i < steps; ++i) --back;
            back.rollback();
            EXPECT_EQ(back.internal().p, mid) << steps << " steps back";
        }
    };
    check(std::type_identity<narrow_bidi_iter>{});
    check(std::type_identity<narrow_step_back_iter>{});
}

namespace
{
    // A random access iterator over the integers: it goes anywhere a long long does.
    struct integer_iter
    {
        using value_type       = long long;
        using difference_type  = long long;
        using iterator_concept = std::random_access_iterator_tag;

        long long pos = 0;

        long long operator*() const { return pos; }
        long long operator[](long long n) const { return pos + n; }
        integer_iter& operator++() { ++pos; return *this; }
        integer_iter operator++(int) { integer_iter tmp = *this; ++pos; return tmp; }
        integer_iter& operator--() { --pos; return *this; }
        integer_iter operator--(int) { integer_iter tmp = *this; --pos; return tmp; }
        integer_iter& operator+=(long long n) { pos += n; return *this; }
        integer_iter& operator-=(long long n) { pos -= n; return *this; }
        // Named by the concept check alone, never called.
        [[maybe_unused]] friend integer_iter operator+(integer_iter a, long long n) { return a += n; }
        [[maybe_unused]] friend integer_iter operator+(long long n, integer_iter a) { return a += n; }
        [[maybe_unused]] friend integer_iter operator-(integer_iter a, long long n) { return a -= n; }
        [[maybe_unused]] friend long long operator-(integer_iter a, integer_iter b) { return a.pos - b.pos; }
        auto operator<=>(const integer_iter&) const = default;
    };
    static_assert(std::random_access_iterator<integer_iter>);
}

// The steps back may add up to the count's minimum, which has no negative: the rollback negated
// it before comparing, a signed overflow (UBSan).
TEST(StampInputIterator, RollbackFromTheMinimumCountDoesNotOverflow)
{
    IOv2::stamp_input_iterator it(integer_iter{});
    it -= (std::numeric_limits<long long>::max)();
    it -= 1;
    ASSERT_EQ(it.internal().pos, (std::numeric_limits<long long>::min)());
    it.rollback();
    EXPECT_EQ(it.internal().pos, 0);
}

namespace
{
    // A bidirectional iterator over the integers whose step throws once, after steps_left more.
    template <typename TDiff>
    struct throwing_step_iter
    {
        using value_type      = int;
        using difference_type = TDiff;

        static inline int steps_left = -1;   // -1: never throws
        static void step()
        {
            if (steps_left >= 0 && steps_left-- == 0)
                throw std::runtime_error("throwing_step_iter");
        }

        int pos = 0;

        int operator*() const { return pos; }
        throwing_step_iter& operator++() { step(); ++pos; return *this; }
        throwing_step_iter operator++(int) { throwing_step_iter tmp = *this; ++*this; return tmp; }
        throwing_step_iter& operator--() { step(); --pos; return *this; }
        throwing_step_iter operator--(int) { throwing_step_iter tmp = *this; --*this; return tmp; }
        bool operator==(const throwing_step_iter&) const = default;
    };
    static_assert(std::bidirectional_iterator<throwing_step_iter<int>>);
    static_assert(!std::random_access_iterator<throwing_step_iter<int>>);
}

// The steps of a rollback were taken off the count only once all were made: one throwing left the
// count as it was, and a second rollback made the steps before it again, past the start.
TEST(StampInputIterator, ARollbackThatThrewCarriesOn)
{
    const auto check = []<typename TDiff>(std::type_identity<TDiff>) {
        using iter = throwing_step_iter<TDiff>;
        for (const int net : {10, -10, 300, -300})
            for (const int before : {0, 4, 9})
            {
                IOv2::stamp_input_iterator it(iter{});
                for (int i = 0; i < net; ++i) ++it;
                for (int i = 0; i > net; --i) --it;

                iter::steps_left = before;
                EXPECT_THROW(it.rollback(), std::runtime_error);
                EXPECT_EQ(it.internal().pos, net > 0 ? net - before : net + before);
                it.rollback();
                EXPECT_EQ(it.internal().pos, 0) << net << " steps, " << before << " back before the throw";
            }
    };
    check(std::type_identity<int>{});
    check(std::type_identity<signed char>{});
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

// A self-move changes nothing, as for every IOv2 type with state of its own. Defaulted, the
// move assignment emptied the record of characters read, and rollback() then put none back.
TEST(StampInputIterator, ASelfMoveKeepsTheIchannelRecord)
{
    IOv2::mem_device dev("abc");
    IOv2::ichannel buf(dev);
    IOv2::stamp_input_iterator s{IOv2::ichannel_iterator{buf}};
    ++s;
    ++s;
    EXPECT_EQ(*s, 'c');

    auto& alias = s;
    s = std::move(alias);
    s.rollback();
    EXPECT_EQ(*s, 'a');
}

TEST(StampInputIterator, CategoryConsistency)
{
    IOv2::mem_device dev("abc");
    IOv2::ichannel buf(dev);
    IOv2::ichannel_iterator raw(buf);
    IOv2::stamp_input_iterator s_it(raw);

    using raw_t   = decltype(raw);
    using stamp_t = decltype(s_it);

    // Only the C++20 tag is stated. Every copy shares the channel, so a copy taken before a
    // step reads the character after it: post-increment returns nothing and there is no
    // post-decrement. A C++17 input iterator needs *it++, so iterator_traits offers no
    // category, and stating one would claim what the type cannot do. iterator_concept still
    // has to be there: without it, ITER_CONCEPT falls back to random_access_iterator_tag.
    static_assert(std::is_same_v<stamp_t::iterator_concept, std::input_iterator_tag>);
    static_assert(!has_cpp17_category<stamp_t>);
    static_assert(std::is_void_v<decltype(s_it++)>);
    static_assert(!post_decrementable<stamp_t>);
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
