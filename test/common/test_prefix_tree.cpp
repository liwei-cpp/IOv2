// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

#include <IOv2/common/prefix_tree.h>
#include <IOv2/common/stamp_input_iterator.h>
#include <IOv2/device/mem_device.h>
#include <IOv2/io/iochannel.h>
#include <IOv2/io/iochannel_iterator.h>

#include <support/platform.h>
#include <support/test_child.h>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace IOv2;

using ::testing::HasSubstr;

namespace
{
    // A character whose std::equal_to is specialized, throwing as it is copied or moved and
    // finding no two characters equal. The tree compares by == and never uses it.
    struct special_char { int v; bool operator==(const special_char&) const noexcept = default; };

    // A value too large to be returned by value, whose unary & is overloaded.
    struct no_address_value
    {
        int val;
        char padding[128];
        bool operator==(const no_address_value& o) const { return val == o.val; }
        const no_address_value* operator&() const { return nullptr; }
    };

    // add and max_match copy-assign the value, so the class takes only a copyable one: a
    // value it could do nothing with is refused where the tree is named, not deep in add.
    template <typename TValue>
    concept tree_of = requires { typename IOv2::prefix_tree<char, TValue>; };

    struct move_only_value
    {
        std::unique_ptr<int> p;
        bool operator==(const move_only_value&) const = default;
    };

    struct const_member_value
    {
        const int v;
        bool operator==(const const_member_value&) const = default;
    };

    static_assert(!tree_of<move_only_value>);
    static_assert(!tree_of<const_member_value>);
    static_assert(!tree_of<const int>);
    static_assert(tree_of<int>);
    static_assert(tree_of<std::string>);
    static_assert(tree_of<no_address_value>);
}

// prefix_tree names std::basic_string_view<CharT>, and libc++ deprecates the char_traits it would
// take for a type that is not a standard character, an error under -Werror. No string of
// special_char is made, so only the type has to be right.
template <>
struct std::char_traits<special_char> : std::char_traits<char>
{
    using char_type = special_char;
};

template <>
struct std::hash<special_char>
{
    std::size_t operator()(const special_char& c) const noexcept { return static_cast<std::size_t>(c.v); }
};

template <>
struct std::equal_to<special_char>
{
    equal_to() = default;
    equal_to(const equal_to&) { throw std::runtime_error("std::equal_to copied"); }
    equal_to& operator=(const equal_to&) { throw std::runtime_error("std::equal_to assigned"); }
    bool operator()(const special_char&, const special_char&) const noexcept { return false; }
};

// With std::equal_to<CharT> as the maps' predicate, a throw as it was moved left a map half
// moved, and the next add() read a freed node.
TEST(PrefixTree, ASpecializedEqualToIsNotUsed)
{
    const std::vector<special_char> ab{{1}, {2}};
    const std::vector<special_char> cd{{3}, {4}};
    prefix_tree<special_char, int> x;
    prefix_tree<special_char, int> y;
    x.add(ab.begin(), ab.end(), 1);
    y.add(cd.begin(), cd.end(), 2);
    ASSERT_NO_THROW(x = std::move(y));
    x.add(ab.begin(), ab.end(), 3);

    decltype(x)::match_out_type out{};
    EXPECT_EQ(x.max_match(cd.begin(), cd.end(), out), cd.end());
    EXPECT_EQ(out, 2);
    EXPECT_EQ(x.max_match(ab.begin(), ab.end(), out), ab.end());
    EXPECT_EQ(out, 3);
}

// Both overloads, matching at the root and below it.
TEST(PrefixTree, AMatchOfAValueWithItsOwnAddressOfIsFound)
{
    prefix_tree<char, no_address_value> tree;
    tree.add("", no_address_value{1, {}});
    tree.add("ab", no_address_value{2, {}});
    decltype(tree)::match_out_type out{};

    const std::string hit = "ab";
    const std::string root = "x";
    (void)tree.max_match(hit.begin(), hit.end(), out);
    ASSERT_NE(out, nullptr);
    EXPECT_EQ(out->val, 2);
    (void)tree.max_match(root.begin(), root.end(), out);
    ASSERT_NE(out, nullptr);
    EXPECT_EQ(out->val, 1);

    for (const std::string& input : {hit, root})
    {
        ichannel<mem_device<char>, char> channel{mem_device<char>(input)};
        (void)tree.max_match(ichannel_iterator(channel), std::default_sentinel, out);
        ASSERT_NE(out, nullptr);
        EXPECT_EQ(out->val, input == hit ? 2 : 1);
    }
}

TEST(PrefixTree, Basic)
{
    prefix_tree<char, int> tree;
    tree.add("hello", 1);
    tree.add("world", 2);
    tree.add("he", 3);

    decltype(tree)::match_out_type out{};

    std::string s1 = "hello";
    auto it1 = tree.max_match(s1.begin(), s1.end(), out);
    ASSERT_TRUE(out.has_value());
    EXPECT_EQ(*out, 1);
    EXPECT_EQ(it1, s1.end());

    std::string s2 = "he";
    it1 = tree.max_match(s2.begin(), s2.end(), out);
    ASSERT_TRUE(out.has_value());
    EXPECT_EQ(*out, 3);
    EXPECT_EQ(it1, s2.end());

    std::string s3 = "hell";
    it1 = tree.max_match(s3.begin(), s3.end(), out);
    ASSERT_TRUE(out.has_value());
    EXPECT_EQ(*out, 3) << "\"he\" is the longest stored key that prefixes \"hell\"";
    EXPECT_EQ(it1, s3.begin() + 2);

    std::string s4 = "world";
    it1 = tree.max_match(s4.begin(), s4.end(), out);
    ASSERT_TRUE(out.has_value());
    EXPECT_EQ(*out, 2);
    EXPECT_EQ(it1, s4.end());

    // Runs last on purpose: out still holds 2 from the call above, so this also
    // pins that a failed match clears the previous result rather than leaving it.
    std::string s5 = "not_found";
    it1 = tree.max_match(s5.begin(), s5.end(), out);
    EXPECT_FALSE(out.has_value());
    EXPECT_EQ(it1, s5.begin());
}

TEST(PrefixTree, DuplicateAdd)
{
    prefix_tree<char, int> tree;
    tree.add("test", 10);

    // Re-adding a key is only an error when it would change the stored value.
    EXPECT_NO_THROW(tree.add("test", 10));
    EXPECT_THROW(tree.add("test", 20), std::runtime_error);

    std::string s = "iter";
    tree.add(s.begin(), s.end(), 100);
    EXPECT_NO_THROW(tree.add(s.begin(), s.end(), 100));
    EXPECT_THROW(tree.add(s.begin(), s.end(), 200), std::runtime_error);

    // Same rule for a value type stored out of line.
    prefix_tree<char, std::string> tree_large;
    tree_large.add("test", "val1");
    EXPECT_THROW(tree_large.add("test", "val2"), std::runtime_error);
}

TEST(PrefixTree, StringViewKey)
{
    prefix_tree<char, int> tree;
    std::string_view sv = "view";
    tree.add(sv, 5);

    decltype(tree)::match_out_type out{};
    auto it = tree.max_match(sv.begin(), sv.end(), out);
    ASSERT_TRUE(out.has_value());
    EXPECT_EQ(*out, 5);
    EXPECT_EQ(it, sv.end());
}

namespace
{
    // A character unit that converts to char only explicitly.
    struct explicit_unit
    {
        char c;
        explicit operator char() const noexcept { return c; }
    };
}

// add takes a range of another value type and converts each element by static_cast, as its
// documentation says: an explicit conversion, std::byte among them, is enough. Copy-
// initialization refused both.
TEST(PrefixTree, AddConvertsAForeignValueTypeByStaticCast)
{
    // A tree of char, not of unsigned char: libc++ deprecates the char_traits the tree's
    // string_view would take for unsigned char, an error under -Werror.
    prefix_tree<char, int> bytes;
    const std::vector<std::byte> key{std::byte{'a'}, std::byte{'b'}};
    bytes.add(key.begin(), key.end(), 1);

    decltype(bytes)::match_out_type out{};
    const std::string in = "ab";
    (void)bytes.max_match(in.begin(), in.end(), out);
    ASSERT_TRUE(out.has_value());
    EXPECT_EQ(*out, 1);

    prefix_tree<char, int> chars;
    const std::vector<explicit_unit> units{{'c'}, {'d'}};
    chars.add(units.begin(), units.end(), 2);

    decltype(chars)::match_out_type out2{};
    const std::string cd = "cd";
    (void)chars.max_match(cd.begin(), cd.end(), out2);
    ASSERT_TRUE(out2.has_value());
    EXPECT_EQ(*out2, 2);
}

TEST(PrefixTree, VectorConstructor)
{
    std::vector<const char*> strs = {"apple", "banana", "cherry"};
    prefix_tree<char, int> tree(strs);

    // The value of each key is its index in the vector.
    decltype(tree)::match_out_type out{};
    std::string s = "banana";
    (void)tree.max_match(s.begin(), s.end(), out);
    ASSERT_TRUE(out.has_value());
    EXPECT_EQ(*out, 1);

    // The alias is not cosmetic: a comma inside template arguments would be read
    // as a second macro argument.
    using int_tree = prefix_tree<char, int>;
    std::vector<const char*> empty_strs;
    EXPECT_NO_THROW((void)int_tree(empty_strs));
}

// The strings used to go through a basic_string_view, whose std::char_traits libc++ has for the
// standard character types only since LLVM 19: a tree of unsigned char did not compile. Older
// ones have it deprecated, an error under -Werror wherever such a tree is named.
TEST(PrefixTree, VectorConstructorTakesACharacterTypeWithoutCharTraits)
{
#if !defined(_LIBCPP_VERSION) || _LIBCPP_VERSION >= 190000
    const unsigned char ab[] = {'a', 'b', 0};
    const unsigned char high[] = {0xC3, 0xA9, 0};
    const unsigned char empty[] = {0};
    const prefix_tree<unsigned char, int> tree(std::vector<const unsigned char*>{ab, high, empty});

    const auto value_of = [&tree](const std::vector<unsigned char>& input) {
        prefix_tree<unsigned char, int>::match_out_type out{};
        (void)tree.max_match(input.begin(), input.end(), out);
        return out.value_or(-1);
    };
    EXPECT_EQ(value_of({'a', 'b', 'c'}), 0);
    EXPECT_EQ(value_of({0xC3, 0xA9}), 1);
    EXPECT_EQ(value_of({'a'}), 2);
#else
    GTEST_SKIP() << "this libc++ deprecates the char_traits the class names";
#endif
}

TEST(PrefixTree, RootValue)
{
    prefix_tree<char, int> tree;
    tree.add("", 100);
    tree.add("a", 1);

    // "b" matches no child, so the walk stops at the root and takes its value.
    decltype(tree)::match_out_type out{};
    std::string s = "b";
    auto it = tree.max_match(s.begin(), s.end(), out);
    ASSERT_TRUE(out.has_value());
    EXPECT_EQ(*out, 100);
    EXPECT_EQ(it, s.begin());
}

TEST(PrefixTree, GreedyMatch)
{
    prefix_tree<char, int> tree;
    tree.add("abc", 1);
    tree.add("abcd", 2);

    // Both keys prefix the input; the longer one wins.
    decltype(tree)::match_out_type out{};
    std::string s = "abcde";
    auto it = tree.max_match(s.begin(), s.end(), out);
    ASSERT_TRUE(out.has_value());
    EXPECT_EQ(*out, 2);
    EXPECT_EQ(it, s.begin() + 4);
}

namespace
{
    // The three-key tree the two ichannel cases below share: a root value, plus
    // "ab" nested inside "abc" so a walk can overshoot and have to come back.
    prefix_tree<char, int> ichannel_tree()
    {
        prefix_tree<char, int> tree;
        tree.add("", 100);
        tree.add("abc", 1);
        tree.add("ab", 2);
        return tree;
    }
}

TEST(PrefixTree, ChannelPartialMatch)
{
    auto tree = ichannel_tree();

    mem_device dev("abxe");
    ichannel chan(dev);
    ichannel_iterator beg(chan);
    decltype(beg) end;

    decltype(tree)::match_out_type out{};
    auto it = tree.max_match(beg, end, out);

    ASSERT_TRUE(out.has_value());
    EXPECT_EQ(*out, 2) << "\"abc\" was entered but only \"ab\" is present";
    EXPECT_EQ(*it, 'x');
}

TEST(PrefixTree, ChannelBacktrackToRoot)
{
    auto tree = ichannel_tree();

    mem_device dev("axe");
    ichannel chan(dev);
    ichannel_iterator beg(chan);
    decltype(beg) end;

    decltype(tree)::match_out_type out{};
    auto it = tree.max_match(beg, end, out);

    ASSERT_TRUE(out.has_value());
    EXPECT_EQ(*out, 100);
    EXPECT_EQ(*it, 'a');
}

// A stamp_input_iterator wrapping an ichannel_iterator is what timeio's era path hands
// to max_match. It is single-pass yet steps back through putbackc, so it satisfies
// steppable_back but not std::bidirectional_iterator -- backing up must go through
// operator--, never std::advance, which would take its input_iterator_tag branch and
// walk forward with a negative count.

TEST(PrefixTree, StampIteratorBacktracksTwoLevels)
{
    prefix_tree<char, int> tree;
    tree.add("abc", 1);

    // The input is a proper prefix of a stored key, so the walk descends two levels,
    // finds no value on the way and has to back up both of them.
    mem_device dev("abq");
    ichannel chan(dev);
    ichannel_iterator raw(chan);
    stamp_input_iterator beg(raw);
    decltype(beg) end;

    decltype(tree)::match_out_type out{};
    auto it = tree.max_match(beg, end, out);

    EXPECT_FALSE(out.has_value());
    EXPECT_EQ(*it, 'a') << "back at the position it started from";
    ++it;
    EXPECT_EQ(*it, 'b') << "the underlying buffer was repositioned, not just the wrapper";
}

TEST(PrefixTree, StampIteratorBacktracksToShallowerValue)
{
    prefix_tree<char, int> tree;
    tree.add("a", 5);
    tree.add("abc", 1);

    mem_device dev("abq");
    ichannel chan(dev);
    ichannel_iterator raw(chan);
    stamp_input_iterator beg(raw);
    decltype(beg) end;

    decltype(tree)::match_out_type out{};
    auto it = tree.max_match(beg, end, out);

    ASSERT_TRUE(out.has_value());
    EXPECT_EQ(*out, 5);
    EXPECT_EQ(*it, 'b') << "one step back, just past the matched \"a\"";
}

TEST(PrefixTree, StampIteratorFullMatchDoesNotBacktrack)
{
    prefix_tree<char, int> tree;
    tree.add("abc", 1);

    mem_device dev("abcz");
    ichannel chan(dev);
    ichannel_iterator raw(chan);
    stamp_input_iterator beg(raw);
    decltype(beg) end;

    decltype(tree)::match_out_type out{};
    auto it = tree.max_match(beg, end, out);

    ASSERT_TRUE(out.has_value());
    EXPECT_EQ(*out, 1);
    EXPECT_EQ(*it, 'z');
}

// A longer key can run the walk into the end of the input. The characters it went past are
// put back, so the input is not at its end, and the end-of-input report a stream turns into
// eofbit is withdrawn; a match that really ends the input keeps it. Both ways of backing up.
TEST(PrefixTree, BackingUpFromTheEndWithdrawsTheEndOfInputReport)
{
    prefix_tree<char, int> tree;
    tree.add("EST", 1);
    tree.add("EST5EDT", 2);

    {
        mem_device        dev("EST5");
        ichannel          chan(dev);
        bool              saw_eof = false;
        ichannel_iterator beg(chan, &saw_eof);
        decltype(beg)     end;

        decltype(tree)::match_out_type out{};
        auto it = tree.max_match(beg, end, out);

        ASSERT_TRUE(out.has_value());
        EXPECT_EQ(*out, 1);
        EXPECT_FALSE(saw_eof);
        EXPECT_EQ(*it, '5');
    }
    {
        mem_device           dev("EST5");
        ichannel             chan(dev);
        bool                 saw_eof = false;
        ichannel_iterator    raw(chan, &saw_eof);
        stamp_input_iterator beg(raw);
        decltype(beg)        end;

        decltype(tree)::match_out_type out{};
        auto it = tree.max_match(beg, end, out);

        ASSERT_TRUE(out.has_value());
        EXPECT_EQ(*out, 1);
        EXPECT_FALSE(saw_eof);
        EXPECT_EQ(*it, '5');
    }
    {
        mem_device        dev("EST");
        ichannel          chan(dev);
        bool              saw_eof = false;
        ichannel_iterator beg(chan, &saw_eof);
        decltype(beg)     end;

        decltype(tree)::match_out_type out{};
        auto it = tree.max_match(beg, end, out);

        ASSERT_TRUE(out.has_value());
        EXPECT_EQ(*out, 1);
        EXPECT_TRUE(saw_eof);
        EXPECT_EQ(it, end);
    }
}

TEST(PrefixTree, ValueTypeOverflow)
{
    // The vector constructor numbers its keys, so 129 of them overflow int8_t.
    std::vector<const char*> strs(129, "a");

    try
    {
        prefix_tree<char, std::int8_t> tree(strs);
        FAIL() << "expected std::runtime_error";
    }
    catch (const std::runtime_error& e)
    {
        EXPECT_THAT(e.what(), HasSubstr("too many strings"));
    }
}

TEST(PrefixTree, EmptyTreeLeavesOutUnset)
{
    prefix_tree<char, int> tree;

    decltype(tree)::match_out_type out{};
    std::string s = "abc";
    auto it = tree.max_match(s.begin(), s.end(), out);

    EXPECT_FALSE(out.has_value());
    EXPECT_EQ(it, s.begin());
}

TEST(PrefixTree, NullPointerInVector)
{
    std::vector<const char*> strs = {"hello", nullptr, "world"};

    try
    {
        prefix_tree<char, int> tree(strs);
        FAIL() << "expected std::runtime_error";
    }
    catch (const std::runtime_error& e)
    {
        EXPECT_THAT(e.what(), HasSubstr("null pointer"));
    }
}

TEST(PrefixTree, LargeValueType)
{
    // std::string is stored out of line, so match_out_type is a pointer here,
    // not an optional.
    prefix_tree<char, std::string> tree;
    tree.add("hello", "value1");
    tree.add("world", "value2");
    tree.add("", "root_value");

    decltype(tree)::match_out_type out{};

    std::string s1 = "hello_suffix";
    auto it1 = tree.max_match(s1.begin(), s1.end(), out);
    ASSERT_NE(out, nullptr);
    EXPECT_EQ(*out, "value1");
    EXPECT_EQ(it1, s1.begin() + 5);

    std::string s2 = "no_match";
    auto it_s2 = tree.max_match(s2.begin(), s2.end(), out);
    ASSERT_NE(out, nullptr);
    EXPECT_EQ(*out, "root_value");
    EXPECT_EQ(it_s2, s2.begin());

    const char* c_str = "world";
    auto it_c = tree.max_match(c_str, c_str + 5, out);
    ASSERT_NE(out, nullptr);
    EXPECT_EQ(*out, "value2");
    EXPECT_EQ(it_c, c_str + 5);
}

TEST(PrefixTree, Int8Value)
{
    std::vector<const char*> strs = {"a", "b", "c"};
    prefix_tree<char, std::int8_t> tree(strs);

    decltype(tree)::match_out_type out{};
    std::string s = "b";
    (void)tree.max_match(s.begin(), s.end(), out);
    ASSERT_TRUE(out.has_value());
    EXPECT_EQ(*out, 1);
}

TEST(PrefixTree, BacktrackSmallValueBidirectional)
{
    prefix_tree<char, int> tree;
    tree.add("ab", 1);

    std::string s = "ax";
    decltype(tree)::match_out_type out{};
    auto it = tree.max_match(s.begin(), s.end(), out);

    EXPECT_FALSE(out.has_value());
    EXPECT_EQ(it, s.begin());
}

TEST(PrefixTree, BacktrackLargeValueBidirectional)
{
    prefix_tree<char, std::string> tree;
    tree.add("ab", "val");

    std::string s = "ax";
    decltype(tree)::match_out_type out{};
    auto it = tree.max_match(s.begin(), s.end(), out);

    EXPECT_EQ(out, nullptr);
    EXPECT_EQ(it, s.begin());
}

TEST(PrefixTree, BacktrackLargeValueChannel)
{
    // Neither "a" nor "ab" carries a value, so the walk backs up two steps.
    prefix_tree<char, std::string> tree;
    tree.add("abc", "val");

    mem_device dev("abx");
    ichannel chan(dev);
    ichannel_iterator beg(chan);
    decltype(beg) end;

    decltype(tree)::match_out_type out{};
    auto it = tree.max_match(beg, end, out);

    EXPECT_EQ(out, nullptr);
    EXPECT_EQ(*it, 'a');
}

TEST(PrefixTree, RootValueLargeValueChannel)
{
    prefix_tree<char, std::string> tree;
    tree.add("", "root");

    mem_device dev("x");
    ichannel chan(dev);
    ichannel_iterator beg(chan);
    decltype(beg) end;

    decltype(tree)::match_out_type out{};
    auto it = tree.max_match(beg, end, out);

    ASSERT_NE(out, nullptr);
    EXPECT_EQ(*out, "root");
    EXPECT_EQ(*it, 'x');
}

TEST(PrefixTree, FullMatchLargeValueChannelAtEnd)
{
    prefix_tree<char, std::string> tree;
    tree.add("abc", "value");

    // Ending exactly at the key exercises the loop's sentinel exit, while the
    // large value takes the pointer-returning match path.
    mem_device dev("abc");
    ichannel chan(dev);
    ichannel_iterator beg(chan);
    decltype(beg) end;

    decltype(tree)::match_out_type out{};
    auto it = tree.max_match(beg, end, out);

    ASSERT_NE(out, nullptr);
    EXPECT_EQ(*out, "value");
    EXPECT_EQ(it, end);
}

// An input range of another character type is compared in ASCII only. Past ASCII a wide
// character and the byte it narrows to are not the same character, though both "U+FFC3
// U+FFA9" (signed char) and "U+00C3 U+00A9" (unsigned char, as in a char8_t tree) narrow to
// the UTF-8 bytes of "é" and once matched it.
TEST(PrefixTree, AnotherCharacterTypeIsComparedInAsciiOnly)
{
    prefix_tree<char, int> tree;
    tree.add("\xC3\xA9", 1);   // "é" in UTF-8
    tree.add("abc", 2);
    decltype(tree)::match_out_type out{};

    const std::u16string halfwidth = u"ￃﾩ";
    EXPECT_EQ(tree.max_match(halfwidth.begin(), halfwidth.end(), out), halfwidth.begin());
    EXPECT_FALSE(out.has_value());

    const std::wstring ascii = L"abcd";
    EXPECT_EQ(tree.max_match(ascii.begin(), ascii.end(), out), ascii.begin() + 3);
    ASSERT_TRUE(out.has_value());
    EXPECT_EQ(*out, 2);

    prefix_tree<char8_t, int> bytes;
    bytes.add(u8"é", 1);   // C3 A9
    decltype(bytes)::match_out_type bytes_out{};
    const std::u32string latin1 = U"Ã©";
    EXPECT_EQ(bytes.max_match(latin1.begin(), latin1.end(), bytes_out), latin1.begin());
    EXPECT_FALSE(bytes_out.has_value());
}

// The channel overload applies the same guard, and leaves the character it stopped at
// unread.
TEST(PrefixTree, AChannelOfAnotherCharacterTypeIsComparedInAsciiOnly)
{
    prefix_tree<char8_t, int> tree;
    tree.add(u8"é", 1);   // C3 A9

    mem_device dev(U"Ã©x");
    ichannel chan(dev);
    ichannel_iterator beg(chan);
    decltype(beg) end;

    decltype(tree)::match_out_type out{};
    auto it = tree.max_match(beg, end, out);

    EXPECT_FALSE(out.has_value());
    EXPECT_EQ(*it, U'Ã');
}

namespace
{
    // Matches `input` against a tree of `keys` through a channel of another character type, in
    // both forms: the channel's iterator, and the stamp_input_iterator around it that timeio's
    // era path hands over. Checks the value found, and that the channel holds `rest`: what the
    // walk went past the match put back unconverted and in order, the returned iterator at it.
    template <typename K, typename C>
    void check_putback(const std::vector<std::pair<std::basic_string<K>, int>>& keys,
                       const std::basic_string<C>& input, int value,
                       const std::basic_string<C>& rest)
    {
        prefix_tree<K, int> tree;
        for (const auto& [key, v] : keys)
            tree.add(key, v);

        for (const bool stamped : {false, true})
        {
            SCOPED_TRACE(stamped ? "stamp_input_iterator" : "ichannel_iterator");
            mem_device<C> dev(input);
            ichannel chan(dev);
            ichannel_iterator raw(chan);
            typename prefix_tree<K, int>::match_out_type out{};
            std::optional<C> next;   // what the returned iterator reads
            if (stamped)
            {
                stamp_input_iterator beg(raw);
                decltype(beg) end;
                auto it = tree.max_match(beg, end, out);
                if (it != end)
                    next = *it;
            }
            else
            {
                decltype(raw) end;
                auto it = tree.max_match(raw, end, out);
                if (it != end)
                    next = *it;
            }
            EXPECT_EQ(out.value_or(-1), value);

            std::basic_string<C> left;
            while (const auto c = chan.bumpc())
                left.push_back(*c);
            EXPECT_EQ(left, rest);
            if (rest.empty())
                EXPECT_FALSE(next.has_value());
            else
                EXPECT_EQ(next, std::optional<C>(rest.front()));
        }
    }
}

// A channel of another character type that has walked past the longest match puts back what it
// went past. The walk ends at a character no key goes on with, at the end of the input, or at a
// non-ASCII character, which stays unread even where narrowing it gives the key's next one.
TEST(PrefixTree, AChannelOfAnotherCharacterTypePutsBackWhatItWentPast)
{
    // One character back, to a shorter key.
    check_putback<char8_t, char32_t>({{u8"ab", 2}, {u8"abcd", 1}}, U"abcXYZ", 2, U"cXYZ");
    check_putback<wchar_t, char>({{L"ab", 2}, {L"abcd", 1}}, "abcQ", 2, "cQ");
    // The input ends inside a key.
    check_putback<char, wchar_t>({{"ab", 2}, {"abcd", 1}}, L"abc", 2, L"c");
    check_putback<char, char32_t>({{"abcd", 1}}, U"abc", -1, U"abc");
    // No shorter key, or only the root's value: all of it back.
    check_putback<char, char32_t>({{"abcd", 1}}, U"abcQr", -1, U"abcQr");
    check_putback<char, char8_t>({{"", 9}, {"abcde", 1}}, u8"abcdQ", 9, u8"abcdQ");
    // Two characters back, past a key on the way.
    check_putback<char32_t, wchar_t>({{U"a", 1}, {U"abc", 2}, {U"abcdef", 3}}, L"abcdeX", 2,
                                     L"deX");
    // A non-ASCII character ends the walk; a negative char too.
    check_putback<char, wchar_t>({{"abcd", 1}}, L"abcéz", -1, L"abcéz");
    check_putback<char, wchar_t>({{"ab", 2}, {"abcd", 1}}, L"abcéz", 2, L"céz");
    check_putback<wchar_t, char>({{L"a", 3}, {L"abÃ", 1}}, "ab\xC3z", 3, "b\xC3z");
    // Narrowed, U+0163 would be 'c' and U+FF64 'd'.
    check_putback<char, char32_t>({{"ab", 2}, {"abcd", 1}}, U"abţd", 2, U"ţd");
    check_putback<char, char16_t>({{"ab", 2}, {"abcd", 1}}, u"abc､", 2, u"c､");
}

// A tree used to be taken apart recursively, a few stack frames per character, so a key a few
// thousand characters long overflowed a small stack (a thread's, or Windows' 1 MB). Here two such
// branches are dropped on a 256 KB stack, by a move assignment and by the destructor. In a child,
// so that an overflow fails this case instead of ending the suite.
TEST(PrefixTree, ALongKeyIsTakenApartWithoutDeepRecursion)
{
    if (in_test_child())
    {
        iov2_test::sys::run_with_stack(256 * 1024, [] {
            prefix_tree<char, int> tree;
            tree.add(std::string(50000, 'a'), 1);
            tree.add(std::string(50000, 'b'), 2);

            prefix_tree<char, int> other;
            other.add(std::string(50000, 'c'), 3);
            tree = std::move(other);
        });
        return;
    }
    EXPECT_EQ(run_test_child("PrefixTree.ALongKeyIsTakenApartWithoutDeepRecursion"), 0);
}

// A self-move changes nothing, as for every IOv2 type with state of its own. Defaulted, the
// move assignment emptied the tree on libc++ (whose unordered_map also handed its bucket array
// back with a size of 0) and the root's string value on libstdc++.
TEST(PrefixTree, ASelfMoveKeepsTheTree)
{
    prefix_tree<char, std::string> tree;
    tree.add("", "root");
    tree.add("ab", "x");
    auto& alias = tree;
    tree = std::move(alias);

    decltype(tree)::match_out_type out{};
    const std::string s = "abc";
    auto it = tree.max_match(s.begin(), s.end(), out);
    ASSERT_NE(out, nullptr);
    EXPECT_EQ(*out, "x");
    EXPECT_EQ(it, s.begin() + 2);

    const std::string t = "b";
    (void)tree.max_match(t.begin(), t.end(), out);
    ASSERT_NE(out, nullptr);
    EXPECT_EQ(*out, "root");
}
