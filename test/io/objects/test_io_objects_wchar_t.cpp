// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * The wide standard stream objects: wcout, wcerr, wclog and wcin.
 *
 * [iostream.objects] fixes what they are attached to and how they are tied,
 * and every property below follows from that. cerr is unit-buffered so a
 * diagnostic is not lost when the program dies; cerr and cin are both tied to
 * cout, which is what makes a prompt appear before the read that follows it.
 * That tie is the one users notice when it is missing, so it is checked by
 * observing the prompt rather than by comparing pointers alone.
 *
 * The objects also have to survive sync_with_stdio: it changes how they reach
 * the C streams, not which objects they are, so their addresses must not move.
 *
 * A wide standard stream carries one thing the narrow ones do not: the encoding
 * it converts through, which switch_code() changes in place. The last two tests
 * change it mid-stream in both directions and check the bytes, since that is
 * the only place the encoding is observable.
 *
 * The encoding cannot be a state-dependent one: wcerr and wclog share one fd,
 * and each would keep its own shift state, so switch_code() refuses it.
 */
#include <IOv2/cvt/code_cvt_stdio.h>
#include <IOv2/cvt/cvt_concepts.h>
#include <IOv2/cvt/stdin_root_cvt.h>
#include <IOv2/device/std_device.h>
#include <IOv2/io/io_base.h>
#include <IOv2/io/objects/in_impl.h>
#include <IOv2/io/objects/objects.h>
#include <IOv2/io/objects/out_impl.h>
#include <IOv2/io/ostream.h>
#include <IOv2/io/traits/arithmetic.h>
#include <IOv2/io/traits/char_and_str.h>
#include <IOv2/locale/locale.h>

#include <support/platform_macros.h>
#include <support/stdio_guard.h>

#if IOV2_TEST_LINUX_GLIBC
#include <support/stateful_locale.h>
#endif

#include <gtest/gtest.h>

#include <atomic>
#include <clocale>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

#if !IOV2_TEST_WINDOWS
#include <fcntl.h>
#include <unistd.h>
#endif

namespace
{
    // GBK, a multibyte encoding that is not UTF-8. The UCRT takes no "zh_CN.GBK": its
    // zh-CN is code page 936, which is GBK.
#if IOV2_TEST_WINDOWS
    constexpr const char* kGbk = "zh-CN";
#else
    constexpr const char* kGbk = "zh_CN.GBK";
#endif

    // Wide text read or written as GBK. Under a locale other than UTF-8, macOS's wchar_t
    // holds a character's code in that encoding, not its Unicode code point.
#if IOV2_TEST_MACOS
    constexpr const wchar_t* kXuanInGbk   = L"\xE8AF";
    constexpr const wchar_t* kXieXieInGbk = L"\xD0BB\xD0BB";
    constexpr const wchar_t* kZhongInGbk  = L"\xD6D0";
#else
    [[maybe_unused]] constexpr const wchar_t* kXuanInGbk = L"璇";   // Windows skips its one case
    constexpr const wchar_t* kXieXieInGbk = L"谢谢";
    constexpr const wchar_t* kZhongInGbk  = L"中";
#endif
}

TEST(IoObjectsWchar, EachStreamWritesToItsOwnDestination)
{
    {
        oguard<true> out;
        IOv2::wcout << L"to stdout" << IOv2::endl;
        EXPECT_EQ(out.contents(), "to stdout\n");
    }
    {
        oguard<false> err;
        IOv2::wcerr << L"to stderr" << IOv2::endl;
        EXPECT_EQ(err.contents(), "to stderr\n");
    }
    {
        oguard<false> err;
        IOv2::wclog << L"also stderr" << IOv2::endl;
        EXPECT_EQ(err.contents(), "also stderr\n");
    }
}

// The two destinations do not bleed into one another, in either order.
TEST(IoObjectsWchar, StdoutAndStderrStaySeparate)
{
    oguard<true>  out;
    oguard<false> err;

    IOv2::wcout << L"first ";
    IOv2::wcout.flush();
    IOv2::wcerr << L"second";
    IOv2::wcerr.flush();
    IOv2::wcout << L"third" << IOv2::endl;
    IOv2::wcout.flush();

    EXPECT_EQ(out.contents(), "first third\n");
    EXPECT_EQ(err.contents(), "second");
}

TEST(IoObjectsWchar, CerrIsUnitBufferedAndBothInputsAreTiedToCout)
{
    EXPECT_TRUE(IOv2::wcerr.flags() & IOv2::ios_defs::unitbuf);
    EXPECT_EQ(IOv2::wcerr.tie(), &IOv2::wcout);
    EXPECT_EQ(IOv2::wcin.tie(), &IOv2::wcout);

    // The flags a fresh stream starts with.
    EXPECT_TRUE(IOv2::wcerr.flags() & IOv2::ios_defs::dec);
    EXPECT_TRUE(IOv2::wcerr.flags() & IOv2::ios_defs::skipws);
}

// What the tie is for: an unterminated prompt is still sitting in cout's buffer
// when the read starts, and the read is what pushes it out.
TEST(IoObjectsWchar, ReadingFromCinFlushesThePromptOnCout)
{
    IOv2::wcout.reset();
    IOv2::wcin.reset();
    IOv2::wcout.sync_with_stdio(false);

    oguard<true> out;
    iguard       in("Ada");

    IOv2::wcout << L"ready" << IOv2::endl;
    IOv2::wcout << L"name? ";                 // no newline, no flush
    EXPECT_EQ(out.contents(), "ready\n");   // so it has not gone out yet

    std::wstring answer;
    IOv2::wcin >> answer;
    EXPECT_EQ(answer, L"Ada");
    EXPECT_EQ(out.contents(), "ready\nname? ");
}

// Each block re-points stdin, so cin is reset with it: these are global objects
// and a previous test's end-of-input would otherwise still be on them.
TEST(IoObjectsWchar, CinReadsAndPutsBack)
{
    {
        iguard g("alpha beta");
        IOv2::wcin.reset();
        wchar_t first = 0;
        wchar_t again = 1;

        IOv2::wcin.get(first);
        IOv2::wcin.putback(first);
        IOv2::wcin.get(again);

        EXPECT_TRUE(IOv2::wcin.good());
        EXPECT_EQ(first, again);
    }
    {
        iguard g("alpha beta");
        IOv2::wcin.reset();
        wchar_t buf[2];
        // Hoisted: the template argument list would look like a second macro
        // argument to the preprocessor.
        wchar_t* end = IOv2::wcin.get<IOv2::keep_sep, IOv2::no_zt>(buf, 2);
        EXPECT_EQ(end - buf, 2);

        IOv2::wcin.putback(buf[1]);
        EXPECT_EQ(IOv2::wcin.get(), buf[1]);
    }
    {
        iguard g("\n");
        IOv2::wcin.reset();
        EXPECT_TRUE(static_cast<bool>(IOv2::wcin.ignore(1)));
    }
}

// sync_with_stdio changes how the objects reach the C streams, not which
// objects they are.
TEST(IoObjectsWchar, SyncWithStdioDoesNotReplaceTheObjects)
{
    const void* before[] = {&IOv2::wcout, &IOv2::wcin, &IOv2::wcerr, &IOv2::wclog};

    IOv2::sync_with_stdio(false);

    const void* after[] = {&IOv2::wcout, &IOv2::wcin, &IOv2::wcerr, &IOv2::wclog};

    for (std::size_t i = 0; i < 4; ++i)
        EXPECT_EQ(before[i], after[i]) << "object " << i;
}

// switch_code() changes the encoding the stream converts through, in place and
// mid-stream. The bytes on the far side are the only place that is visible, so
// the same two words are read once as UTF-8 and once as GBK.
TEST(IoObjectsWchar, TheInputEncodingCanBeSwitchedMidStream)
{
    iguard g("\xe8\xaf\xb7 \xd0\xbb\xd0\xbb");

    // use attach to refresh the whole buffer.
    IOv2::wcin.reset();

    std::wstring first;
    std::wstring second;

    IOv2::wcin.switch_code("zh_CN.UTF-8");
    IOv2::wcin >> first;
    EXPECT_EQ(IOv2::wcin.code(), "zh_CN.UTF-8");

    IOv2::wcin.switch_code(kGbk);
    IOv2::wcin >> second;
    EXPECT_EQ(IOv2::wcin.code(), kGbk);

    EXPECT_EQ(first, L"\u8bf7");
    EXPECT_EQ(second, kXieXieInGbk);
}

// Switching wcin to synchronized rebuilds nothing: the bytes the unsynchronized stream
// had read ahead -- a multibyte character among them -- still decode afterwards.
TEST(IoObjectsWchar, SwitchingToSynchronizedKeepsTheInputReadAhead)
{
    iguard g("\xe8\xaf\xb7 \xe8\xb0\xa2\xe8\xb0\xa2 ok");
    IOv2::wcin.reset();
    IOv2::wcin.switch_code("zh_CN.UTF-8");
    IOv2::wcin.sync_with_stdio(false);

    std::wstring first, second, third;
    IOv2::wcin >> first;                               // pulls the whole input into the buffer
    EXPECT_EQ(first, L"\u8bf7");

    EXPECT_FALSE(IOv2::wcin.sync_with_stdio(true));
    IOv2::wcin >> second >> third;
    EXPECT_EQ(second, L"\u8c22\u8c22");
    EXPECT_EQ(third, L"ok");
    EXPECT_TRUE(IOv2::wcin.eof());

    IOv2::wcin.reset();
}

// adjust(stdin_sync{...}) on wcin is sync_with_stdio, as on cin: the stream's own query
// follows, and switching back is a real switch that leaves the rest for C stdio.
TEST(IoObjectsWchar, AdjustingWithStdinSyncIsSyncWithStdio)
{
    int pipefds[2];
    ASSERT_NE(sys::pipe(pipefds), -1);
    const int saved_stdin = sys::dup(sys::stdin_fd);
    sys::dup2(pipefds[0], sys::stdin_fd);

    EXPECT_EQ(sys::write(pipefds[1], "12345X", 6), 6);
    sys::close(pipefds[1]);                        // no more input: read() cannot block

    IOv2::wcin.reset();
    IOv2::wcin.adjust(IOv2::stdin_sync{false});
    EXPECT_FALSE(IOv2::wcin.synced_with_stdio());
    EXPECT_FALSE(IOv2::wcin.sync_with_stdio(true)); // a real switch back

    wchar_t buf[5] = {};
    IOv2::wcin.read(buf, 5);
    EXPECT_EQ(std::wstring(buf, 5), L"12345");

    EXPECT_EQ(drain_stdin(), "X");                  // synchronized: left for C stdio

    sys::dup2(saved_stdin, sys::stdin_fd);
    sys::close(saved_stdin);
    sys::close(pipefds[0]);
    IOv2::wcin.reset();
}

namespace
{
    // Runs `op` on a synchronized wcin whose fd 0 is a pipe holding `input`, its write end
    // already closed so no read can block, and returns what `op` left for C stdio. ASCII
    // input only: one byte per character under every locale the suite runs in.
    template <typename Op>
    std::string left_on_stdin(const std::string& input, Op op)
    {
        int pipefds[2];
        if (sys::pipe(pipefds) == -1)
            return "<pipe failed>";
        const int saved_stdin = sys::dup(sys::stdin_fd);
        sys::dup2(pipefds[0], sys::stdin_fd);
        sys::close(pipefds[0]);
        const bool written = sys::write(pipefds[1], input.data(), input.size())
                             == static_cast<long long>(input.size());
        sys::close(pipefds[1]);

        IOv2::wcin.reset();
        IOv2::wcin.sync_with_stdio(true);
        op();

        const std::string rest = drain_stdin();
        sys::dup2(saved_stdin, sys::stdin_fd);
        sys::close(saved_stdin);
        IOv2::wcin.clear();
        IOv2::wcin.reset();
        return written ? rest : "<write failed>";
    }
}

// The wide side of IoObjectsChar.SynchronizedGetAndIgnoreReadNoFurtherThanTheyConsume:
// wcin goes through code_cvt_stdio, and its get / ignore peeked one character more too.
TEST(IoObjectsWchar, SynchronizedGetAndIgnoreReadNoFurtherThanTheyConsume)
{
    wchar_t b[8] = {};
    EXPECT_EQ(left_on_stdin("abcdef", [&] { IOv2::wcin.get<IOv2::keep_sep, IOv2::app_zt>(b, 3); }),
              "cdef");
    EXPECT_EQ(std::wstring(b), L"ab");

    EXPECT_EQ(left_on_stdin("ab\ncd", [] { IOv2::wcin.ignore(1, L'\n'); }), "b\ncd");
}

// cin and wcin share their input state, the synchronization included: switching one
// switches both, and the other stream reports it.
TEST(IoObjectsWchar, CinAndWcinSwitchTogether)
{
    ASSERT_TRUE(IOv2::cin.synced_with_stdio());
    EXPECT_TRUE(IOv2::cin.sync_with_stdio(false));
    EXPECT_FALSE(IOv2::wcin.synced_with_stdio());

    EXPECT_FALSE(IOv2::wcin.sync_with_stdio(true));
    EXPECT_TRUE(IOv2::cin.synced_with_stdio());
}

// Unsynchronized, a stream reads a whole block ahead. The buffer is shared, so what cin read
// ahead is there for wcin, in order; each used to see only its own block.
TEST(IoObjectsWchar, UnsynchronizedCinAndWcinReadOneBuffer)
{
    pipe_iguard g("abc");
    g.close_write();
    IOv2::cin.reset();
    IOv2::wcin.reset();
    IOv2::cin.sync_with_stdio(false);

    EXPECT_EQ(IOv2::cin.get(), 'a');
    EXPECT_EQ(IOv2::wcin.get(), L'b');
    EXPECT_EQ(IOv2::cin.get(), 'c');

    IOv2::cin.sync_with_stdio(true);
    IOv2::cin.reset();
    IOv2::wcin.reset();
}

// A character cin peeked at does not stay with cin, in either mode: wcin reads it next.
TEST(IoObjectsWchar, WhatCinPeekedAtIsThereForWcin)
{
    for (const bool sync : {true, false})
    {
        pipe_iguard g("ab");
        g.close_write();
        IOv2::cin.reset();
        IOv2::wcin.reset();
        IOv2::cin.sync_with_stdio(sync);

        EXPECT_EQ(IOv2::cin.peek(), 'a');
        EXPECT_EQ(IOv2::wcin.get(), L'a');
        EXPECT_EQ(IOv2::cin.get(), 'b');

        IOv2::cin.sync_with_stdio(true);
        IOv2::cin.reset();
        IOv2::wcin.reset();
    }
}

// And the other way round: what wcin peeked at goes back as bytes, for cin to read.
TEST(IoObjectsWchar, WhatWcinPeekedAtIsThereForCin)
{
    for (const bool sync : {true, false})
    {
        pipe_iguard g("ab");
        g.close_write();
        IOv2::cin.reset();
        IOv2::wcin.reset();
        IOv2::cin.sync_with_stdio(sync);

        EXPECT_EQ(IOv2::wcin.peek(), L'a');
        EXPECT_EQ(IOv2::cin.get(), 'a');
        EXPECT_EQ(IOv2::wcin.get(), L'b');

        IOv2::cin.sync_with_stdio(true);
        IOv2::cin.reset();
        IOv2::wcin.reset();
    }
}

// What a formatted extraction peeked at goes back to C stdio, as on cin. It is not wcin's any
// more, so reset() does not drop it.
TEST(IoObjectsWchar, SynchronizedWcinHandsThePeekedDelimiterBackToCStdio)
{
#if !IOV2_TEST_WINDOWS
    pipe_iguard g("12x34y\n");
    g.close_write();
    stdin_full_buffer b;
    IOv2::wcin.reset();

    int n = 0;
    IOv2::wcin >> n;
    EXPECT_EQ(n, 12);
    EXPECT_EQ(std::getchar(), 'x');
    IOv2::wcin >> n;
    EXPECT_EQ(n, 34);
    IOv2::wcin.reset();
    EXPECT_EQ(std::getchar(), 'y');

    IOv2::wcin.reset();
#else
    GTEST_SKIP() << "the UCRT's stdin takes no pushback; see IoObjectsChar.WhereStdinTakesNoPushbackWhatCinPeekedAtStaysWithCin";
#endif
}

// A character goes back as the bytes of the current encoding, however many that takes, and
// characters put back one after another keep their order.
TEST(IoObjectsWchar, SynchronizedWcinHandsBackAMultibyteCharacterAsItsBytes)
{
#if !IOV2_TEST_WINDOWS
    pipe_iguard g("\xc3\xa9z");
    g.close_write();
    stdin_full_buffer b;
    IOv2::wcin.reset();
    const std::string old = IOv2::wcin.switch_code("zh_CN.UTF-8");

    EXPECT_EQ(IOv2::wcin.peek(), L'é');
    EXPECT_EQ(std::getchar(), 0xc3);
    EXPECT_EQ(std::getchar(), 0xa9);

    IOv2::wcin.putback(L'b');
    IOv2::wcin.putback(L'中');
    EXPECT_EQ(std::getchar(), 0xe4);
    EXPECT_EQ(std::getchar(), 0xb8);
    EXPECT_EQ(std::getchar(), 0xad);
    EXPECT_EQ(IOv2::wcin.get(), L'b');
    EXPECT_EQ(IOv2::wcin.get(), L'z');

    IOv2::wcin.reset();
    IOv2::wcin.switch_code(old);
#else
    GTEST_SKIP() << "the UCRT's stdin takes no pushback; see IoObjectsChar.WhereStdinTakesNoPushbackWhatCinPeekedAtStaysWithCin";
#endif
}

// Unsynchronized the bytes wait in the shared buffer, and wcin decodes them back.
TEST(IoObjectsWchar, UnsynchronizedWcinReadsBackWhatItHandedBack)
{
    pipe_iguard g("\xc3\xa9z");
    g.close_write();
    IOv2::wcin.reset();
    const std::string old = IOv2::wcin.switch_code("zh_CN.UTF-8");
    IOv2::wcin.sync_with_stdio(false);

    EXPECT_EQ(IOv2::wcin.peek(), L'é');
    EXPECT_EQ(IOv2::wcin.get(), L'é');
    IOv2::wcin.putback(L'中');
    EXPECT_EQ(IOv2::wcin.get(), L'中');
    EXPECT_EQ(IOv2::wcin.get(), L'z');

    IOv2::wcin.sync_with_stdio(true);
    IOv2::wcin.reset();
    IOv2::wcin.switch_code(old);
}

// A character the encoding cannot express has no bytes to go back as. It stays in wcin's read
// buffer, which is not reported as a failure, and wcin still reads it first.
TEST(IoObjectsWchar, ACharacterThatCannotBeEncodedStaysWithWcin)
{
    pipe_iguard g("ab");
    g.close_write();
    stdin_full_buffer b;
    IOv2::wcin.reset();
    const std::string old = IOv2::wcin.switch_code("C");

    IOv2::wcin.putback(L'中');
    EXPECT_TRUE(IOv2::wcin.good());
    EXPECT_EQ(std::getchar(), 'a');
    EXPECT_EQ(IOv2::wcin.get(), L'中');
    EXPECT_EQ(IOv2::wcin.get(), L'b');

    IOv2::wcin.reset();
    IOv2::wcin.switch_code(old);
}

// reset() drops what the shared buffer holds, so it drops it for both streams.
TEST(IoObjectsWchar, ResetOnOneStreamDropsTheSharedReadAhead)
{
    pipe_iguard g("abc");
    g.close_write();
    IOv2::cin.reset();
    IOv2::wcin.reset();
    IOv2::cin.sync_with_stdio(false);

    EXPECT_EQ(IOv2::cin.get(), 'a');                // "bc" is read ahead into the buffer
    IOv2::wcin.reset();
    EXPECT_FALSE(IOv2::cin.get().has_value());      // dropped, and the pipe has no more

    IOv2::cin.sync_with_stdio(true);
    IOv2::cin.reset();
    IOv2::wcin.reset();
}

TEST(IoObjectsWchar, TheOutputEncodingCanBeSwitchedMidStream)
{
    oguard<true> out;

    IOv2::wcout.switch_code("zh_CN.UTF-8");
    IOv2::wcout << L"\u8bf7 ";
    EXPECT_EQ(IOv2::wcout.code(), "zh_CN.UTF-8");

    IOv2::wcout.switch_code(kGbk);
    IOv2::wcout << kXieXieInGbk << IOv2::flush;
    EXPECT_EQ(IOv2::wcout.code(), kGbk);

    EXPECT_EQ(out.contents(), "\xe8\xaf\xb7 \xd0\xbb\xd0\xbb");
}

// What a user does after an encoding error is what std::wcout users do: look at
// the state bits, clear() them, carry on. The converter was tainted by the
// unencodable character and reattaches the same fd by itself; nothing before
// the bad character is lost and nothing after it needs reset().
// The character is a lone low surrogate: a high one is held on Windows for its
// low half, so it fails only with whatever comes next.
TEST(IoObjectsWchar, WcoutRecoversFromAnUnencodableCharacterWithClear)
{
    oguard<true> out;
    IOv2::wcout.reset();
    IOv2::wcout.switch_code("zh_CN.UTF-8");

    IOv2::wcout << L"a" << L'\xDC00';
    EXPECT_TRUE(IOv2::wcout.cvt_fail());

    IOv2::wcout << L"x";   // refused while the stream is failed
    IOv2::wcout.clear();
    IOv2::wcout << L"b" << IOv2::flush;
    EXPECT_TRUE(IOv2::wcout.good());

    EXPECT_EQ(out.contents(), "ab");
}

// Switching encoding is the natural reaction to an encoding failure; it must be
// accepted right after one and take effect.
TEST(IoObjectsWchar, WcoutCanSwitchEncodingRightAfterAnUnencodableCharacter)
{
    oguard<true> out;
    IOv2::wcout.reset();
    IOv2::wcout.switch_code("zh_CN.UTF-8");

    IOv2::wcout << L'\xDC00';
    EXPECT_TRUE(IOv2::wcout.cvt_fail());
    IOv2::wcout.clear();

    IOv2::wcout.switch_code(kGbk);
    EXPECT_TRUE(IOv2::wcout.good());
    EXPECT_EQ(IOv2::wcout.code(), kGbk);
    IOv2::wcout << kZhongInGbk << IOv2::flush;
    EXPECT_TRUE(IOv2::wcout.good());
    EXPECT_EQ(out.contents(), "\xd6\xd0"); // 中 in GBK

    IOv2::wcout.switch_code("zh_CN.UTF-8");
}

// switch_code() is adjust(code_cvt_switch) with the stream's usual error
// handling: a name newlocale() rejects sets cvtfailbit, leaves the encoding
// alone, and throws only when the exception mask asks for it.
TEST(IoObjectsWchar, SwitchCodeReportsARejectedNameThroughTheStateBits)
{
    oguard<true> out;
    IOv2::wcout.reset();
    IOv2::wcout.switch_code("zh_CN.UTF-8");

    EXPECT_EQ(IOv2::wcout.switch_code("xx_YY.NOPE"), "zh_CN.UTF-8");
    EXPECT_EQ(IOv2::wcout.rdstate(), IOv2::ios_defs::cvtfailbit);
    EXPECT_EQ(IOv2::wcout.code(), "zh_CN.UTF-8");

    IOv2::wcout.clear();
    IOv2::wcout.exceptions(IOv2::ios_defs::cvtfailbit);
    EXPECT_THROW(IOv2::wcout.switch_code("xx_YY.NOPE"), IOv2::cvt_error);
    IOv2::wcout.exceptions(IOv2::ios_defs::goodbit);
    IOv2::wcout.clear();

    EXPECT_EQ(IOv2::wcout.code(), "zh_CN.UTF-8");
    IOv2::wcout << L"中" << IOv2::flush;
    EXPECT_TRUE(IOv2::wcout.good());
    EXPECT_EQ(out.contents(), "\xe4\xb8\xad");
}

// A std::string can carry a NUL. Read as a C string a leading one is "", which
// newlocale() takes as "look at the environment": the caller asked for GBK and
// would get whatever LC_ALL says, with good() still true. The name is rejected
// at its full length instead, before anything is switched.
TEST(IoObjectsWchar, SwitchCodeRejectsANameWithAnEmbeddedNul)
{
    oguard<true> out;
    IOv2::wcout.reset();
    IOv2::wcout.switch_code("zh_CN.UTF-8");

    EXPECT_EQ(IOv2::wcout.switch_code(std::string("\0zh_CN.GBK", 10)), "zh_CN.UTF-8");
    EXPECT_EQ(IOv2::wcout.rdstate(), IOv2::ios_defs::cvtfailbit);
    EXPECT_EQ(IOv2::wcout.code(), "zh_CN.UTF-8");

    IOv2::wcout.clear();
    IOv2::wcout << L"中" << IOv2::flush;
    EXPECT_TRUE(IOv2::wcout.good());
    EXPECT_EQ(out.contents(), "\xe4\xb8\xad");
}

namespace
{
    // The wide counterpart of IoObjectsChar.ResetReportsAFlushFailureFromAFullBufferedStdout.
    // A wide stream's detach() runs one converter layer deeper than a narrow
    // one's, and that layer hands the device through a temporary on its way
    // out. If a moved-from std_device still flushed in its destructor, that
    // temporary would take the one fflush that can fail, swallow the error, and
    // leave reset() with nothing to report -- in either synchronization mode.
    void reset_reports_a_full_buffered_stdout_failure([[maybe_unused]] bool sync_mode)
    {
#if IOV2_TEST_LINUX_GLIBC
        const int full = ::open("/dev/full", O_WRONLY);
        if (full == -1) GTEST_SKIP() << "no /dev/full here";

        oguard<true> out;
        IOv2::wcout.reset();
        const bool sync = IOv2::wcout.sync_with_stdio(sync_mode);

        {
            stdout_full_buffer buffered;            // restores unbuffered stdout on any exit

            IOv2::wcout << L"DROPPED";              // sync: in stdout's FILE buffer; unsync: still in the stream's
            EXPECT_TRUE(out.contents().empty());

            const int saved = ::dup(STDOUT_FILENO);
            ASSERT_NE(saved, -1);
            EXPECT_EQ(::dup2(full, STDOUT_FILENO), STDOUT_FILENO);
            EXPECT_NO_THROW(IOv2::wcout.reset());
            EXPECT_EQ(::dup2(saved, STDOUT_FILENO), STDOUT_FILENO);
            ::close(saved);
            ::close(full);
        }

        EXPECT_EQ(IOv2::wcout.rdstate(), IOv2::ios_defs::devfailbit);

        IOv2::wcout.clear();
        IOv2::wcout << L"AFTER" << IOv2::flush;

        EXPECT_TRUE(IOv2::wcout.good());
        EXPECT_NE(out.contents().find("AFTER"), std::string::npos);

        IOv2::wcout.sync_with_stdio(sync);
#else
        GTEST_SKIP() << "needs Linux's /dev/full";
#endif
    }
}

TEST(IoObjectsWchar, ResetReportsAFlushFailureFromAFullBufferedStdout)
{
    reset_reports_a_full_buffered_stdout_failure(true);
}

TEST(IoObjectsWchar, ResetReportsAFlushFailureFromAFullBufferedStdoutWhenUnsynchronized)
{
    reset_reports_a_full_buffered_stdout_failure(false);
}

// The same path on fd 2. stderr is unbuffered by default, so this is the shape a
// caller's own setvbuf(stderr, ..., _IOFBF, ...) creates; the device behind wclog is
// std_device<2>, whose moved-from copies have to stay as quiet as std_device<1>'s.
// wclog rather than wcerr: wcerr is unit-buffered, so every insertion already
// pushes its bytes through fflush while the fd is still healthy, and there is
// never anything left for reset() to lose.
TEST(IoObjectsWchar, ResetReportsAFlushFailureFromAFullBufferedStderr)
{
#if IOV2_TEST_LINUX_GLIBC
    const int full = ::open("/dev/full", O_WRONLY);
    if (full == -1) GTEST_SKIP() << "no /dev/full here";

    oguard<false> err;
    IOv2::wclog.reset();
    const bool sync = IOv2::wclog.sync_with_stdio(true);

    {
        stderr_full_buffer buffered;            // restores unbuffered stderr on any exit

        IOv2::wclog << L"DROPPED";              // moved into stderr's FILE buffer
        EXPECT_TRUE(err.contents().empty());

        const int saved = ::dup(STDERR_FILENO);
        ASSERT_NE(saved, -1);
        EXPECT_EQ(::dup2(full, STDERR_FILENO), STDERR_FILENO);
        EXPECT_NO_THROW(IOv2::wclog.reset());
        EXPECT_EQ(::dup2(saved, STDERR_FILENO), STDERR_FILENO);
        ::close(saved);
        ::close(full);
    }

    EXPECT_EQ(IOv2::wclog.rdstate(), IOv2::ios_defs::devfailbit);

    IOv2::wclog.clear();
    IOv2::wclog << L"AFTER" << IOv2::flush;

    EXPECT_TRUE(IOv2::wclog.good());
    EXPECT_NE(err.contents().find("AFTER"), std::string::npos);

    IOv2::wclog.sync_with_stdio(sync);
#else
    GTEST_SKIP() << "needs Linux's /dev/full";
#endif
}

// A tainted converter recovers before switch_code() commits the new encoding.
// If already-committed bytes are waiting in stdout's FILE buffer, that recovery
// must flush the old device and report an fflush failure -- as devfailbit, like
// every other operation on the stream -- instead of silently switching encodings
// while the bytes disappear.
TEST(IoObjectsWchar, SwitchCodeReportsAFullBufferedStdoutFailureBeforeSwitching)
{
#if IOV2_TEST_LINUX_GLIBC
    const int full = ::open("/dev/full", O_WRONLY);
    if (full == -1) GTEST_SKIP() << "no /dev/full here";

    oguard<true> out;
    IOv2::wcout.reset();
    IOv2::wcout.switch_code("zh_CN.UTF-8");
    const bool sync = IOv2::wcout.sync_with_stdio(true);

    {
        stdout_full_buffer buffered;                // restores unbuffered stdout on any exit

        IOv2::wcout << L"PENDING";                  // committed into stdout's FILE buffer
        EXPECT_TRUE(out.contents().empty());

        // Keep the failing insertion's sentry from immediately auto-recovering the
        // tainted converter while stdout still points at the healthy file.
        IOv2::wcout.sync_with_stdio(false);
        IOv2::wcout << L'\xD800';                   // invalid Unicode scalar: taints code_cvt
        ASSERT_TRUE(IOv2::wcout.cvt_fail());
        IOv2::wcout.clear();

        const int saved = ::dup(STDOUT_FILENO);
        ASSERT_NE(saved, -1);
        EXPECT_EQ(::dup2(full, STDOUT_FILENO), STDOUT_FILENO);
        EXPECT_NO_THROW(IOv2::wcout.switch_code("zh_CN.GBK"));
        EXPECT_EQ(IOv2::wcout.rdstate(), IOv2::ios_defs::devfailbit);
        EXPECT_EQ(::dup2(saved, STDOUT_FILENO), STDOUT_FILENO);
        ::close(saved);
        ::close(full);
    }

    EXPECT_EQ(IOv2::wcout.code(), "zh_CN.UTF-8");

    // The failed recovery leaves the converter tainted; the next insertion
    // retries recovery on the restored fd and remains usable.
    IOv2::wcout.clear();
    IOv2::wcout << L"AFTER" << IOv2::flush;
    EXPECT_TRUE(IOv2::wcout.good());
    EXPECT_NE(out.contents().find("AFTER"), std::string::npos);

    IOv2::wcout.sync_with_stdio(sync);
#else
    GTEST_SKIP() << "needs Linux's /dev/full";
#endif
}

// GBK: 璇 | b7 20 (a lead byte the space cannot complete) | 谢谢 | newline | 42.
// The decoder must not pair the stale lead byte with the bytes that follow:
// after clear() the next token is 谢谢, not 沸恍, and the number after it reads.
TEST(IoObjectsWchar, WcinStaysAlignedAfterAnInvalidSequence)
{
#if !IOV2_TEST_WINDOWS
    iguard g("\xe8\xaf\xb7\x20\xd0\xbb\xd0\xbb\x0a" "42\n");
    IOv2::wcin.reset();
    IOv2::wcin.switch_code(kGbk);

    std::wstring first;
    std::wstring second;
    int          n = -1;

    IOv2::wcin >> first;
    EXPECT_EQ(first, kXuanInGbk);
    EXPECT_TRUE(IOv2::wcin.cvt_fail());

    IOv2::wcin.clear();
    IOv2::wcin >> second;
    IOv2::wcin >> n;
    EXPECT_EQ(second, kXieXieInGbk);
    EXPECT_EQ(n, 42);
    EXPECT_TRUE(IOv2::wcin.good());

    IOv2::wcin.switch_code("zh_CN.UTF-8");
#else
    GTEST_SKIP() << "the UCRT decodes a GBK lead byte and the byte after it as '?' without an error";
#endif
}

// ... and switching encoding after the error is accepted too: the decoder's state
// is back to initial, so there is no half character to reinterpret.
TEST(IoObjectsWchar, WcinCanSwitchEncodingRightAfterAnInvalidSequence)
{
#if !IOV2_TEST_WINDOWS
    iguard g("\xb7\x20" "\xe8\xaf\xb7\n");
    IOv2::wcin.reset();
    IOv2::wcin.switch_code(kGbk);

    std::wstring w;
    IOv2::wcin >> w;
    EXPECT_TRUE(IOv2::wcin.cvt_fail());
    IOv2::wcin.clear();

    IOv2::wcin.switch_code("zh_CN.UTF-8");
    EXPECT_TRUE(IOv2::wcin.good());
    EXPECT_EQ(IOv2::wcin.code(), "zh_CN.UTF-8");
    IOv2::wcin >> w;
    EXPECT_EQ(w, L"请");
    EXPECT_TRUE(IOv2::wcin.good());
#else
    GTEST_SKIP() << "the UCRT decodes a GBK lead byte and the byte after it as '?' without an error";
#endif
}

// "" is not an encoding name, it is a request for the C library's native locale, and the
// lookup happens once -- at the call. What the stream reports afterwards is the
// concrete locale that was found, so a later change to the environment cannot move
// the stream's encoding under it. Were "" kept verbatim instead, the rebuild inside
// sync_with_stdio() would resolve it again against a hostile LC_ALL and abort.
// POSIX reads the native locale from the environment; the UCRT ignores the environment
// and takes the user's default locale.
TEST(IoObjectsWchar, SwitchCodeResolvesTheEmptyNameAtTheCallAndKeepsTheConcreteOne)
{
    // The CI runner sets LC_ALL for the whole suite; put it back the way it was.
    const bool        had      = sys::env_is_set("LC_ALL");
    const std::string previous = sys::get_env("LC_ALL");

    sys::set_env("LC_ALL", kGbk);
    IOv2::wcin.switch_code("");
#if IOV2_TEST_WINDOWS
    EXPECT_EQ(IOv2::wcin.code(), IOv2::clocale_wrapper("").ctype_name());
#else
    EXPECT_EQ(IOv2::wcin.code(), kGbk);
#endif
    const std::string resolved = IOv2::wcin.code();
    EXPECT_FALSE(resolved.empty());

    sys::set_env("LC_ALL", "xx_YY.NOPE");
    const bool sync = IOv2::wcin.sync_with_stdio(false);
    EXPECT_EQ(IOv2::wcin.code(), resolved);
    IOv2::wcin.sync_with_stdio(sync);

    if (had) sys::set_env("LC_ALL", previous);
    else     sys::unset_env("LC_ALL");
    IOv2::wcin.switch_code("zh_CN.UTF-8");
}

// The wide streams take no state-dependent encoding: switch_code() to one sets
// cvtfailbit and keeps the encoding the stream had.
// The wide streams take no state-dependent encoding from the environment either:
// started under an ISO-2022-JP LC_ALL, all four fall back to "C".
TEST(IoObjectsWchar, WideStreamsFallBackToCUnderAStateDependentEnvironment)
{
#if IOV2_TEST_LINUX_GLIBC
    if (!in_stateful_child())
    {
        EXPECT_EQ(run_stateful_child("IoObjectsWchar.WideStreamsFallBackToCUnderAStateDependentEnvironment",
                                     stateful_locale_name), 0)
            << "the checks under the ISO-2022-JP locale failed; see the child's output above";
        return;
    }

    // --- child ---
    ASSERT_STREQ(std::getenv("LC_ALL"), stateful_locale_name);
    EXPECT_EQ(IOv2::wcin.code(), "C");
    EXPECT_EQ(IOv2::wcout.code(), "C");
    EXPECT_EQ(IOv2::wcerr.code(), "C");
    EXPECT_EQ(IOv2::wclog.code(), "C");
#else
    GTEST_SKIP() << "needs a stateful locale, which only glibc's localedef can build";
#endif
}

// Started with an LC_ALL that names no locale, the wide streams fall back to "C"
// leniently, but switch_code("") asks newlocale() and fails; initial_locale_name()
// gives back what startup settled on.
TEST(IoObjectsWchar, SwitchCodeReturnsToTheStartupEncodingThroughInitialLocaleName)
{
#if IOV2_TEST_LINUX_GLIBC
    if (!in_stateful_child())
    {
        EXPECT_EQ(run_stateful_child("IoObjectsWchar.SwitchCodeReturnsToTheStartupEncodingThroughInitialLocaleName",
                                     "xx_YY.no-such-locale"), 0)
            << "the checks under the bogus locale failed; see the child's output above";
        return;
    }

    // --- child ---
    EXPECT_EQ(IOv2::wcout.code(), "C");
    EXPECT_EQ(IOv2::initial_locale_name(LC_CTYPE), "C");

    IOv2::wcout.switch_code("");
    EXPECT_TRUE(IOv2::wcout.cvt_fail());
    EXPECT_EQ(IOv2::wcout.code(), "C");
    IOv2::wcout.clear();

    IOv2::wcout.switch_code(IOv2::initial_locale_name(LC_CTYPE));
    EXPECT_TRUE(IOv2::wcout.good());
    EXPECT_EQ(IOv2::wcout.code(), "C");
#else
    GTEST_SKIP() << "runs in the stateful-locale child, which needs glibc's localedef";
#endif
}

// macOS's "UTF-8" is a locale with an LC_CTYPE category alone, what code() reports after
// switch_code("") under LC_CTYPE=UTF-8. Handed back to switch_code() after a switch away, it
// gets the same encoding again.
TEST(IoObjectsWchar, ACtypeOnlyLocaleNameRoundTripsThroughSwitchCode)
{
#if IOV2_TEST_MACOS
    const auto check = [](auto& stream)
    {
        const std::string startup = stream.code();
        stream.switch_code("UTF-8");
        const std::string code = stream.code();
        EXPECT_EQ(code, "UTF-8");
        stream.switch_code("C");
        stream.switch_code(code);
        EXPECT_TRUE(stream.good());
        EXPECT_EQ(stream.code(), "UTF-8");
        stream.clear();
        stream.switch_code(startup);
    };

    {
        SCOPED_TRACE("wcout");
        check(IOv2::wcout);
    }
    {
        SCOPED_TRACE("wcin");
        check(IOv2::wcin);
    }
#else
    GTEST_SKIP() << "macOS's LC_CTYPE-only UTF-8 locale";
#endif
}

// Two threads switch the same stream from "C" to two other encodings at once: whichever
// goes second returns the first one's target. The query and the switch used to take the
// lock apart, so both could read "C" and both return it -- about one round in four.
TEST(IoObjectsWchar, ConcurrentSwitchCodesEachReturnTheEncodingBeforeThem)
{
    const std::string base = "C", x = "zh_CN.UTF-8", y = kGbk;
    const auto check = [&](auto& stream)
    {
        const std::string startup = stream.code();
        int bad = 0;
        for (int i = 0; i < 300; ++i)
        {
            stream.switch_code(base);
            std::atomic<int> ready{0};
            std::string rx, ry;
            std::thread tx([&] { ++ready; while (ready.load() < 2) {} rx = stream.switch_code(x); });
            std::thread ty([&] { ++ready; while (ready.load() < 2) {} ry = stream.switch_code(y); });
            tx.join();
            ty.join();
            if (!((rx == base && ry == x) || (ry == base && rx == y)))
                ++bad;
        }
        EXPECT_EQ(bad, 0);
        EXPECT_TRUE(stream.good());
        stream.switch_code(startup);
    };

    {
        SCOPED_TRACE("wcout");
        check(IOv2::wcout);
    }
    {
        SCOPED_TRACE("wcin");
        check(IOv2::wcin);
    }
}

TEST(IoObjectsWchar, SwitchCodeRefusesAStateDependentEncoding)
{
#if IOV2_TEST_LINUX_GLIBC
    if (!in_stateful_child())
    {
        EXPECT_EQ(run_stateful_child("IoObjectsWchar.SwitchCodeRefusesAStateDependentEncoding"), 0)
            << "the checks under the ISO-2022-JP locale failed; see the child's output above";
        return;
    }

    // --- child ---
    auto refused = [](auto& s)
    {
        const std::string before = s.code();
        s.switch_code(stateful_locale_name);
        EXPECT_TRUE(s.cvt_fail());
        EXPECT_EQ(s.code(), before);
        s.clear();
    };
    refused(IOv2::wcin);
    refused(IOv2::wcout);
    refused(IOv2::wcerr);
    refused(IOv2::wclog);

    oguard<true> out;
    IOv2::wcout << L"ab";
    IOv2::wcout.flush();
    EXPECT_EQ(out.contents(), "ab");
    EXPECT_TRUE(IOv2::wcout.good());
#else
    GTEST_SKIP() << "needs a stateful locale, which only glibc's localedef can build";
#endif
}

// Input cut off in the middle of a character is a decode failure, not a plain
// end of input -- but what came before it is still handed out: read() returns
// the two characters, then the stream reports cvtfailbit. Synchronized, the half
// character goes back to C stdio, and every read takes it up again, so clear()
// does not get past it -- get() and ignore() alike keep failing and never reach
// eof. reset() cannot drop it either, as it is C stdio's now: once getchar() has
// taken it, wcin reaches eof. Where stdin takes no pushback (Windows) it stays in
// wcin's buffer instead, as in_impl.h says, and reset() does drop it.
TEST(IoObjectsWchar, WcinHandsOutWhatCameBeforeACutOffCharacter)
{
    iguard g("ab\xe6");
    IOv2::wcin.reset();
    IOv2::wcin.switch_code("zh_CN.UTF-8");

    wchar_t buf[8] = {};
    wchar_t* end = IOv2::wcin.read(buf, 8);
    EXPECT_EQ(std::wstring(buf, end), L"ab");
    EXPECT_TRUE(IOv2::wcin.cvt_fail());

    for (int i = 0; i < 2; ++i)
    {
        IOv2::wcin.clear();
        wchar_t c = 0;
        EXPECT_FALSE(IOv2::wcin.get(c));
        EXPECT_TRUE(IOv2::wcin.cvt_fail());
        EXPECT_FALSE(IOv2::wcin.eof());

        IOv2::wcin.clear();
        IOv2::wcin.ignore(10);
        EXPECT_TRUE(IOv2::wcin.cvt_fail()) << "ignore() took the held half character for eof";
        EXPECT_FALSE(IOv2::wcin.eof());
    }

    IOv2::wcin.clear();
    IOv2::wcin.reset();
    EXPECT_EQ(std::getchar(), IOV2_TEST_WINDOWS ? EOF : 0xe6);
    wchar_t c = 0;
    EXPECT_FALSE(IOv2::wcin.get(c));
    EXPECT_TRUE(IOv2::wcin.eof());
    EXPECT_FALSE(IOv2::wcin.cvt_fail());
    IOv2::wcin.clear();
}
