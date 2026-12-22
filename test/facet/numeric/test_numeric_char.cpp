// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * IOv2::numeric<char>: writing and reading numbers under a locale.
 *
 * What the facet is responsible for is the locale's part of a number -- which
 * character is the decimal point, where the thousands separators fall, what
 * "true" is called -- and the stream's part: the base, the sign, the precision,
 * the field width and how it is padded.  The digits themselves come from
 * std::to_chars and the C library, so the cases below check the facet against
 * those rather than restating a conversion the standard library already
 * guarantees.
 *
 * Reading is the same contract backwards, with one rule of its own that the
 * standard states explicitly ([facet.num.get.virtuals] and LWG 23): a field that
 * does not fit the target still stores something -- the nearest representable
 * extreme -- before the parse reports failure.  Several cases below are only
 * about that.
 *
 * get() is written against a sentinel so it can read a stream it cannot back up
 * in, so every parse here is run twice: once over a string's iterators and once
 * over an ichannel_iterator.
 */
#include <IOv2/facet/ctype_details.h>
#include <IOv2/facet/numeric.h>
#include <IOv2/facet/numeric_details.h>

#include <IOv2/common/clocale_wrapper.h>
#include <IOv2/common/defs.h>
#include <IOv2/device/mem_device.h>
#include <IOv2/facet/ctype.h>
#include <IOv2/io/io_base.h>
#include <IOv2/io/iochannel.h>
#include <IOv2/io/iochannel_iterator.h>

#include <support/platform_macros.h>

#include <gtest/gtest.h>

#include <charconv>
#include <climits>
#include <clocale>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

using namespace IOv2;

namespace
{
    // A configuration whose punctuation can be set, so a grouping case describes
    // a grouping instead of borrowing whichever one a locale happens to carry.
    class tunable_conf : public numeric_conf<char>,
                         public std::enable_shared_from_this<tunable_conf>
    {
    public:
        explicit tunable_conf(const std::string& name = "C")
            : numeric_conf<char>(name)
            , m_grouping(numeric_conf<char>::grouping())
            , m_truename(numeric_conf<char>::truename())
            , m_falsename(numeric_conf<char>::falsename())
            , m_thousands_sep(numeric_conf<char>::thousands_sep())
            , m_decimal_point(numeric_conf<char>::decimal_point())
        {}

        const std::vector<uint8_t>& grouping() const override { return m_grouping; }
        const std::string& truename() const override { return m_truename; }
        const std::string& falsename() const override { return m_falsename; }
        const std::string& thousands_sep() const override { return m_thousands_sep; }
        const std::string& decimal_point() const override { return m_decimal_point; }

        tunable_conf& groups(std::vector<uint8_t> g) { m_grouping = std::move(g); return *this; }
        tunable_conf& yes(std::string n)             { m_truename = std::move(n); return *this; }
        tunable_conf& no(std::string n)              { m_falsename = std::move(n); return *this; }
        tunable_conf& separator(char c)              { m_thousands_sep.assign(1, c); return *this; }
        tunable_conf& separator(std::string s)       { m_thousands_sep = std::move(s); return *this; }
        tunable_conf& point(char c)                  { m_decimal_point.assign(1, c); return *this; }
        tunable_conf& point(std::string s)           { m_decimal_point = std::move(s); return *this; }

        // Ends a chain: the facet takes its configuration by shared pointer.
        std::shared_ptr<tunable_conf> ptr() { return shared_from_this(); }

    private:
        std::vector<uint8_t> m_grouping;
        std::string          m_truename;
        std::string          m_falsename;
        std::string          m_thousands_sep;
        std::string          m_decimal_point;
    };

    std::shared_ptr<ctype<char>> ctype_for(const char* loc)
    {
        return std::make_shared<ctype<char>>(std::make_shared<ctype_conf<char>>(loc));
    }

    numeric<char> facet_for(const char* loc)
    {
        return numeric<char>(std::make_shared<numeric_conf<char>>(loc), ctype_for(loc));
    }

    std::shared_ptr<tunable_conf> tuned(const char* name = "C")
    {
        return std::make_shared<tunable_conf>(name);
    }

    numeric<char> facet_of(std::shared_ptr<tunable_conf> conf)
    {
        return numeric<char>(std::move(conf), ctype_for("C"));
    }

    template <typename TVal>
    std::string put_str(const numeric<char>& obj, ios_base<char>& io, TVal v)
    {
        std::string out;
        obj.put(std::back_inserter(out), io, v);
        return out;
    }

    // What a parse produced: whether it succeeded, the value it stored -- which
    // the standard requires even on failure -- and the input it left behind.
    template <typename TVal>
    struct parse_result
    {
        bool        ok;
        TVal        value;
        std::string rest;
    };

    template <typename TVal>
    parse_result<TVal> parse_over_pointers(const numeric<char>& obj, ios_base<char>& io,
                                           const std::string& input, TVal seed)
    {
        parse_result<TVal> res{true, seed, {}};
        try
        {
            auto it  = obj.get(input.begin(), input.end(), io, res.value);
            res.rest = std::string(it, input.end());
        }
        catch (const stream_error&)
        {
            res.ok = false;
        }
        return res;
    }

    template <typename TVal>
    parse_result<TVal> parse_over_a_stream(const numeric<char>& obj, ios_base<char>& io,
                                           const std::string& input, TVal seed)
    {
        parse_result<TVal> res{true, seed, {}};
        iochannel          chan(mem_device{input});
        auto               beg = ichannel_iterator(chan);
        try
        {
            auto it  = obj.get(beg, std::default_sentinel, io, res.value);
            res.rest = std::string(it, decltype(it)());
        }
        catch (const stream_error&)
        {
            res.ok = false;
        }
        return res;
    }

    // Every parse assertion goes through here, so no case can check one iterator
    // shape and leave the other unexamined.
    template <typename TVal>
    void expect_parses(const numeric<char>& obj, ios_base<char>& io, const std::string& input,
                       TVal expected, const std::string& rest = "")
    {
        SCOPED_TRACE(::testing::PrintToString(input));
        for (bool streamed : {false, true})
        {
            SCOPED_TRACE(streamed ? "iochannel iterator" : "string iterator");
            const auto r = streamed ? parse_over_a_stream(obj, io, input, TVal{})
                                    : parse_over_pointers(obj, io, input, TVal{});
            EXPECT_TRUE(r.ok);
            EXPECT_EQ(r.value, expected);
            EXPECT_EQ(r.rest, rest);
        }
    }

    // A failed parse throws.  The standard still requires a value to have been
    // stored, so `stored` is what the target must be left holding.
    template <typename TVal>
    void expect_rejects(const numeric<char>& obj, ios_base<char>& io, const std::string& input,
                        TVal stored)
    {
        SCOPED_TRACE(::testing::PrintToString(input));
        for (bool streamed : {false, true})
        {
            SCOPED_TRACE(streamed ? "iochannel iterator" : "string iterator");
            const auto r = streamed ? parse_over_a_stream(obj, io, input, TVal{})
                                    : parse_over_pointers(obj, io, input, TVal{});
            EXPECT_FALSE(r.ok);
            EXPECT_EQ(r.value, stored);
        }
    }

    template <typename TVal>
    void expect_rejects(const numeric<char>& obj, ios_base<char>& io, const std::string& input)
    {
        SCOPED_TRACE(::testing::PrintToString(input));
        for (bool streamed : {false, true})
        {
            SCOPED_TRACE(streamed ? "iochannel iterator" : "string iterator");
            const auto r = streamed ? parse_over_a_stream(obj, io, input, TVal{})
                                    : parse_over_pointers(obj, io, input, TVal{});
            EXPECT_FALSE(r.ok);
        }
    }

    // ASCII the standard library produced, in the character type under test.
    std::string as_chars(const std::string& ascii) { return std::string(ascii.begin(), ascii.end()); }

    // What std::to_chars makes of the same value in the same base: the digits
    // are not the facet's to invent, only to place.
    template <typename TVal>
    std::string digits_of(TVal v, int base = 10)
    {
        char       buf[80] = {};
        const auto res     = std::to_chars(buf, buf + sizeof buf, v, base);
        EXPECT_EQ(res.ec, std::errc{});
        return as_chars(std::string(buf, res.ptr));
    }
}

TEST(NumericChar, TheCharacterTypeIsChar)
{
    static_assert(std::is_same_v<numeric<char>::char_type, char>);
}

TEST(NumericChar, ThePunctuationComesFromTheLocale)
{
    const numeric<char> plain  = facet_for("C");
    const numeric<char> german = facet_for("de_DE.UTF-8");

    EXPECT_NE(plain.decimal_point(), german.decimal_point());
    EXPECT_NE(plain.thousands_sep(), german.thousands_sep());
    EXPECT_NE(plain.grouping(), german.grouping());
}

// The boolean names are the locale's YESSTR/NOSTR -- on macOS the first item of
// its colon-separated list, "ja:j:JA:J:yes:y:YES:Y" -- and Windows has no such
// data at all, so the ASCII words stand there.
TEST(NumericChar, TheBooleanNamesComeFromTheLocale)
{
    const numeric_conf<char> conf("de_DE.UTF-8");
#if IOV2_TEST_WINDOWS
    EXPECT_EQ(conf.truename(), "true");
    EXPECT_EQ(conf.falsename(), "false");
#else
    EXPECT_EQ(conf.truename(), "ja");
    EXPECT_EQ(conf.falsename(), "nein");
#endif
}

// A locale that answers the boolean-name query with an empty string has not
// named anything, so the ASCII words stand in rather than a stream printing
// nothing at all for a bool.
TEST(NumericChar, AnUnnamedBooleanFallsBackToAscii)
{
#if IOV2_TEST_LINUX_GLIBC
    const numeric_conf<char> conf("gv_GB.utf8");
    EXPECT_EQ(conf.truename(), "true");
    EXPECT_EQ(conf.falsename(), "false");
    EXPECT_EQ(conf.decimal_point(), ".");
    EXPECT_EQ(conf.thousands_sep(), ",");
#else
    GTEST_SKIP() << "only glibc has a locale with an empty YESSTR (macOS falls back to C's \"yes\")";
#endif
}

// A locale with no thousands separator has no grouping either: there is nothing
// to group with, and the separator is the empty string that says "none".
TEST(NumericChar, ALocaleWithNoSeparatorHasNoGrouping)
{
#if IOV2_TEST_LINUX_GLIBC
    const numeric_conf<char> conf("gl_ES.utf8");
    EXPECT_EQ(conf.decimal_point(), ",");
    EXPECT_TRUE(conf.grouping().empty());
    EXPECT_EQ(conf.thousands_sep(), "");
#else
    GTEST_SKIP() << "gl_ES has no thousands separator only in glibc's data";
#endif
}

// Under a code page the narrow separator is whatever byte stands for it there:
// de-CH's U+2019 is 0x92 in 1252, one byte, so grouping is kept.
TEST(NumericChar, ACodePageSeparatorIsItsByte)
{
#if IOV2_TEST_WINDOWS
    const numeric_conf<char> conf("de-CH");
    EXPECT_EQ(conf.decimal_point(), ".");
    EXPECT_EQ(conf.thousands_sep(), "\x92");
    EXPECT_FALSE(conf.grouping().empty());
#else
    GTEST_SKIP() << "Windows code pages only";
#endif
}

// The punctuation is a string: a UTF-8 locale's U+202F is three bytes, all of
// which the narrow configuration keeps, and grouping with it stays on.
TEST(NumericChar, AMultibyteSeparatorIsKeptWhole)
{
#if IOV2_TEST_LINUX_GLIBC
    const numeric_conf<char> conf("fr_FR.UTF-8");
    EXPECT_EQ(conf.thousands_sep(), "\xE2\x80\xAF");
    EXPECT_EQ(conf.decimal_point(), ",");
    EXPECT_FALSE(conf.grouping().empty());
#else
    GTEST_SKIP() << "fr_FR's U+202F is glibc's data";
#endif
}

// A separator of several characters is written whole between the groups, and
// read back whole.
TEST(NumericChar, AMultiCharacterSeparatorRoundTrips)
{
    const numeric<char> obj = facet_of(tuned()->groups({3}).separator("\xE2\x80\xAF").point(",").ptr());
    ios_base<char>      ios;
    const std::string   integer = "1\xE2\x80\xAF" "234\xE2\x80\xAF" "567";
    EXPECT_EQ(put_str(obj, ios, 1234567L), integer);
    expect_parses(obj, ios, integer, 1234567L);

    ios_base<char> fixed;
    fixed.setf(ios_defs::fixed);
    fixed.precision(2);
    const std::string real = "-1\xE2\x80\xAF" "234\xE2\x80\xAF" "567,25";
    EXPECT_EQ(put_str(obj, fixed, -1234567.25), real);
    expect_parses(obj, ios, real, -1234567.25);
}

// What was read on trial and turned out not to be the separator goes back: with
// U+202F (E2 80 AF) as the separator, a euro sign (E2 82 AC) after the number is
// left in the input, on either iterator.
TEST(NumericChar, APartlyMatchedSeparatorIsPutBack)
{
    const numeric<char> obj = facet_of(tuned()->groups({3}).separator("\xE2\x80\xAF").point(",").ptr());
    ios_base<char>      ios;
    expect_parses(obj, ios, std::string("100\xE2\x82\xAC"), 100L, "\xE2\x82\xAC");
    expect_parses(obj, ios, std::string("100\xE2\x82\xAC"), 100.0, "\xE2\x82\xAC");
}

// A separator cut short by the end of the input is put back too, and with it the report of
// the end that a stream would turn into eofbit: the two bytes are still there to read. A
// number that does end the input keeps the report.
TEST(NumericChar, ASeparatorCutShortAtTheEndLeavesTheInputNotAtItsEnd)
{
    const numeric<char> obj = facet_of(tuned()->groups({3}).separator("\xE2\x80\xAF").point(",").ptr());
    ios_base<char>      ios;
    // The report is taken before the rest is read, since reading it runs into the end.
    auto parse = [&](const std::string& input, const std::string& rest, bool saw_eof_exp)
    {
        SCOPED_TRACE(::testing::PrintToString(input));
        iochannel chan(mem_device{input});
        bool      saw_eof = false;
        auto      beg = ichannel_iterator(chan, &saw_eof);
        long      value = 0;
        auto      it = obj.get(beg, std::default_sentinel, ios, value);
        EXPECT_EQ(value, 100L);
        EXPECT_EQ(saw_eof, saw_eof_exp);
        EXPECT_EQ(std::string(it, decltype(it)()), rest);
    };

    parse("100\xE2\x80", "\xE2\x80", false);
    parse("100", "", true);
}

// The two may share a first character, as U+066C and U+066B do in UTF-8 (D9 AC,
// D9 AB): the character after it settles which one it is. An integer stops in
// front of the decimal point and leaves all of it in the input.
TEST(NumericChar, PunctuationSharingAFirstCharacterIsToldApart)
{
    const numeric<char> obj = facet_of(tuned()->groups({3}).separator("\xD9\xAC").point("\xD9\xAB").ptr());
    ios_base<char>      ios;
    const std::string   field = "1\xD9\xAC" "234\xD9\xAB" "25";
    expect_parses(obj, ios, field, 1234L, "\xD9\xAB" "25");
    expect_parses(obj, ios, field, 1234.25);
}

// Separators that parsing could not tell apart -- one a prefix of the other --
// turn grouping off, whoever configured them.
TEST(NumericChar, SeparatorsThatCannotBeToldApartTurnGroupingOff)
{
    const numeric<char> obj = facet_of(tuned()->groups({3}).separator("..").point(".").ptr());
    EXPECT_TRUE(obj.grouping().empty());
    ios_base<char> ios;
    EXPECT_EQ(put_str(obj, ios, 1234567L), "1234567");
}

TEST(NumericChar, AnEmptyDecimalPointIsRejected)
{
    EXPECT_THROW((void)facet_of(tuned()->point(std::string()).ptr()), io_error);
}

TEST(NumericChar, ABooleanIsOneOrZeroWithoutBoolalpha)
{
    ios_base<char>      ios;
    const numeric<char> obj = facet_for("C");
    EXPECT_EQ(put_str(obj, ios, true), "1");
    EXPECT_EQ(put_str(obj, ios, false), "0");
}

TEST(NumericChar, BoolalphaWritesTheLocaleNames)
{
    const numeric<char> obj = facet_of(tuned()->yes("ja").no("nein").ptr());
    ios_base<char>      ios;
    ios.setf(ios_defs::boolalpha);

    EXPECT_EQ(put_str(obj, ios, true), "ja");
    EXPECT_EQ(put_str(obj, ios, false), "nein");
}

TEST(NumericChar, ABooleanNameIsPaddedToTheWidth)
{
    const numeric<char> obj = facet_of(tuned()->yes("ja").ptr());

    ios_base<char> ios;
    ios.setf(ios_defs::boolalpha);
    ios.fill('*');

    ios.width(6);
    EXPECT_EQ(put_str(obj, ios, true), "****ja");
    ios.width(6);
    ios.setf(ios_defs::left, ios_defs::adjustfield);
    EXPECT_EQ(put_str(obj, ios, true), "ja****");

    ios.width(ios_defs::max_pad_count + 3);
    EXPECT_THROW((void)put_str(obj, ios, true), stream_error);
}

// The digits themselves are std::to_chars's answer, in whichever base the
// stream asked for; the facet's job starts after them.  Every width and
// signedness the facet accepts goes through a separate insert_int
// instantiation, so each is checked rather than one standing in for all.
TEST(NumericChar, AnIntegerIsWrittenAsToCharsWouldWriteIt)
{
    const numeric<char> obj = facet_for("C");

    const std::pair<ios_defs::fmtflags, int> bases[] = {
        {ios_defs::dec, 10}, {ios_defs::oct, 8}, {ios_defs::hex, 16},
    };

    auto check = [&](auto v)
    {
        using TVal = decltype(v);
        for (const auto& [flag, base] : bases)
        {
            SCOPED_TRACE(::testing::Message() << "base=" << base << " value=" << +v);
            ios_base<char> ios;
            ios.setf(flag, ios_defs::basefield);
            // A non-decimal base is written from the unsigned bit pattern, which
            // is what to_chars is handed here too.
            const std::string expected =
                (base == 10) ? digits_of(v)
                             : digits_of(static_cast<std::make_unsigned_t<TVal>>(v), base);
            EXPECT_EQ(put_str(obj, ios, v), expected);
        }
    };

    for (int v : {0, 1, 7, 42, -1, -42})
    {
        check(static_cast<short>(v));
        check(static_cast<int>(v));
        check(static_cast<long>(v));
        check(static_cast<long long>(v));
        check(static_cast<unsigned short>(v));
        check(static_cast<unsigned>(v));
        check(static_cast<unsigned long>(v));
        check(static_cast<unsigned long long>(v));
    }

    check(std::numeric_limits<short>::max());
    check(std::numeric_limits<int>::min());
    check(std::numeric_limits<long>::max());
    check(std::numeric_limits<long long>::min());
    check(std::numeric_limits<unsigned>::max());
    check(std::numeric_limits<unsigned long long>::max());
    check(1294967294UL);
}

// A negative value in a non-decimal base has no sign: what is written is the
// bit pattern.  Forming the magnitude in the signed type would overflow for the
// minimum, so this is also where that path is checked.
TEST(NumericChar, ANegativeValueOutsideBaseTenIsItsBitPattern)
{
    const numeric<char> obj = facet_for("C");

    ios_base<char> ios;
    ios.setf(ios_defs::hex, ios_defs::basefield);
    EXPECT_EQ(put_str(obj, ios, -1LL),
              digits_of(static_cast<unsigned long long>(-1LL), 16));

    ios_base<char>  decimal;
    const long long least = std::numeric_limits<long long>::min();
    EXPECT_EQ(put_str(obj, decimal, least), digits_of(least, 10));
}

TEST(NumericChar, ShowbaseWritesTheBasePrefix)
{
    const numeric<char> obj = facet_for("C");

    ios_base<char> hex;
    hex.setf(ios_defs::hex, ios_defs::basefield);
    hex.setf(ios_defs::showbase);
    EXPECT_EQ(put_str(obj, hex, 255L), "0xff");

    // Octal's prefix is a single leading zero, and zero already has one.
    ios_base<char> octal;
    octal.setf(ios_defs::oct, ios_defs::basefield);
    octal.setf(ios_defs::showbase);
    EXPECT_EQ(put_str(obj, octal, 64L), "0100");
    EXPECT_EQ(put_str(obj, octal, 0L), "0");

    // Decimal has no prefix to write.
    ios_base<char> decimal;
    decimal.setf(ios_defs::showbase);
    EXPECT_EQ(put_str(obj, decimal, 255L), "255");
}

TEST(NumericChar, UppercaseAffectsTheHexAlphabetAndItsPrefix)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;
    ios.setf(ios_defs::hex, ios_defs::basefield);
    ios.setf(ios_defs::showbase | ios_defs::uppercase);
    EXPECT_EQ(put_str(obj, ios, 255L), "0XFF");
}

TEST(NumericChar, ShowposWritesAPlusOnANonNegativeDecimal)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;
    ios.setf(ios_defs::showpos);

    EXPECT_EQ(put_str(obj, ios, 42L), "+42");
    EXPECT_EQ(put_str(obj, ios, 0L), "+0");
    EXPECT_EQ(put_str(obj, ios, -42L), "-42");
}

TEST(NumericChar, GroupingInsertsTheThousandsSeparator)
{
    ios_base<char> ios;

    EXPECT_EQ(put_str(facet_of(tuned()->groups({3}).separator(',').ptr()), ios, 1234567L),
              "1,234,567");
    EXPECT_EQ(put_str(facet_of(tuned()->groups({1}).separator('#').ptr()), ios, 1234L),
              "1#2#3#4");
    // The last entry of a grouping vector repeats, so {3,2} groups three then
    // twos all the way up.
    EXPECT_EQ(put_str(facet_of(tuned()->groups({3, 2}).separator(',').ptr()), ios, 12345678L),
              "1,23,45,678");
    EXPECT_EQ(put_str(facet_of(tuned()->groups({}).separator(',').ptr()), ios, 1234567L),
              "1234567");

    // A leading sign is not part of the number being grouped: it is copied
    // across on its own and the grouper is handed only what follows.
    const numeric<char> grouped = facet_of(tuned()->groups({3}).separator(',').point('.').ptr());
    EXPECT_EQ(put_str(grouped, ios, -1234567L), "-1,234,567");

    ios_base<char> shown;
    shown.setf(ios_defs::showpos);
    EXPECT_EQ(put_str(grouped, shown, 1234567L), "+1,234,567");

    // The same on the floating-point side, where the grouping stops at the
    // decimal point and the fraction is copied through ungrouped.
    ios_base<char> fixed;
    fixed.setf(ios_defs::fixed, ios_defs::floatfield);
    fixed.precision(3);
    EXPECT_EQ(put_str(grouped, fixed, -1234567.5), "-1,234,567.500");
}

TEST(NumericChar, AShortFieldIsPaddedToTheWidth)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;
    ios.fill('*');

    ios.width(8);
    EXPECT_EQ(put_str(obj, ios, 42L), "******42");

    ios.width(8);
    ios.setf(ios_defs::left, ios_defs::adjustfield);
    EXPECT_EQ(put_str(obj, ios, 42L), "42******");
}

// Under internal the sign stays anchored to the left and the fill goes between
// it and the digits, which is what lines a column of numbers up by their signs.
TEST(NumericChar, InternalPaddingSeparatesTheSignFromTheDigits)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;
    ios.fill('*');
    ios.width(8);
    ios.setf(ios_defs::internal, ios_defs::adjustfield);

    const std::string out = put_str(obj, ios, -42L);
    EXPECT_EQ(out, "-*****42");
}

// width() is one-shot: the field it sized is the only one it sizes.
TEST(NumericChar, TheWidthIsConsumedByOnePut)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;
    ios.fill('*');
    ios.width(8);

    EXPECT_EQ(put_str(obj, ios, 42L), "******42");
    EXPECT_EQ(ios.width(), 0u);
    EXPECT_EQ(put_str(obj, ios, 42L), "42");
}

// The floating-point digits come from the C library, so the check is that the
// stream's precision and float format reach it unchanged.
TEST(NumericChar, AFloatIsWrittenAsPrintfWouldWriteIt)
{
    const numeric<char> obj = facet_for("C");

    // long double takes the 'L' length modifier and float is promoted, so the
    // three widths reach printf by three different routes.
    auto check = [&](auto v, const char* fixed_spec, const char* sci_spec)
    {
        const std::tuple<ios_defs::fmtflags, const char*> formats[] = {
            {ios_defs::fixed, fixed_spec},
            {ios_defs::scientific, sci_spec},
        };

        for (const auto& [flag, spec] : formats)
            for (int precision : {0, 1, 6, 12})
            {
                SCOPED_TRACE(::testing::Message() << spec << " precision=" << precision << " value=" << (double)v);
                ios_base<char> ios;
                ios.setf(flag, ios_defs::floatfield);
                ios.precision(precision);

                char expected[512];
                std::snprintf(expected, sizeof expected, spec, precision, v);
                EXPECT_EQ(put_str(obj, ios, v), as_chars(expected));
            }
    };

    for (double v : {0.0, 1.0, 0.5, -3.25, 1234.5678, 1.7976931348623157e+308})
    {
        check(v, "%.*f", "%.*e");
        check(static_cast<long double>(v), "%.*Lf", "%.*Le");
    }
    for (float v : {0.0f, 1.0f, 0.5f, -3.25f, 1234.5678f})
        check(v, "%.*f", "%.*e");
}

TEST(NumericChar, ShowpointKeepsTheDecimalPoint)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;

    EXPECT_EQ(put_str(obj, ios, 1.0), "1");
    ios.setf(ios_defs::showpoint);
    const std::string out = put_str(obj, ios, 1.0);
    EXPECT_NE(out.find('.'), std::string::npos);
    EXPECT_GT(out.size(), 1u);
}

// The decimal point is the locale's, not the C library's, so a locale that
// spells it differently has to reach the output.
TEST(NumericChar, TheDecimalPointComesFromTheLocale)
{
    const numeric<char> obj = facet_of(tuned()->point(':').ptr());
    ios_base<char>      ios;
    ios.setf(ios_defs::fixed, ios_defs::floatfield);
    ios.precision(2);
    EXPECT_EQ(put_str(obj, ios, 1.5), "1:50");
}

// Grouping is a property of the integer part; the digits after the point are
// not grouped whatever the locale says.
TEST(NumericChar, GroupingAppliesToTheIntegerPartOnly)
{
    const numeric<char> obj = facet_of(tuned()->groups({3}).separator(',').point('.').ptr());
    ios_base<char>      ios;
    ios.setf(ios_defs::fixed, ios_defs::floatfield);
    ios.precision(4);
    EXPECT_EQ(put_str(obj, ios, 1234567.8125), "1,234,567.8125");
}

TEST(NumericChar, APointerIsHexadecimalWithItsPrefix)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;

    int         anchor = 0;
    const void* p      = &anchor;
    const std::string out = put_str(obj, ios, p);

    EXPECT_EQ(out.substr(0, 2), "0x");
    EXPECT_EQ(out, "0x" + digits_of(reinterpret_cast<std::uintptr_t>(p), 16));
}

// Formatting a pointer needs hex and showbase, but it borrows them: the stream
// is handed back exactly as it was.
TEST(NumericChar, FormattingAPointerLeavesTheStreamFlagsAlone)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;
    ios.setf(ios_defs::oct, ios_defs::basefield);
    ios.setf(ios_defs::uppercase);
    const ios_defs::fmtflags before = ios.flags();

    int         anchor = 0;
    const void* p      = &anchor;
    (void)put_str(obj, ios, p);

    EXPECT_EQ(ios.flags(), before);
    EXPECT_EQ(put_str(obj, ios, 64L), digits_of(64L, 8));
}

// Without boolalpha the field is an integer, and only 0 and 1 are booleans.
// Anything else is out of range, which by LWG 23 stores true and then fails.
TEST(NumericChar, WithoutBoolalphaOnlyZeroAndOneAreBooleans)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;

    expect_parses(obj, ios, "0", false);
    expect_parses(obj, ios, "1", true);
    expect_rejects(obj, ios, "2", true);
}

TEST(NumericChar, BoolalphaReadsTheLocaleNames)
{
    const numeric<char> obj = facet_of(tuned()->yes("ja").no("nein").ptr());
    ios_base<char>      ios;
    ios.setf(ios_defs::boolalpha);

    expect_parses(obj, ios, "ja", true);
    expect_parses(obj, ios, "nein", false);
    expect_rejects<bool>(obj, ios, "vielleicht");
}

// Two names that are the same word cannot be told apart, so a field matching
// both is not a boolean.  LWG 23 asks for false to be stored before the failure.
TEST(NumericChar, IdenticalBooleanNamesAreAmbiguous)
{
    const numeric<char> obj = facet_of(tuned()->yes("same").no("same").ptr());
    ios_base<char>      ios;
    ios.setf(ios_defs::boolalpha);

    expect_rejects(obj, ios, "same", false);
}

// Everything above reads a field the facet wrote through a different code path.
// This is the case that ties the two together across the bases and the sign.
TEST(NumericChar, WhatPutWritesGetReadsBack)
{
    const numeric<char> plain   = facet_for("C");
    const numeric<char> grouped = facet_of(tuned()->groups({3}).separator(',').ptr());

    const ios_defs::fmtflags bases[] = {ios_defs::dec, ios_defs::oct, ios_defs::hex};
    const long               values[] = {0, 1, 7, 42, 255, 1294967, -1, -42,
                                         std::numeric_limits<long>::max(),
                                         std::numeric_limits<long>::min()};

    for (const numeric<char>* obj : {&plain, &grouped})
        for (ios_defs::fmtflags base : bases)
            for (long v : values)
            {
                // A negative value outside base ten is written as a bit pattern
                // that reads back as an unsigned quantity, not as this value.
                if (base != ios_defs::dec && v < 0) continue;

                SCOPED_TRACE(::testing::Message() << "value=" << v);
                ios_base<char> writer;
                writer.setf(base, ios_defs::basefield);
                const std::string field = put_str(*obj, writer, v);

                ios_base<char> reader;
                reader.setf(base, ios_defs::basefield);
                expect_parses(*obj, reader, field, v);
            }

    // Each width and signedness parses through its own extract_int
    // instantiation, so the round trip is repeated for each of them.
    auto round_trip = [&](auto v)
    {
        SCOPED_TRACE(::testing::Message() << "value=" << +v);
        ios_base<char>    writer;
        const std::string field = put_str(plain, writer, v);
        ios_base<char>    reader;
        expect_parses(plain, reader, field, v);
    };

    round_trip(static_cast<short>(-7));
    round_trip(static_cast<int>(-70000));
    round_trip(static_cast<long long>(-7000000000LL));
    round_trip(static_cast<unsigned short>(7));
    round_trip(static_cast<unsigned>(4000000000U));
    round_trip(static_cast<unsigned long>(4000000000UL));
    round_trip(std::numeric_limits<unsigned long long>::max());
}

TEST(NumericChar, ALoneSignIsNotANumber)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;

    expect_rejects<long>(obj, ios, "-");
    expect_rejects<long>(obj, ios, "+");
    expect_rejects<double>(obj, ios, "+");
    expect_rejects<long>(obj, ios, "");
}

// A "0x" prefix is part of the number only where the base could be sixteen: an
// explicitly octal stream reads the zero and stops at the 'x'.
TEST(NumericChar, TheHexPrefixIsReadOnlyWhereHexIsPossible)
{
    const numeric<char> obj = facet_for("C");

    ios_base<char> octal;
    octal.setf(ios_defs::oct, ios_defs::basefield);
    expect_parses(obj, octal, "0x5", 0L, "x5");

    ios_base<char> hex;
    hex.setf(ios_defs::hex, ios_defs::basefield);
    expect_parses(obj, hex, "0x5", 5L);
    expect_parses(obj, hex, "0XFF", 255L);

    // With no base selected the prefix is what selects one.
    ios_base<char> automatic;
    automatic.setf(static_cast<ios_defs::fmtflags>(0), ios_defs::basefield);
    expect_parses(obj, automatic, "0x5", 5L);
    expect_parses(obj, automatic, "010", 8L);
    expect_parses(obj, automatic, "10", 10L);
}

TEST(NumericChar, ParsingStopsAtTheFirstForeignCharacter)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;

    expect_parses(obj, ios, "42abc", 42L, "abc");
    expect_parses(obj, ios, "42 ", 42L, " ");

    // A decimal point ends an integer rather than continuing it: the fraction
    // is not part of the number being read, whatever follows.
    expect_parses(obj, ios, "42.5", 42L, ".5");

    const numeric<char> grouped = facet_of(tuned()->groups({3}).separator(',').point('.').ptr());
    expect_parses(grouped, ios, "1,234.5", 1234L, ".5");
}

// A field larger than the target can hold stores the nearest extreme and then
// fails, which is what lets a caller tell overflow from a malformed field.
TEST(NumericChar, AnIntegerOutOfRangeStoresTheExtremeAndFails)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;

    expect_rejects(obj, ios, std::string(40, '9'), std::numeric_limits<long>::max());
    expect_rejects(obj, ios, "-" + std::string(40, '9'), std::numeric_limits<long>::min());

    std::string one_past_max = std::to_string(std::numeric_limits<long>::max());
    ASSERT_LT(one_past_max.back(), '9');
    ++one_past_max.back();
    expect_rejects(obj, ios, one_past_max, std::numeric_limits<long>::max());
}

// A group longer than the counter that measures it cannot be checked against
// the grouping, so it is not a number this locale could have written.
TEST(NumericChar, AnOversizedDigitGroupIsRejected)
{
    const numeric<char> obj = facet_of(tuned()->groups({3}).separator(',').ptr());
    ios_base<char>      ios;
    ios.setf(ios_defs::dec, ios_defs::basefield);

    // Leading zeros keep the running value at zero, so what the parse trips over
    // is the group length rather than an overflow.
    expect_rejects<long>(obj, ios, std::string(256, '0') + ",5");
    expect_rejects<long>(obj, ios, "0," + std::string(256, '0'));
}

TEST(NumericChar, AFloatingPointFieldRoundTrips)
{
    const numeric<char> obj = facet_for("C");

    auto round_trip = [&](auto v)
    {
        SCOPED_TRACE((double)v);
        ios_base<char> writer;
        writer.precision(std::numeric_limits<decltype(v)>::max_digits10);
        writer.setf(ios_defs::scientific, ios_defs::floatfield);
        const std::string field = put_str(obj, writer, v);

        ios_base<char> reader;
        expect_parses(obj, reader, field, v);
    };

    for (double v : {0.0, 1.0, 0.5, -3.25, 1234.5678, 2.2250738585072014e-308})
    {
        round_trip(v);
        round_trip(static_cast<long double>(v));
    }
    for (float v : {0.0f, 1.0f, 0.5f, -3.25f, 1234.5678f})
        round_trip(v);
}

TEST(NumericChar, ABareZeroIsAFloatingPointNumber)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;
    expect_parses(obj, ios, "0", 0.0);
}

TEST(NumericChar, AnExponentMarkerNeedsItsDigits)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;
    expect_rejects<double>(obj, ios, "1e");
}

// A magnitude that rounds to infinity is out of range for the target, so LWG 23
// applies here too: the finite extreme is stored before the failure.
TEST(NumericChar, AFloatOutOfRangeStoresTheFiniteExtremeAndFails)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;

    expect_rejects(obj, ios, "1e400", std::numeric_limits<double>::max());
    expect_rejects(obj, ios, "-1e400", -std::numeric_limits<double>::max());
}

// The same group-length limit as for integers, checked at each place the parse
// can decide a group has ended: a separator, the decimal point, the exponent
// marker, and the end of the input.
TEST(NumericChar, AnOversizedGroupIsRejectedAtEveryBoundary)
{
    const numeric<char> obj = facet_of(tuned()->groups({3}).separator(',').point('.').ptr());
    ios_base<char>      ios;
    const std::string   big(256, '1');

    expect_rejects<double>(obj, ios, big + ",5");
    expect_rejects<double>(obj, ios, "1," + big + ".5");
    expect_rejects<double>(obj, ios, "1," + big + "e5");
    expect_rejects<double>(obj, ios, "1," + big);
}

TEST(NumericChar, APointerRoundTrips)
{
    const numeric<char> obj = facet_for("C");

    int         anchor = 0;
    const void* p      = &anchor;

    ios_base<char>    writer;
    const std::string field = put_str(obj, writer, p);

    ios_base<char> reader;
    void*          back = nullptr;
    auto           it   = obj.get(field.begin(), field.end(), reader, back);
    EXPECT_EQ(back, p);
    EXPECT_EQ(it, field.end());
}

// The staging buffer for a formatted float is sized from an estimate, and these
// three are what the estimate used to get wrong: a precision past the 16 digits
// a double is usually printed with, hexfloat -- which fixed and scientific
// together select -- and a precision so high that the first pass cannot hold
// the result and the buffer has to be grown and the conversion redone.
TEST(NumericChar, AFloatTooLargeForTheFirstBufferIsStillWrittenWhole)
{
    const numeric<char> obj = facet_for("C");

    {
        ios_base<char> ios;
        ios.precision(20);
        ios.setf(ios_defs::fixed, ios_defs::floatfield);
        const std::string out = put_str(obj, ios, 1.12345678901234567890);

        const std::size_t point = out.find('.');
        ASSERT_NE(point, std::string::npos);
        EXPECT_EQ(out.size() - point - 1, 20u);
    }

    {
        ios_base<char> ios;
        ios.precision(6);
        ios.setf(ios_defs::fixed | ios_defs::scientific, ios_defs::floatfield);
        const std::string out = put_str(obj, ios, 1.2345);
        EXPECT_EQ(out.substr(0, 2), "0x");
    }

    {
        ios_base<char> ios;
        ios.precision(200);
        ios.setf(ios_defs::scientific, ios_defs::floatfield);
        const std::string out = put_str(obj, ios, 1.0);

        const std::size_t point = out.find('.');
        ASSERT_NE(point, std::string::npos);
        const std::size_t exponent = out.find('e', point);
        ASSERT_NE(exponent, std::string::npos);
        EXPECT_EQ(exponent - point - 1, 200u);
    }
}

TEST(NumericChar, FloatingPointPaddingHonoursEveryAdjustmentPrefix)
{
    const numeric<char> obj = facet_for("C");

    ios_base<char> left;
    left.setf(ios_defs::fixed, ios_defs::floatfield);
    left.setf(ios_defs::left, ios_defs::adjustfield);
    left.precision(1);
    left.fill('*');
    left.width(8);
    EXPECT_EQ(put_str(obj, left, 1.5), "1.5*****");

    ios_base<char> signed_internal;
    signed_internal.setf(ios_defs::fixed, ios_defs::floatfield);
    signed_internal.setf(ios_defs::internal, ios_defs::adjustfield);
    signed_internal.precision(1);
    signed_internal.fill('*');
    signed_internal.width(8);
    EXPECT_EQ(put_str(obj, signed_internal, -1.5), "-****1.5");

    ios_base<char> hexadecimal_internal;
    hexadecimal_internal.setf(ios_defs::fixed | ios_defs::scientific,
                               ios_defs::floatfield);
    hexadecimal_internal.setf(ios_defs::internal, ios_defs::adjustfield);
    hexadecimal_internal.setf(ios_defs::uppercase);
    hexadecimal_internal.precision(1);
    hexadecimal_internal.fill('*');
    // The hex digits are the C library's: "0X1.8P+0" on glibc and macOS, all 13
    // a double has on the UCRT. Four fill characters go after the prefix either way.
    char hex[64];
    std::snprintf(hex, sizeof hex, "%A", 1.5);
    const std::string hex_text(hex);
    hexadecimal_internal.width(hex_text.size() + 4);
    EXPECT_EQ(put_str(obj, hexadecimal_internal, 1.5), "0X****" + hex_text.substr(2));

    ios_base<char> excessive;
    excessive.width(ios_defs::max_pad_count + 32);
    EXPECT_THROW((void)put_str(obj, excessive, 1.5), stream_error);

    ios_base<char> ambiguous;
    ambiguous.setf(ios_defs::fixed, ios_defs::floatfield);
    ambiguous.precision(1);
    ambiguous.fill('1');
    ambiguous.width(8);
    EXPECT_THROW((void)put_str(obj, ambiguous, 2.5), stream_error);
}

// Padding a field whose text begins with a '0' makes the pad path look at what
// follows it, because "0x" and "0X" are a base prefix that internal adjustment
// must not be inserted into.  A float formatted as "0.5" is the shortest way to
// reach that probe with something that is not a prefix.
TEST(NumericChar, PaddingAValueThatStartsWithAZeroIsNotAPrefix)
{
    const numeric<char> obj = facet_for("C");

    ios_base<char> ios;
    ios.width(10);
    const std::string out = put_str(obj, ios, 0.5);
    EXPECT_EQ(out.size(), 10u);
    EXPECT_EQ(out.substr(out.size() - 3), "0.5");

    ios_base<char> internal;
    internal.setf(ios_defs::hex, ios_defs::basefield);
    internal.setf(ios_defs::showbase);
    internal.setf(ios_defs::internal, ios_defs::adjustfield);
    internal.fill('*');
    internal.width(8);
    EXPECT_EQ(put_str(obj, internal, 255L), "0x****ff");
}

// The same rule as for a currency field: a run of fill that a reader would take
// for part of the number is refused rather than written.
TEST(NumericChar, AFillThatWouldChangeTheNumberIsRejected)
{
    const numeric<char> obj = facet_for("C");

    auto put = [&obj](char fill, ios_defs::fmtflags adjust, long v)
    {
        ios_base<char> ios;
        ios.fill(fill);
        ios.width(8);
        ios.setf(adjust, ios_defs::adjustfield);
        std::string out;
        try
        {
            obj.put(std::back_inserter(out), ios, v);
        }
        catch (const stream_error&)
        {
            return std::string();
        }
        return out;
    };

    // A digit in front of the digits reads as part of the number.
    EXPECT_EQ(put('1', ios_defs::internal, 42L), "");
    EXPECT_EQ(put('9', ios_defs::right, 42L), "");
    // A leading zero reads as the same number.
    EXPECT_EQ(put('0', ios_defs::internal, 42L), "00000042");
    // A '-' in front of a positive number would make it negative.
    EXPECT_EQ(put('-', ios_defs::internal, 42L), "");
    EXPECT_EQ(put('-', ios_defs::internal, -42L), "------42");
    // A '+' in front of a negative number would cancel its sign; in front of a
    // positive one it says what was already true.
    EXPECT_EQ(put('+', ios_defs::internal, -42L), "");
    EXPECT_EQ(put('+', ios_defs::internal, 42L), "++++++42");

    // The decimal point binds to whatever digits follow it.
    EXPECT_EQ(put('.', ios_defs::internal, 42L), "");
    EXPECT_EQ(put('.', ios_defs::left, 42L), "42......");

    // Anything that cannot be read into a number is fine.
    EXPECT_EQ(put('*', ios_defs::internal, 42L), "******42");
    EXPECT_EQ(put(' ', ios_defs::right, 42L), "      42");
}

// A grouped float stops at the first character that is not part of a number,
// which is the same rule as for an integer but reached through the float scan.
TEST(NumericChar, AGroupedFloatAlsoStopsAtTheFirstForeignCharacter)
{
    const numeric<char> obj = facet_of(tuned()->groups({3}).separator(',').point('.').ptr());
    ios_base<char>      ios;

    expect_parses(obj, ios, "1,234.5abc", 1234.5, "abc");
    expect_parses(obj, ios, "1,234.5,6", 1234.5, ",6");
}

// A sign is read in two places -- in front of the mantissa and in front of the
// exponent -- by the same test, so both spellings have to be tried in both
// positions.
TEST(NumericChar, AFloatingPointSignIsReadInBothPositions)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;

    expect_parses(obj, ios, "+1.5", 1.5);
    expect_parses(obj, ios, "-1.5", -1.5);
    expect_parses(obj, ios, "1.5e+3", 1500.0);
    expect_parses(obj, ios, "1.5e-3", 0.0015);
    expect_parses(obj, ios, "+1.5E+3", 1500.0);
    expect_parses(obj, ios, "-1.5E-3", -0.0015);
    expect_parses(obj, ios, "1.5e3", 1500.0);
}

// A locale is free to nominate a character that is also a sign, and punctuation
// wins: the decimal point is read as a decimal point, not as the start of a
// number that never arrives.
TEST(NumericChar, PunctuationIsNotReadAsASign)
{
    const numeric<char> obj = facet_of(tuned()->point('-').groups({}).ptr());
    ios_base<char>      ios;
    expect_parses(obj, ios, "1-5", 1.5);
}

// The two names are matched together and the longer win decides, so a name that
// is a prefix of the other must not end the match early.  An empty name matches
// nothing at all rather than matching immediately.
TEST(NumericChar, OneBooleanNameMayBeAPrefixOfTheOther)
{
    ios_base<char> ios;
    ios.setf(ios_defs::boolalpha);

    const numeric<char> prefixed = facet_of(tuned()->yes("yes").no("y").ptr());
    expect_parses(prefixed, ios, "yes", true);
    expect_parses(prefixed, ios, "yes!", true, "!");
    expect_parses(prefixed, ios, "y", false);

    const numeric<char> other_way = facet_of(tuned()->yes("y").no("yes").ptr());
    expect_parses(other_way, ios, "yes", false);
    expect_parses(other_way, ios, "y", true);

    const numeric<char> unnamed = facet_of(tuned()->yes("true").no("").ptr());
    expect_parses(unnamed, ios, "true", true);
    expect_rejects<bool>(unnamed, ios, "");
}

// Grouping splits the text at the decimal point, so a float printed without one
// is the case where there is no split to make and the whole run is the integer
// part.  The sign in front of it is copied across separately, whichever it is.
TEST(NumericChar, AGroupedFloatIsGroupedWithOrWithoutAPoint)
{
    const numeric<char> obj = facet_of(tuned()->groups({3}).separator(',').point('.').ptr());

    ios_base<char> no_point;
    no_point.setf(ios_defs::fixed, ios_defs::floatfield);
    no_point.precision(0);
    EXPECT_EQ(put_str(obj, no_point, 1234567.0), "1,234,567");
    EXPECT_EQ(put_str(obj, no_point, -1234567.0), "-1,234,567");

    ios_base<char> shown;
    shown.setf(ios_defs::fixed, ios_defs::floatfield);
    shown.setf(ios_defs::showpos);
    shown.precision(1);
    EXPECT_EQ(put_str(obj, shown, 1234567.5), "+1,234,567.5");
}

// Infinity and NaN are words, not numbers, so there is nothing in them to group
// however the locale would like its thousands separated.
TEST(NumericChar, InfinityAndNotANumberAreNotGrouped)
{
    const numeric<char> obj = facet_of(tuned()->groups({3}).separator(',').point('.').ptr());
    ios_base<char>      ios;

    const std::string inf = put_str(obj, ios, std::numeric_limits<double>::infinity());
    const std::string nan = put_str(obj, ios, std::numeric_limits<double>::quiet_NaN());
    EXPECT_EQ(inf.find(','), std::string::npos);
    EXPECT_EQ(nan.find(','), std::string::npos);
    EXPECT_EQ(put_str(obj, ios, -std::numeric_limits<double>::infinity()), "-" + inf);
}

// A leading zero is a base prefix only where the base could still be decided.
// Under an explicit base it is just a digit, and the digits after it belong to
// the same number.
TEST(NumericChar, ALeadingZeroUnderAnExplicitBaseIsJustADigit)
{
    const numeric<char> obj = facet_for("C");

    ios_base<char> hex;
    hex.setf(ios_defs::hex, ios_defs::basefield);
    expect_parses(obj, hex, "0ff", 255L);
    expect_parses(obj, hex, "00", 0L);

    ios_base<char> octal;
    octal.setf(ios_defs::oct, ios_defs::basefield);
    expect_parses(obj, octal, "017", 15L);
}

// A field has to hold at least one digit to be a number.  A point or an exponent
// on its own is not one, and neither is a second point after the first.
TEST(NumericChar, AFloatingPointFieldNeedsAtLeastOneDigit)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;

    expect_rejects<double>(obj, ios, ".");
    expect_rejects<double>(obj, ios, "e5");
    expect_rejects<double>(obj, ios, ".e5");

    // Past the first point or exponent, a second one ends the field rather than
    // extending it.
    expect_parses(obj, ios, "1.5.5", 1.5, ".5");
    expect_parses(obj, ios, "1e5e5", 100000.0, "e5");
    expect_parses(obj, ios, "1.5e5.5", 150000.0, ".5");
}

// A locale may nominate a character that is also a sign.  Punctuation wins, so
// the integer scanner reads it as the separator it was declared to be rather
// than as the sign it looks like.
TEST(NumericChar, AnIntegerSignIsNotReadWhenItIsPunctuation)
{
    const numeric<char> obj = facet_of(tuned()->groups({3}).separator('-').point('.').ptr());
    ios_base<char>      ios;
    expect_parses(obj, ios, "1-234", 1234L);
}

// A group is closed and measured at every place the scan can decide one has
// ended: a separator, the decimal point, the exponent marker, and the end of the
// field.  A grouping that does not match at any of them is not this locale's.
TEST(NumericChar, AFloatIsGroupCheckedAtEveryBoundary)
{
    const numeric<char> obj = facet_of(tuned()->groups({3}).separator(',').point('.').ptr());
    ios_base<char>      ios;

    expect_parses(obj, ios, "1,234", 1234.0);
    expect_parses(obj, ios, "1,234.5", 1234.5);
    expect_parses(obj, ios, "1,234e2", 123400.0);
    expect_rejects<double>(obj, ios, "12,34");
    expect_rejects<double>(obj, ios, "12,34.5");
    expect_rejects<double>(obj, ios, "12,34e2");
}

// A name nobody spelled matches nothing: a zero-length name would otherwise
// match at once, before the other one had a chance to.
TEST(NumericChar, AnEmptyBooleanNameMatchesNothing)
{
    ios_base<char> ios;
    ios.setf(ios_defs::boolalpha);

    const numeric<char> no_true = facet_of(tuned()->yes("").no("false").ptr());
    expect_parses(no_true, ios, "false", false);
    expect_rejects<bool>(no_true, ios, "true");
}

// Every floating-point width parses through its own instantiation of the
// scanner, so the fields that are not numbers have to be refused by each of
// them rather than by whichever one happened to be tried.
TEST(NumericChar, EveryFloatingPointWidthRefusesTheSameNonNumbers)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;

    auto refuses = [&](auto tag)
    {
        using TVal = decltype(tag);
        const std::string not_numbers[] = {".", "e5", ".e5", "+", "-", "", "1e"};
        for (const std::string& input : not_numbers)
        {
            SCOPED_TRACE(::testing::PrintToString(input));
            expect_rejects<TVal>(obj, ios, input);
        }
        // And accepts the same shapes it should, so the other side of each of
        // those tests is taken too.
        expect_parses(obj, ios, "1", TVal{1});
        expect_parses(obj, ios, "1.5", TVal{1.5});
        expect_parses(obj, ios, "1e2", TVal{100});
        expect_parses(obj, ios, "1.5e2", TVal{150});
        expect_parses(obj, ios, "1.5.5", TVal{1.5}, ".5");
        expect_parses(obj, ios, "1e5e5", TVal{100000}, "e5");
    };

    refuses(0.0f);
    refuses(0.0);
    refuses(0.0L);
}

// The sign test is guarded by the punctuation test in both scanners, so a
// locale that spells its separator '-' cannot have a field read as negative:
// the '-' is a separator that has arrived before any digits, which is not a
// number at all.
TEST(NumericChar, ALeadingPunctuationSignIsNotASign)
{
    const numeric<char> obj = facet_of(tuned()->groups({3}).separator('-').point('+').ptr());
    ios_base<char>      ios;

    expect_rejects<long>(obj, ios, "-234");
    expect_rejects<double>(obj, ios, "-234");

    // The same characters in the places the locale put them are punctuation and
    // parse as such -- including a leading '+', which here opens the fraction of
    // a number with no integer part rather than announcing a positive one.
    expect_parses(obj, ios, "1-234", 1234L);
    expect_parses(obj, ios, "1-234+5", 1234.5);
    expect_parses(obj, ios, "+5", 0.5);
}

// A grouping vector ending in zero says "and no further grouping beyond this",
// so the widths after it are unbounded rather than repeating the last entry.
TEST(NumericChar, AZeroEndsTheGroupingRule)
{
    const numeric<char> obj = facet_of(tuned()->groups({3, 0}).separator(',').ptr());
    ios_base<char>      ios;

    EXPECT_EQ(put_str(obj, ios, 1234567L), "1234,567");
    expect_parses(obj, ios, "1234,567", 1234567L);
    expect_parses(obj, ios, "1,567", 1567L);
    expect_rejects<long>(obj, ios, "1234,56");
}

TEST(NumericChar, PosixGroupingSentinelsAreCanonicalised)
{
    std::vector<uint8_t> no_grouping = {static_cast<uint8_t>(CHAR_MAX), 3};
    FacetHelper::adjust_grouping(no_grouping);
    EXPECT_TRUE(no_grouping.empty());

    std::vector<uint8_t> stopped = {3, 2, static_cast<uint8_t>(CHAR_MAX), 1};
    FacetHelper::adjust_grouping(stopped);
    EXPECT_EQ(stopped, (std::vector<uint8_t>{3, 2, 0}));
}

namespace
{
    // One padded field, written and then read back under the same ios_base. The
    // writer refusing the fill is a legitimate outcome, reported by returning
    // false; whatever it does write has to read back as the same value, leaving
    // behind nothing but the fill that trails a `left` field.
    template <typename TVal>
    bool expect_reads_back(const numeric<char>& obj, ios_base<char>& io, TVal v)
    {
        std::string text;
        try
        {
            io.width(10);
            text = put_str(obj, io, v);
        }
        catch (const stream_error&)
        {
            return false;
        }

        SCOPED_TRACE(::testing::PrintToString(text));
        for (bool streamed : {false, true})
        {
            SCOPED_TRACE(streamed ? "iochannel iterator" : "string iterator");
            const auto r = streamed ? parse_over_a_stream(obj, io, text, TVal{})
                                    : parse_over_pointers(obj, io, text, TVal{});
            EXPECT_TRUE(r.ok);
            EXPECT_EQ(r.value, v);
            EXPECT_EQ(r.rest.find_first_not_of(io.fill()), std::string::npos) << r.rest;
        }
        return true;
    }
}

// The promise setfill makes: a padded field the writer lets through reads back
// as the same value under the same flags and fill. Every fill that has a meaning
// somewhere in a number is tried in every adjustment, against a grouped facet as
// well as a plain one, and only the inert fills are required to be accepted.
TEST(NumericChar, EveryPaddedFieldTheWriterAcceptsReadsBack)
{
    const numeric<char> plain   = facet_for("C");
    const numeric<char> grouped = facet_of(tuned()->groups({3}).separator(',').point('.').ptr());

    for (const char fill : std::string(" *_01+-.,xXeEaft"))
        for (const auto adjust : {ios_defs::left, ios_defs::right, ios_defs::internal})
            for (const numeric<char>* obj : {&plain, &grouped})
            {
                SCOPED_TRACE(std::string("fill '") + fill + "', adjust "
                             + std::to_string(adjust) + (obj == &grouped ? ", grouped" : ""));
                const bool inert = fill == ' ' || fill == '*' || fill == '_';

                const auto check = [&](auto setup, auto v)
                {
                    ios_base<char> io;
                    io.fill(fill);
                    io.setf(adjust, ios_defs::adjustfield);
                    io.precision(1);
                    setup(io);
                    const bool accepted = expect_reads_back(*obj, io, v);
                    if (inert)
                    {
                        EXPECT_TRUE(accepted) << ::testing::PrintToString(v);
                    }
                };
                const auto as_is     = [](ios_base<char>&) {};
                const auto showpos   = [](ios_base<char>& io) { io.setf(ios_defs::showpos); };
                const auto hex       = [](ios_base<char>& io) { io.setf(ios_defs::hex, ios_defs::basefield); };
                const auto hex_base  = [](ios_base<char>& io)
                {
                    io.setf(ios_defs::hex, ios_defs::basefield);
                    io.setf(ios_defs::showbase);
                };
                const auto hex_upper = [](ios_base<char>& io)
                {
                    io.setf(ios_defs::hex, ios_defs::basefield);
                    io.setf(ios_defs::showbase | ios_defs::uppercase);
                };
                const auto oct_base  = [](ios_base<char>& io)
                {
                    io.setf(ios_defs::oct, ios_defs::basefield);
                    io.setf(ios_defs::showbase);
                };
                const auto fixed     = [](ios_base<char>& io) { io.setf(ios_defs::fixed, ios_defs::floatfield); };
                const auto sci       = [](ios_base<char>& io) { io.setf(ios_defs::scientific, ios_defs::floatfield); };
                const auto alpha     = [](ios_base<char>& io) { io.setf(ios_defs::boolalpha); };

                check(as_is, 0L);
                check(as_is, 42L);
                check(as_is, -42L);
                check(as_is, 12345L);
                check(as_is, -12345L);
                check(showpos, 42L);
                check(hex, 0UL);
                check(hex, 0xabUL);
                check(hex_base, 0xabUL);
                check(hex_upper, 0xabUL);
                check(oct_base, 8UL);
                check(fixed, 3.5);
                check(fixed, -3.5);
                check(fixed, 1234.5);
                check(sci, 4500.0);
                check(as_is, true);
                check(as_is, false);
                check(alpha, true);
                check(alpha, false);
            }
}

// What extraction would carry on reading past the value is refused there, even
// though a person reads the field right: "4.5eeeee" is an unfinished exponent,
// "0xxxxx" an 0x prefix with no digits, and "42,,,," malformed grouping. Each is
// fine where the parser has no such reading of it.
TEST(NumericChar, AFillTheParserWouldCarryOnWithAfterTheValueIsRejected)
{
    const numeric<char> plain   = facet_for("C");
    const numeric<char> grouped = facet_of(tuned()->groups({3}).separator(',').ptr());

    const auto put = [](const numeric<char>& obj, char fill, ios_defs::fmtflags adjust,
                        ios_defs::fmtflags flags, auto v)
    {
        ios_base<char> ios;
        ios.fill(fill);
        ios.width(8);
        ios.precision(1);
        ios.setf(adjust, ios_defs::adjustfield);
        ios.setf(flags & ~ios_defs::basefield);
        if (flags & ios_defs::basefield)
            ios.setf(flags & ios_defs::basefield, ios_defs::basefield);
        try
        {
            return put_str(obj, ios, v);
        }
        catch (const stream_error&)
        {
            return std::string();
        }
    };

    EXPECT_EQ(put(plain, 'e', ios_defs::left, ios_defs::fixed, 4.5), "");
    EXPECT_EQ(put(plain, 'E', ios_defs::left, ios_defs::fixed, 4.5), "");
    EXPECT_EQ(put(plain, 'e', ios_defs::right, ios_defs::fixed, 4.5), "eeeee4.5");
    EXPECT_EQ(put(plain, 'e', ios_defs::left, ios_defs::fmtflags{}, 42L), "42eeeeee");

    EXPECT_EQ(put(plain, 'x', ios_defs::left, ios_defs::hex, 0L), "");
    EXPECT_EQ(put(plain, 'X', ios_defs::left, ios_defs::hex, 0L), "");
    EXPECT_EQ(put(plain, 'x', ios_defs::right, ios_defs::hex, 0L), "xxxxxxx0");
    EXPECT_EQ(put(plain, 'x', ios_defs::left, ios_defs::fmtflags{}, 0L), "0xxxxxxx");

    EXPECT_EQ(put(grouped, ',', ios_defs::left, ios_defs::fmtflags{}, 42L), "");
    EXPECT_EQ(put(grouped, ',', ios_defs::left, ios_defs::fixed, 4.5), "");
    EXPECT_EQ(put(grouped, ',', ios_defs::right, ios_defs::fmtflags{}, 12345L), ",,12,345");
    EXPECT_EQ(put(plain, ',', ios_defs::left, ios_defs::fmtflags{}, 42L), "42,,,,,,");

    // Leading zeros join the first group, so zero padding and a separator do not
    // mix; a grouped value too short to carry a separator still takes it.
    EXPECT_EQ(put(grouped, '0', ios_defs::right, ios_defs::fmtflags{}, 12345L), "");
    EXPECT_EQ(put(grouped, '0', ios_defs::internal, ios_defs::fmtflags{}, -12345L), "");
    EXPECT_EQ(put(grouped, '0', ios_defs::right, ios_defs::fixed, 1234.5), "");
    EXPECT_EQ(put(grouped, '0', ios_defs::right, ios_defs::fmtflags{}, 42L), "00000042");
    EXPECT_EQ(put(grouped, '0', ios_defs::right, ios_defs::fixed, 4.5), "000004.5");
}

// Under boolalpha the field is a name, so a digit fill is harmless, but a fill in
// front that starts either name would read as a different word.
TEST(NumericChar, ABoolalphaFillThatStartsANameIsRejectedInFrontOfIt)
{
    const numeric<char> obj = facet_for("C");

    const auto put = [&obj](char fill, ios_defs::fmtflags adjust, bool v)
    {
        ios_base<char> ios;
        ios.fill(fill);
        ios.width(6);
        ios.setf(ios_defs::boolalpha);
        ios.setf(adjust, ios_defs::adjustfield);
        try
        {
            return put_str(obj, ios, v);
        }
        catch (const stream_error&)
        {
            return std::string();
        }
    };

    EXPECT_EQ(put('t', ios_defs::right, true), "");
    EXPECT_EQ(put('f', ios_defs::right, true), "");
    EXPECT_EQ(put('t', ios_defs::left, true), "truett");
    EXPECT_EQ(put('0', ios_defs::right, false), "0false");
}

// fill is sticky stream state, so whatever it is set to must not get in the way of
// a field that carries no padding at all.
TEST(NumericChar, AStickyFillDoesNotGetInTheWayOfAnUnpaddedField)
{
    const numeric<char> plain   = facet_for("C");
    const numeric<char> grouped = facet_of(tuned()->groups({3}).separator(',').ptr());

    ios_base<char> zero;
    zero.fill('0');
    expect_parses(plain, zero, "0", 0L);
    expect_parses(plain, zero, "007", 7L);

    ios_base<char> minus;
    minus.fill('-');
    expect_parses(plain, minus, "-42", -42L);
    expect_parses(plain, minus, "42", 42L);
    expect_parses(plain, minus, "-3.5", -3.5);

    ios_base<char> point;
    point.fill('.');
    expect_parses(plain, point, ".5", 0.5);

    ios_base<char> ex;
    ex.fill('x');
    ex.setf(ios_defs::hex, ios_defs::basefield);
    expect_parses(plain, ex, "0x1f", 31L);

    ios_base<char> separator;
    separator.fill(',');
    expect_parses(grouped, separator, "1,234", 1234L);

    ios_base<char> letter;
    letter.fill('t');
    letter.setf(ios_defs::boolalpha);
    expect_parses(plain, letter, "true", true);
}

// Fill after a `left` field stays in the input; the next field skips it in front
// of itself, so padded fields can be read one after another.
TEST(NumericChar, FillTrailingAFieldIsSkippedByTheNextOne)
{
    const numeric<char> obj = facet_for("C");
    ios_base<char>      ios;
    ios.fill('*');

    expect_parses(obj, ios, "42****17****", 42L, "****17****");
    expect_parses(obj, ios, "****17****", 17L, "****");
    expect_parses(obj, ios, "3.5**-1.5**", 3.5, "**-1.5**");
    expect_parses(obj, ios, "**-1.5**", -1.5, "**");
}

// glibc's localeconv() fills one lconv for the whole process, so two threads reading different
// locales' punctuation through it could each get the other's. Reading it must leave that lconv
// alone, and give what localeconv() gives.
TEST(NumericChar, ReadingThePunctuationLeavesTheSharedLconvAlone)
{
#if IOV2_TEST_LINUX_GLIBC
    const clocale_wrapper english("en_US.UTF-8");
    for (const char* name : {"C", "en_US.UTF-8", "de_DE.UTF-8", "fr_FR.UTF-8"})
    {
        SCOPED_TRACE(name);
        const clocale_wrapper   loc(name);
        const detail::posix_locale_scope outer(loc.handle());
        const lconv             expected = *std::localeconv();
        const lconv*            shared = nullptr;
        {
            const detail::posix_locale_scope inner(english.handle());
            shared = std::localeconv();
        }
        const lconv             before = *shared;
        const detail::numeric_raw_punct got = detail::numeric_read_punct(loc);

        EXPECT_EQ(shared->decimal_point, before.decimal_point);
        EXPECT_EQ(shared->thousands_sep, before.thousands_sep);
        EXPECT_EQ(shared->grouping, before.grouping);

        EXPECT_EQ(got.decimal_point, expected.decimal_point);
        EXPECT_EQ(got.thousands_sep, expected.thousands_sep);
        EXPECT_EQ(got.grouping, expected.grouping);
    }
#else
    GTEST_SKIP() << "the shared lconv is glibc's";
#endif
}

// A self-move changes nothing, as for every IOv2 type with state of its own. Defaulted, the
// move assignment emptied the punctuation strings and the grouping.
TEST(NumericChar, ASelfMoveKeepsThePunctuation)
{
    numeric<char> obj = facet_for("de_DE.UTF-8");
    const numeric<char> expected = obj;
    auto& alias = obj;
    obj = std::move(alias);

    EXPECT_EQ(obj.decimal_point(), expected.decimal_point());
    EXPECT_EQ(obj.thousands_sep(), expected.thousands_sep());
    EXPECT_EQ(obj.grouping(), expected.grouping());
    EXPECT_FALSE(obj.decimal_point().empty());
}
