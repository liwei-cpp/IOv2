// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * Input that is not at its end and has no character left.
 *
 * A device may learn of its end only by reading (a file shortened after it was opened), and
 * the bytes left may decode to nothing (the `ESC ( B` that ends a text in ISO-2022-JP, as
 * IOv2 itself writes it). is_eof() is false in both. The parsers are written as
 * `while (beg != end) { c = *beg; ... }`, so the comparison has to answer for the character:
 * when it went by is_eof() alone, `*beg` threw eof_error through the parser, the value was
 * dropped, and the stream reported eofbit alone -- `if (is >> v)` held with v not written.
 */
#include <IOv2/common/defs.h>
#include <IOv2/cvt/code_cvt.h>
#include <IOv2/cvt/root_cvt.h>
#include <IOv2/device/mem_device.h>
#include <IOv2/io/io_base.h>
#include <IOv2/io/io_manip.h>
#include <IOv2/io/iochannel.h>
#include <IOv2/io/iochannel_iterator.h>
#include <IOv2/io/istream.h>
#include <IOv2/io/ostream.h>
#include <IOv2/io/traits/arithmetic.h>
#include <IOv2/io/traits/char_and_str.h>
#include <IOv2/io/traits/tm.h>
#include <IOv2/locale/locale.h>

#include <support/platform_macros.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <ctime>
#include <iterator>
#include <string>
#include <type_traits>
#include <utility>

#if IOV2_TEST_LINUX_GLIBC
#include <support/stateful_locale.h>
#endif

using namespace IOv2;

namespace
{
    // Reports its end only once a read has returned nothing.
    class late_end_device
    {
    public:
        using char_type = char;

        explicit late_end_device(std::string info) : m_str(std::move(info)) {}

        bool deof() const { return m_ended; }

        std::size_t dget(char* s, std::size_t n)
        {
            const std::size_t got = (std::min)(n, m_str.size() - m_pos);
            std::copy_n(m_str.data() + m_pos, got, s);
            m_pos += got;
            if (n != 0 && got == 0) m_ended = true;
            return got;
        }

    private:
        std::string m_str;
        std::size_t m_pos = 0;
        bool        m_ended = false;
    };

    // Knows its end, and throws when read there.
    class strict_end_device
    {
    public:
        using char_type = char;

        explicit strict_end_device(std::string info) : m_str(std::move(info)) {}

        bool deof() const { return m_pos == m_str.size(); }

        std::size_t dget(char* s, std::size_t n)
        {
            if (deof()) throw device_error("strict_end_device::dget: read at the end");
            const std::size_t got = (std::min)(n, m_str.size() - m_pos);
            std::copy_n(m_str.data() + m_pos, got, s);
            m_pos += got;
            return got;
        }

    private:
        std::string m_str;
        std::size_t m_pos = 0;
    };

    istream<late_end_device, char> late(std::string text)
    {
        return {late_end_device{std::move(text)}, locale<char>("C")};
    }

    template <typename TStream>
    void expect_read_to_the_end(const TStream& is)
    {
        EXPECT_TRUE(static_cast<bool>(is));
        EXPECT_TRUE(is.eof());
    }

    // Reads three characters without asking whether they are there.
    struct three_chars { int read = 0; };
}

namespace IOv2
{
template <typename TChar>
struct io_traits<TChar, three_chars>
{
    template <typename TIter, std::sentinel_for<TIter> TSent>
        requires (std::is_same_v<TChar, typename TIter::value_type>)
    static TIter sread(TIter it, TSent, ios_base<TChar>&, const locale<TChar>&, three_chars& v)
    {
        for (int i = 0; i < 3; ++i, ++it)
            (void)*it;
        v.read = 3;
        return it;
    }
};
}

TEST(IstreamEndWithoutACharacter, TheIteratorIsAtItsEnd)
{
    ichannel in{late_end_device{"ab"}};
    std::string got;
    for (ichannel_iterator it(in); it != std::default_sentinel; ++it)
        got.push_back(*it);
    EXPECT_EQ(got, "ab");
}

TEST(IstreamEndWithoutACharacter, AValueThatEndsTheInputIsKept)
{
    {
        auto is = late("123");
        int v = -7;
        is >> v;
        EXPECT_EQ(v, 123);
        expect_read_to_the_end(is);
    }
    {
        auto is = late("1.5");
        double v = -7;
        is >> v;
        EXPECT_EQ(v, 1.5);
        expect_read_to_the_end(is);
    }
    {
        auto is = late("true");
        bool v = false;
        is.setf(ios_defs::boolalpha);
        is >> v;
        EXPECT_TRUE(v);
        expect_read_to_the_end(is);
    }
    {
        auto is = late("word");
        std::string v;
        is >> v;
        EXPECT_EQ(v, "word");
        expect_read_to_the_end(is);
    }
    {
        auto is = late("March");
        std::tm tm{};
        is >> get_time(&tm, "%B");
        EXPECT_EQ(tm.tm_mon, 2);
        expect_read_to_the_end(is);
    }
}

// No character at all: a failure, as for any input that is empty.
TEST(IstreamEndWithoutACharacter, NoValueIsAFailure)
{
    for (const bool skip : {true, false})
    {
        SCOPED_TRACE(skip);
        auto is = late("");
        if (!skip) is.unsetf(ios_defs::skipws);
        int v = -7;
        is >> v;
        EXPECT_FALSE(static_cast<bool>(is));
        EXPECT_TRUE(is.eof());
    }
}

// An sread that runs off the end lets eof_error out. Nothing was read, so eofbit alone, which
// counts as success, will not do.
TEST(IstreamEndWithoutACharacter, AnExtractorThatRunsOffTheEndFails)
{
    {
        istream is{mem_device{std::string("abc")}, locale<char>("C")};
        three_chars v;
        is >> v;
        EXPECT_EQ(v.read, 3);
        EXPECT_TRUE(static_cast<bool>(is));
    }
    {
        istream is{mem_device{std::string("ab")}, locale<char>("C")};
        three_chars v;
        is >> v;
        EXPECT_EQ(v.read, 0);
        EXPECT_EQ(is.rdstate(), ios_defs::strfailbit | ios_defs::eofbit);
    }
    {
        istream is{mem_device{std::string("ab")}, locale<char>("C")};
        is.exceptions(ios_defs::strfailbit);
        three_chars v;
        EXPECT_THROW(is >> v, stream_error);
    }
}

// With eofbit in the mask, reporting the end of a good read throws eof_error too. That one is
// not a failure.
TEST(IstreamEndWithoutACharacter, AGoodReadThatThrowsForEofbitIsNotAFailure)
{
    istream is{mem_device{std::string("123")}, locale<char>("C")};
    is.exceptions(ios_defs::eofbit);
    int v = -7;
    EXPECT_THROW(is >> v, eof_error);
    EXPECT_EQ(v, 123);
    EXPECT_EQ(is.rdstate(), ios_defs::eofbit);
}

// Only characters count as ignored.
TEST(IstreamEndWithoutACharacter, IgnoreReportsTheEnd)
{
    auto is = late("A");
    is.ignore(1);
    EXPECT_TRUE(is.good());
    is.ignore(1);
    EXPECT_EQ(is.rdstate(), ios_defs::eofbit);
}

// A device that says it is at its end is not read again: this one throws if it is.
TEST(IstreamEndWithoutACharacter, IgnoreDoesNotReadPastTheEnd)
{
    istream<strict_end_device, char> is{strict_end_device{"A"}, locale<char>("C")};
    is.ignore(2);
    EXPECT_EQ(is.rdstate(), ios_defs::eofbit);
}

// The ISO-2022-JP tail. The locale is built for the test, see support/stateful_locale.h.
TEST(IstreamEndWithoutACharacter, AShiftSequenceAtTheEnd)
{
#if IOV2_TEST_LINUX_GLIBC
    if (!in_stateful_child())
    {
        EXPECT_EQ(run_stateful_child("IstreamEndWithoutACharacter.AShiftSequenceAtTheEnd"), 0);
        return;
    }

    const auto open = [](std::string bytes) {
        return istream(mem_device{std::move(bytes)},
                       code_cvt_creator<char, wchar_t>(stateful_locale_name), locale<wchar_t>("C"));
    };
    const std::string shift_out = "\x1b(B";
    {
        auto is = open("123" + shift_out);
        int v = -7;
        is >> v;
        EXPECT_EQ(v, 123);
        expect_read_to_the_end(is);
    }
    {
        auto is = open("March" + shift_out);
        std::tm tm{};
        is >> get_time(&tm, L"%B");
        EXPECT_EQ(tm.tm_mon, 2);
        expect_read_to_the_end(is);
    }
    {
        auto is = open("A" + shift_out);
        is.ignore(2);
        EXPECT_EQ(is.rdstate(), ios_defs::eofbit);
    }
    {
        // What IOv2 writes, it reads.
        ostream os(mem_device{std::string{}}, code_cvt_creator<char, wchar_t>(stateful_locale_name),
                   locale<wchar_t>("C"));
        os << L"\u4e2d";
        auto [dev, err] = os.detach();
        EXPECT_FALSE(err);
        ASSERT_TRUE(dev.str().ends_with(shift_out));

        auto is = open(dev.str());
        std::wstring v;
        is >> v;
        EXPECT_EQ(v, L"\u4e2d");
        expect_read_to_the_end(is);
    }
#else
    GTEST_SKIP() << "the stateful locale is built with glibc's localedef";
#endif
}
