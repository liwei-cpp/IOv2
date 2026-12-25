// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

#include <IOv2/common/clocale_wrapper.h>
#include <IOv2/common/defs.h>

#include <support/platform_macros.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <clocale>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#if IOV2_TEST_MACOS
#include <cerrno>
#include <crt_externs.h>
#include <fcntl.h>
#include <langinfo.h>
#include <mach-o/dyld.h>
#include <spawn.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#include <xlocale.h>
#endif

#if IOV2_TEST_WINDOWS
#include <ctime>
#include <cwchar>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>   // WideCharToMultiByte, to narrow as the CRT does

#include <support/import_redirect.h>
#endif

using namespace IOv2;

TEST(ClocaleWrapper, NothrowTraits)
{
    static_assert(std::is_nothrow_destructible_v<clocale_wrapper>);
    static_assert(std::is_nothrow_move_constructible_v<clocale_wrapper>);
    static_assert(std::is_nothrow_move_assignable_v<clocale_wrapper>);
}

// name() says which locale a wrapper holds but not whether it holds exactly one, so
// what the move and copy paths are checked for here is that they neither throw nor
// double-free. The freelocale() side is what the sanitizer and valgrind jobs are
// watching; NameSurvivesCopyAndMove covers the identity of what was handed over.
TEST(ClocaleWrapper, MoveConstructAndAssign)
{
    EXPECT_NO_THROW({
        clocale_wrapper loc1("C");
        clocale_wrapper loc2(std::move(loc1));

        clocale_wrapper loc3("C");
        loc3 = std::move(loc2);

        // loc1 is moved-from, so this also exercises assignment into an empty
        // target rather than only replacing a live locale.
        loc1 = std::move(loc3);
    });
}

TEST(ClocaleWrapper, CopyConstructAndAssign)
{
    EXPECT_NO_THROW({
        clocale_wrapper loc1("C");
        clocale_wrapper loc2(loc1);

        clocale_wrapper loc3("C");
        loc3 = loc2;

        // Move loc3's locale away, then copy back into the moved-from target.
        clocale_wrapper loc4(std::move(loc3));
        loc3 = loc4;
    });
}

TEST(ClocaleWrapper, SelfAssignment)
{
    clocale_wrapper loc1("C");

    // Through a pointer, otherwise -Wself-assign-overloaded rejects it.
    EXPECT_NO_THROW([&loc1](clocale_wrapper* p) { loc1 = *p; }(&loc1));

    // Outside the macro: a #pragma inside a macro argument is not honoured, and
    // self-move-assignment is noexcept anyway, so there is nothing to wrap.
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wself-move"
#endif
    loc1 = std::move(loc1);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
}

// A moved-from wrapper holds a null locale_t, and both copy paths have to take
// the null branch rather than hand it to duplocale().
TEST(ClocaleWrapper, CopyFromMovedFrom)
{
    EXPECT_NO_THROW({
        clocale_wrapper loc1("C");
        clocale_wrapper loc2(std::move(loc1));

        clocale_wrapper loc3(loc1);
        clocale_wrapper loc4("C");
        loc4 = loc1;
    });
}

// The name is taken at its full std::string length. Cut at c_str() instead, a
// leading NUL would read as "" and quietly resolve the environment's locale in
// place of the one the caller named; a NUL further in would silently shorten it.
TEST(ClocaleWrapper, ANameWithAnEmbeddedNulIsRejected)
{
    EXPECT_THROW((void)clocale_wrapper(std::string("\0C", 2)), io_error);
    EXPECT_THROW((void)clocale_wrapper(std::string("C\0junk", 6)), io_error);
    EXPECT_THROW((void)clocale_wrapper(std::string("C\0", 2)), io_error);
}

// ctype_name() reports the locale's own resolved LC_CTYPE name, which is what lets it stand
// in for the string the wrapper was built from: "" is a lookup rather than a name and
// comes back concrete, and whatever comes back builds the same locale again. What an
// alias comes back as is the C library's call; the per-platform cases below pin it.
TEST(ClocaleWrapper, NameReportsTheResolvedLocale)
{
    EXPECT_EQ(clocale_wrapper("C").ctype_name(), "C");

    const std::string resolved = clocale_wrapper("").ctype_name();
    EXPECT_FALSE(resolved.empty());
    EXPECT_EQ(clocale_wrapper(resolved).ctype_name(), resolved);
}

// The default ori_facet_buf falls back on when no variable names a locale. It has to be a
// name this class builds; on Windows, where it is the user's default, the same locale ""
// resolves to. Newer Windows reports quc-Latn-GT by a narrow name the CRT cannot read back,
// which CI checks by running this suite under that user default.
TEST(ClocaleWrapper, TheNativeNameBuildsALocale)
{
    const std::string native = detail::clocale_native_name(LC_CTYPE);
    EXPECT_EQ(clocale_wrapper(native).ctype_name(), native);
#if IOV2_TEST_WINDOWS
    EXPECT_EQ(native, clocale_wrapper("").ctype_name());
#endif
}

// A copy is a locale of its own, and it has to be the same locale; the source of a move
// keeps nothing and can no longer be asked. "C" because it is the one name every
// platform knows; "POSIX" is not one on Windows.
TEST(ClocaleWrapper, NameSurvivesCopyAndMove)
{
    clocale_wrapper loc1("C");
    const std::string name = loc1.ctype_name();
    clocale_wrapper loc2(loc1);
    EXPECT_EQ(loc2.ctype_name(), name);

    clocale_wrapper loc3(std::move(loc1));
    EXPECT_EQ(loc3.ctype_name(), name);
    EXPECT_THROW((void)loc1.ctype_name(), io_error);
}

// name(), deprecated until 3.0 removes it, is ctype_name() under its old name.
TEST(ClocaleWrapper, TheDeprecatedNameIsCtypeName)
{
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push)
#pragma warning(disable : 4996)
#else
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
    clocale_wrapper loc("C");
    EXPECT_EQ(loc.name(), loc.ctype_name());
    clocale_wrapper moved(std::move(loc));
    EXPECT_THROW((void)loc.name(), io_error);
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#else
#pragma GCC diagnostic pop
#endif
}

// is_utf8() is asked of the locale, not read off the spelling of its name: "C" has no
// UTF-8 in its name and is none, and a locale of the same language in another encoding
// is none either. The legacy encoding is named the way each platform names one.
TEST(ClocaleWrapper, IsUtf8TellsTheEncoding)
{
    EXPECT_FALSE(clocale_wrapper("C").is_utf8());
#if IOV2_TEST_WINDOWS
    EXPECT_FALSE(clocale_wrapper("German_Germany.1252").is_utf8());
#else
    EXPECT_FALSE(clocale_wrapper("zh_CN.GBK").is_utf8());
    EXPECT_TRUE(clocale_wrapper("C.UTF-8").is_utf8());
#endif
#if IOV2_TEST_MACOS
    // macOS works CODESET out from the name: "" for these, whose data is UTF-8, and
    // "UTF-8@latin" for the last. A single-byte encoding stays no UTF-8.
    EXPECT_TRUE(clocale_wrapper("en_US").is_utf8());
    EXPECT_TRUE(clocale_wrapper("zh_CN").is_utf8());
    EXPECT_TRUE(clocale_wrapper("sr_RS.UTF-8@latin").is_utf8());
    EXPECT_FALSE(clocale_wrapper("cs_CZ.ISO8859-2").is_utf8());
#endif
    EXPECT_TRUE(clocale_wrapper("zh_CN.UTF-8").is_utf8());
}

// The answer belongs to the locale, so a copy gives it too -- on Windows a copy is
// rebuilt from what the original kept -- and the source of a move can no longer be asked.
TEST(ClocaleWrapper, IsUtf8SurvivesCopyAndMove)
{
    clocale_wrapper loc1("zh_CN.UTF-8");
    clocale_wrapper loc2(loc1);
    EXPECT_TRUE(loc2.is_utf8());

    clocale_wrapper loc3(std::move(loc1));
    EXPECT_TRUE(loc3.is_utf8());
    EXPECT_THROW((void)loc1.is_utf8(), io_error);
}

// ---------------------------------------------------------------------------
// The name a clocale_wrapper reports is the C library's, and each library spells
// and normalizes names its own way, so what is expected differs by platform.
// ---------------------------------------------------------------------------

// glibc normalizes an alias in the name it reports: "POSIX" comes back as "C", and so
// does a copy of it.
TEST(ClocaleWrapperGlibc, PosixIsReportedAsC)
{
#if IOV2_TEST_LINUX_GLIBC
    const clocale_wrapper loc("POSIX");
    EXPECT_EQ(loc.ctype_name(), "C");
    EXPECT_EQ(clocale_wrapper(loc).ctype_name(), "C");
#else
    GTEST_SKIP() << "glibc's normalization of locale names";
#endif
}

namespace
{
#if IOV2_TEST_MACOS
    // What newlocale looks at for LC_CTYPE: LC_ALL outranks LC_CTYPE, which outranks LANG.
    constexpr const char* kLocaleVars[] = {"LC_ALL", "LC_CTYPE", "LANG"};
#endif

    class ClocaleWrapperMacosEnv : public ::testing::Test
    {
#if IOV2_TEST_MACOS
    protected:
        void SetUp() override
        {
            for (const char* name : kLocaleVars)
            {
                const char* value = std::getenv(name);
                m_saved.push_back(value ? std::optional<std::string>(value) : std::nullopt);
                ::unsetenv(name);
            }
        }

        void TearDown() override
        {
            for (std::size_t i = 0; i < std::size(kLocaleVars); ++i)
            {
                if (m_saved[i]) ::setenv(kLocaleVars[i], m_saved[i]->c_str(), 1);
                else            ::unsetenv(kLocaleVars[i]);
            }
        }

        std::vector<std::optional<std::string>> m_saved;
#endif
    };
}

// macOS reports the name as given: "POSIX" is not normalized to "C", and the name
// still builds the same locale again.
TEST(ClocaleWrapperMacos, PosixIsReportedAsPosix)
{
#if IOV2_TEST_MACOS
    const clocale_wrapper loc("POSIX");
    EXPECT_EQ(loc.ctype_name(), "POSIX");
    EXPECT_EQ(clocale_wrapper(loc).ctype_name(), "POSIX");
    EXPECT_EQ(clocale_wrapper(loc.ctype_name()).ctype_name(), "POSIX");
#else
    GTEST_SKIP() << "Apple libc's spelling of locale names";
#endif
}

// "C" and "POSIX" share one LC_CTYPE component in Apple's libc, and building either writes
// its name into it over the other's. A wrapper keeps the name it was built from all the same,
// and so does a copy made after the other one was built.
TEST(ClocaleWrapperMacos, CAndPosixKeepTheirNames)
{
#if IOV2_TEST_MACOS
    const clocale_wrapper c("C");
    const clocale_wrapper posix("POSIX");
    EXPECT_EQ(c.ctype_name(), "C");
    EXPECT_EQ(clocale_wrapper(c).ctype_name(), "C");

    const clocale_wrapper c_again("C");
    EXPECT_EQ(posix.ctype_name(), "POSIX");
    EXPECT_EQ(clocale_wrapper(posix).ctype_name(), "POSIX");
#else
    GTEST_SKIP() << "Apple libc's C and POSIX locales";
#endif
}

// A wrapper built from "" is named after the variable newlocale itself went by: LC_ALL, then
// LC_CTYPE, then LANG, the first that is set and not empty, or "C" if none is. For a locale
// other than "C" and "POSIX", querylocale is reliable and has to agree.
TEST_F(ClocaleWrapperMacosEnv, TheEmptyNameIsResolvedAsNewlocaleResolvesIt)
{
#if IOV2_TEST_MACOS
    EXPECT_EQ(clocale_wrapper("").ctype_name(), "C");

    const auto expect_name = [](const char* expected) {
        const clocale_wrapper loc("");
        EXPECT_EQ(loc.ctype_name(), expected);
        EXPECT_STREQ(::querylocale(LC_CTYPE_MASK, loc.handle()), expected);
    };
    ::setenv("LANG", "en_US.UTF-8", 1);
    expect_name("en_US.UTF-8");
    ::setenv("LC_CTYPE", "zh_CN.UTF-8", 1);
    expect_name("zh_CN.UTF-8");
    ::setenv("LC_ALL", "", 1);   // set but empty: passed over
    expect_name("zh_CN.UTF-8");
    ::setenv("LC_ALL", "fr_FR.UTF-8", 1);
    expect_name("fr_FR.UTF-8");
#else
    GTEST_SKIP() << "Apple libc's resolution of \"\"";
#endif
}

// UTF-8 is a locale with an LC_CTYPE category and nothing else, which newlocale(LC_ALL_MASK)
// rejects. "" picks it up under LC_CTYPE=UTF-8, and the name reported then builds a wrapper
// again: LC_CTYPE from it, the other categories "C" whatever the thread's locale is (Apple's
// newlocale would take them from there for a partial mask with no base).
TEST_F(ClocaleWrapperMacosEnv, ACtypeOnlyLocaleNameBuildsAWrapperWithTheRestC)
{
#if IOV2_TEST_MACOS
    ::setenv("LC_CTYPE", "UTF-8", 1);
    const clocale_wrapper loc("");
    ASSERT_EQ(loc.ctype_name(), "UTF-8");

    const clocale_wrapper french("fr_FR.UTF-8");
    ASSERT_STREQ(::nl_langinfo_l(RADIXCHAR, french.handle()), ",");
    const detail::posix_locale_scope scope(french.handle());

    const clocale_wrapper again(loc.ctype_name());
    EXPECT_EQ(again.ctype_name(), "UTF-8");
    EXPECT_STREQ(::querylocale(LC_CTYPE_MASK, again.handle()), "UTF-8");
    EXPECT_TRUE(again.is_utf8());
    EXPECT_STREQ(::nl_langinfo_l(RADIXCHAR, again.handle()), ".");

    EXPECT_THROW((void)clocale_wrapper("IOv2.locale.does.not.exist"), io_error);
#else
    GTEST_SKIP() << "Apple libc's LC_CTYPE-only UTF-8 locale";
#endif
}

// Some locales macOS ships lack a category or more: la_LN.ISO8859-1 has no LC_MESSAGES,
// LC_MONETARY or LC_NUMERIC, sr_RS.ISO8859-2 no LC_MESSAGES. newlocale(LC_ALL_MASK) fails on the
// missing file (ENOENT), and the wrapper takes such a name as it takes "UTF-8": LC_CTYPE from
// it, the other categories "C".
TEST(ClocaleWrapperMacos, ALocaleMissingACategoryGivesLcCtypeAlone)
{
#if IOV2_TEST_MACOS
    for (const char* name : {"la_LN.ISO8859-1", "sr_RS.ISO8859-2"}) {
        SCOPED_TRACE(name);
        try {
            const clocale_wrapper loc(name);
            EXPECT_EQ(loc.ctype_name(), name);
            EXPECT_STREQ(::querylocale(LC_CTYPE_MASK, loc.handle()), name);
            EXPECT_STREQ(::querylocale(LC_NUMERIC_MASK, loc.handle()), "C");
        } catch (const io_error& e) { ADD_FAILURE() << e.what(); }
    }
#else
    GTEST_SKIP() << "the locales macOS ships";
#endif
}

// Apple's newlocale gives up on the first category that fails to load, for want of a file
// descriptor too, while an LC_CTYPE in its cache loads without one. The fallback to LC_CTYPE
// alone, meant for a missing file, made a complete fr_FR.UTF-8 then into its LC_CTYPE with the
// rest "C", quietly (the decimal point '.'). Only ENOENT falls back now: with the descriptors
// used up and fr_FR.UTF-8's LC_CTYPE cached, construction throws io_error.
TEST(ClocaleWrapperMacos, RunningOutOfDescriptorsIsNotALocaleWithLcCtypeAlone)
{
#if IOV2_TEST_MACOS
    const char* const name = "fr_FR.UTF-8";
    // Fill every category's cache with another locale, then LC_CTYPE's with this one.
    { const clocale_wrapper evict("de_DE.UTF-8"); }
    const clocale_wrapper c_locale("C");
    if (const locale_t warm = ::newlocale(LC_CTYPE_MASK, name, c_locale.handle()))
        ::freelocale(warm);

    rlimit old_limit{};
    ASSERT_EQ(::getrlimit(RLIMIT_NOFILE, &old_limit), 0);
    rlimit low = old_limit;
    low.rlim_cur = 128;
    ASSERT_EQ(::setrlimit(RLIMIT_NOFILE, &low), 0);
    std::vector<int> fds;
    for (int fd; (fd = ::open("/dev/null", O_RDONLY)) >= 0;)
        fds.push_back(fd);
    // Nothing is reported until the descriptors are back.
    errno = 0;
    const locale_t raw = ::newlocale(LC_ALL_MASK, name, nullptr);
    const int raw_errno = errno;
    if (raw)
        ::freelocale(raw);
    bool threw = false;
    std::string built;
    try {
        const clocale_wrapper loc(name);
        built = std::string("radix '") + ::nl_langinfo_l(RADIXCHAR, loc.handle()) + "'";
    } catch (const io_error&) { threw = true; }
    for (const int fd : fds)
        ::close(fd);
    ASSERT_EQ(::setrlimit(RLIMIT_NOFILE, &old_limit), 0);

    if (raw != nullptr || raw_errno != EMFILE)
        GTEST_SKIP() << "newlocale did not run out of descriptors (errno " << raw_errno
                     << "): every category it needs was cached";
    EXPECT_TRUE(threw) << "built " << built;
    const clocale_wrapper again(name);
    EXPECT_STREQ(::nl_langinfo_l(RADIXCHAR, again.handle()), ",");
#else
    GTEST_SKIP() << "Apple libc's locale loading";
#endif
}

// Apple's newlocale looks for its locale directory before it reads any name but a null one, and
// fails with ENAMETOOLONG for a PATH_LOCALE of 980 bytes or more: "C" and "POSIX" did not
// build, so not a number could be formatted with a facet. They are built from a null name now.
// The directory is looked for once per process, so the case runs in a child: this test binary
// again, with that PATH_LOCALE, running the case below alone.
TEST(ClocaleWrapperMacos, CAndPosixBuildUnderALongPathLocale)
{
#if IOV2_TEST_MACOS
    char self[4096];
    std::uint32_t size = sizeof self;
    ASSERT_EQ(::_NSGetExecutablePath(self, &size), 0);
    const std::string path_locale = "PATH_LOCALE=/" + std::string(1023, 'a');
    std::vector<std::string> env_strings = {path_locale, "IOV2_TEST_LONG_PATH_LOCALE_CHILD=1"};
    for (char** e = *::_NSGetEnviron(); *e; ++e)
        if (!std::string_view(*e).starts_with("PATH_LOCALE="))
            env_strings.emplace_back(*e);
    std::vector<char*> envp;
    for (auto& s : env_strings)
        envp.push_back(s.data());
    envp.push_back(nullptr);
    std::string filter = "--gtest_filter=ClocaleWrapperMacos.CAndPosixBuildUnderALongPathLocaleChild";
    char* argv[] = {self, filter.data(), nullptr};
    pid_t pid = 0;
    ASSERT_EQ(::posix_spawn(&pid, self, nullptr, nullptr, argv, envp.data()), 0);
    int status = 0;
    ASSERT_EQ(::waitpid(pid, &status, 0), pid);
    ASSERT_TRUE(WIFEXITED(status)) << "status " << status;
    EXPECT_EQ(WEXITSTATUS(status), 42) << "1: the child's checks failed; 0: it did not run them";
#else
    GTEST_SKIP() << "Apple libc's PATH_LOCALE";
#endif
}

// The child of the case above; skips unless run by it. Exits 42 when every check passes.
TEST(ClocaleWrapperMacos, CAndPosixBuildUnderALongPathLocaleChild)
{
#if IOV2_TEST_MACOS
    if (std::getenv("IOV2_TEST_LONG_PATH_LOCALE_CHILD") == nullptr)
        GTEST_SKIP() << "run by ClocaleWrapperMacos.CAndPosixBuildUnderALongPathLocale";
    // The directory cannot be found, so the name of every locale on disk fails, and not with
    // ENOENT: none of them falls back to LC_CTYPE alone either.
    errno = 0;
    EXPECT_EQ(::newlocale(LC_ALL_MASK, "C", nullptr), nullptr);
    EXPECT_EQ(errno, ENAMETOOLONG);
    for (const char* name : {"C", "POSIX"}) {
        SCOPED_TRACE(name);
        try {
            const clocale_wrapper loc(name);
            EXPECT_EQ(loc.ctype_name(), name);
            EXPECT_STREQ(::nl_langinfo_l(RADIXCHAR, loc.handle()), ".");
            EXPECT_FALSE(loc.is_utf8());
            EXPECT_EQ(clocale_wrapper(loc).ctype_name(), name);
        } catch (const io_error& e) { ADD_FAILURE() << e.what(); }
    }
    EXPECT_THROW((void)clocale_wrapper("fr_FR.UTF-8"), io_error);
    std::_Exit(::testing::Test::HasFailure() ? 1 : 42);
#else
    GTEST_SKIP() << "Apple libc's PATH_LOCALE";
#endif
}

#if IOV2_TEST_WINDOWS
namespace
{
    // A locale every Windows has, and one whose decimal point is not the C locale's.
    constexpr const char* kGerman = "German_Germany.1252";

    std::string thread_locale() { return std::setlocale(LC_ALL, nullptr); }
    int thread_mode() { return _configthreadlocale(0); }

    // What lc and loc format: decimal point, currency symbol, a day's and a month's name.
    std::string format_data(const std::lconv& lc, _locale_t loc)
    {
        std::tm t{};
        t.tm_year = 124;
        t.tm_mon = 10;
        t.tm_mday = 3;
        t.tm_wday = 0;
        char buf[128];
        const std::size_t n = _strftime_l(buf, sizeof buf, "%A %B", &t, loc);
        return std::string(lc.decimal_point) + "|" + lc.currency_symbol + "|" + std::string(buf, n);
    }

    // What the thread's locale formats.
    std::string locale_data() { return format_data(*std::localeconv(), nullptr); }

    // What a wrapper's locale formats, read off the locale itself: no thread is switched.
    std::string locale_data(const clocale_wrapper& w)
    {
        return format_data(detail::clocale_lconv(w.handle()), w.handle()->loc);
    }

    // Which locale the thread is in, and which a wrapper holds (see detail::clocale_identity).
    detail::clocale_identity thread_identity()
    {
        detail::clocale_identity res;
        for (std::size_t i = 0; i < detail::clocale_categories.size(); ++i)
            if (const wchar_t* nls = ___lc_locale_name_func()[detail::clocale_categories[i].second])
                res.nls[i] = nls;
        res.ctype_cp   = ___lc_codepage_func();
        res.collate_cp = ___lc_collate_cp_func();
        return res;
    }
    detail::clocale_identity identity_of(const clocale_wrapper& w)
    {
        return detail::clocale_identity_of(detail::clocale_data_of(w.handle()->loc));
    }

    // What setlocale(LC_ALL, nullptr) would read back on a thread in a wrapper's locale, in ASCII.
    std::string read_back_of(const clocale_wrapper& w)
    {
        const std::wstring wide = detail::clocale_read_back_of(detail::clocale_data_of(w.handle()->loc));
        std::string res;
        for (const wchar_t c : wide)
            res += static_cast<char>(c);
        return res;
    }

    // Names whose locale the CRT reads back under a name it takes back only in the thread that
    // has just parsed it (Windows Server 2022 and 2025: the first four), or parses afresh into
    // another locale (ZZZ_TGO), or into the same one under another NLS name (ESN_ESP, Ewe_Togo,
    // a locale the CRT makes up), or that is not shaped as the names the wrapper takes (Wine: the
    // last three, "_Myanmar (Burma).936" and so on). Names this Windows does not know are skipped.
    constexpr const char* kNamesReadBackOddly[] = {"English_SHN", "Dutch_BES", "ZZZ_NGA", "ZZZ_TZA", "ZZZ_TGO",
                                                  "ESN_ESP", "Ewe_Togo", "ZZZ_MMR", "ZZZ_NPL", "ZZZ_SYR"};

    // locale_data() in a fresh thread, in per-thread mode, set to name; nullopt if the CRT refuses it.
    std::optional<std::string> locale_data_of(const char* name)
    {
        std::optional<std::string> res;
        std::thread([&] {
            _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
            if (std::setlocale(LC_ALL, name) != nullptr)
                res = locale_data();
        }).join();
        return res;
    }

    // The string NLS gives for item of the locale named nls, in ASCII; empty if it gives none or
    // one with other characters.
    std::string nls_ascii(const wchar_t* nls, LCTYPE item)
    {
        wchar_t text[128] = {};
        if (GetLocaleInfoEx(nls, item, text, 128) <= 1)
            return {};
        std::string res;
        for (const wchar_t* p = text; *p != L'\0'; ++p)
        {
            if (*p >= 0x80)
                return {};
            res += static_cast<char>(*p);
        }
        return res;
    }

    // Every locale the system has, by the names a program would give: its BCP-47 name, and for a
    // specific locale that with ".utf8" and the abbreviated "LLL_CCC".
    BOOL CALLBACK add_system_locale(LPWSTR nls, DWORD /*flags*/, LPARAM names)
    {
        auto& res = *reinterpret_cast<std::vector<std::string>*>(names);   // NOLINT(performance-no-int-to-ptr)
        const std::string bcp47 = nls_ascii(nls, LOCALE_SNAME);
        if (bcp47.empty())
            return TRUE;
        res.push_back(bcp47);
        if (bcp47.find('-') == std::string::npos)
            return TRUE;
        res.push_back(bcp47 + ".utf8");
        const std::string language = nls_ascii(nls, LOCALE_SABBREVLANGNAME);
        const std::string country = nls_ascii(nls, LOCALE_SABBREVCTRYNAME);
        if (!language.empty() && !country.empty())
            res.push_back(language + '_' + country);
        return TRUE;
    }
}
#endif

// For GB18030 (54936) and the ISCII code pages (57002 to 57011) Windows refuses the flags the
// UCRT always passes to MultiByteToWideChar, so the CRT converts nothing in such a locale, 'A'
// included. _wcreate_locale builds one all the same; the wrapper refuses it, as setlocale's
// null did before. Where Windows does convert in the code page (Wine), it is left alone.
TEST(ClocaleWrapperWindows, ACodePageTheCrtConvertsNothingInIsRefused)
{
#if IOV2_TEST_WINDOWS
    int refused = 0;
    std::vector<unsigned> code_pages{54936};
    for (unsigned cp = 57002; cp <= 57011; ++cp)
        code_pages.push_back(cp);
    for (const unsigned cp : code_pages)
    {
        if (IsValidCodePage(cp) == FALSE)
            continue;
        wchar_t wc = 0;
        if (MultiByteToWideChar(cp, MB_PRECOMPOSED | MB_ERR_INVALID_CHARS, "A", 1, &wc, 1) != 0)
            continue;
        ++refused;
        const std::string name = "." + std::to_string(cp);
        EXPECT_THROW(clocale_wrapper{name}, io_error) << name;
        EXPECT_THROW(clocale_wrapper{"LC_COLLATE=C;LC_CTYPE=" + name + ";LC_MONETARY=C;LC_NUMERIC=C;LC_TIME=C"},
                     io_error)
            << name;
    }
    if (refused == 0)
        GTEST_SKIP() << "no such code page here";
#else
    GTEST_SKIP() << "the UCRT only";
#endif
}

// The layout check reads en-US, and the UCRT asks NLS for its formats without
// LOCALE_NOUSEROVERRIDE: where en-US is the user's default locale they are the ones the user set
// in the region settings. Checked against fixed values, a thousands separator or a currency
// position the user had changed made every named locale refused as laid out wrongly. Each
// override is set for the current user, a fresh process (the check is asked once per process)
// builds named locales under it, and the user's value is set back. It changes the user's
// settings, so it runs on CI's runners alone.
TEST(ClocaleWrapperWindowsDeathTest, TheLayoutCheckTakesTheUsersOwnEnUsFormats)
{
#if IOV2_TEST_WINDOWS
    std::array<wchar_t, 8> ci{};
    if (GetEnvironmentVariableW(L"GITHUB_ACTIONS", ci.data(), static_cast<DWORD>(ci.size())) == 0
        || std::wstring_view(ci.data()) != L"true")
        GTEST_SKIP() << "changes the user's region settings: on CI only";
    std::array<wchar_t, LOCALE_NAME_MAX_LENGTH> user{};
    if (GetUserDefaultLocaleName(user.data(), static_cast<int>(user.size())) == 0
        || std::wstring_view(user.data()) != L"en-US")
        GTEST_SKIP() << "the user's default locale is not en-US";
    const std::pair<LCTYPE, const wchar_t*> overrides[] = {{LOCALE_STHOUSAND, L" "}, {LOCALE_ICURRENCY, L"1"}};
    for (const auto& [item, value] : overrides)
    {
        std::array<wchar_t, 16> old{};
        ASSERT_GT(GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, item, old.data(), static_cast<int>(old.size())), 0);
        ASSERT_NE(SetLocaleInfoW(LOCALE_USER_DEFAULT, item, value), FALSE);
        struct put_back
        {
            LCTYPE item;
            const wchar_t* old;
            ~put_back() { SetLocaleInfoW(LOCALE_USER_DEFAULT, item, old); }
        } const guard{item, old.data()};
        std::array<wchar_t, 16> now{};
        GetLocaleInfoEx(L"en-US", item, now.data(), static_cast<int>(now.size()));
        ASSERT_EQ(std::wstring_view(now.data()), value) << "NLS does not give the override for en-US";
        EXPECT_EXIT(
            {
                try
                {
                    const clocale_wrapper german("de-DE");
                    const clocale_wrapper users("");
                    std::_Exit(users.ctype_name() == "en-US" ? 0 : 2);
                }
                catch (...)
                {
                    std::_Exit(1);
                }
            },
            testing::ExitedWithCode(0), "");
    }
#else
    GTEST_SKIP() << "the UCRT only";
#endif
}

#if IOV2_TEST_WINDOWS
namespace
{
// GetLocaleInfoEx as the wrapper calls it, stopping the thread given in its first call until let go.
std::atomic<DWORD> g_stopped_thread{0};
HANDLE g_stopped = nullptr;   // set once that thread has stopped
HANDLE g_let_go = nullptr;
decltype(&GetLocaleInfoEx) g_real_get_locale_info = nullptr;

int WINAPI stopping_get_locale_info(LPCWSTR name, LCTYPE type, LPWSTR data, int size)
{
    DWORD self = GetCurrentThreadId();
    if (g_stopped_thread.compare_exchange_strong(self, 0))
    {
        SetEvent(g_stopped);
        WaitForSingleObject(g_let_go, INFINITE);
    }
    return g_real_get_locale_info(name, type, data, size);
}

// Builds a locale while another thread is stopped in the layout check, and ends the process: 0 if
// it was built, 2 if there was no import to redirect, 3 if the first thread did not stop, 4 if
// the second waited for it.
[[noreturn]] void build_while_the_layout_check_is_stopped()
{
    g_stopped = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_let_go = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (iov2_test::redirect_import(GetModuleHandleW(nullptr), "GetLocaleInfoEx",
                                   reinterpret_cast<void*>(&stopping_get_locale_info),
                                   reinterpret_cast<void**>(&g_real_get_locale_info)) == 0)
        std::_Exit(2);
    std::thread first([] {
        g_stopped_thread = GetCurrentThreadId();
        const clocale_wrapper loc("en-US");
    });
    if (WaitForSingleObject(g_stopped, 30'000) != WAIT_OBJECT_0)
        TerminateProcess(GetCurrentProcess(), 3);
    const HANDLE built = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::thread second([built] {
        const clocale_wrapper loc("de-DE");
        SetEvent(built);
    });
    if (WaitForSingleObject(built, 30'000) != WAIT_OBJECT_0)
        TerminateProcess(GetCurrentProcess(), 4);
    SetEvent(g_let_go);
    first.join();
    second.join();
    std::_Exit(0);
}
}
#endif

// A thread stopped inside the layout check keeps no other from building a locale. The check used
// to run in the initialization of a local static: a second thread waited for the first to finish
// it, and where that one held the loader lock (DllMain, a DLL's static initialization) and the
// first needed it, for the UCRT to look up its NLS functions, neither went on. A thread
// ExitProcess had ended inside the check left every later construction waiting too. In a fresh
// process, as Windows' death tests are, where the check has not passed yet.
TEST(ClocaleWrapperWindowsDeathTest, AThreadStoppedInTheLayoutCheckBlocksNoOther)
{
#if IOV2_TEST_WINDOWS
    EXPECT_EXIT(build_while_the_layout_check_is_stopped(), testing::ExitedWithCode(0), "");
#else
    GTEST_SKIP() << "the UCRT only";
#endif
}

#if IOV2_TEST_WINDOWS
namespace
{
// GetLocaleInfoEx as the wrapper calls it, giving a thousands separator the CRT does not have
// while told to: what the layout check reads then differs, as where the user changes it between
// the check's two readings.
std::atomic<bool> g_other_separator{true};

int WINAPI other_separator_get_locale_info(LPCWSTR name, LCTYPE type, LPWSTR data, int size)
{
    if (g_other_separator && (type & 0xFFFF) == LOCALE_STHOUSAND && size > 1)
    {
        data[0] = L'x';
        data[1] = L'\0';
        return 2;
    }
    return g_real_get_locale_info(name, type, data, size);
}

bool german_is_built()
{
    try
    {
        const clocale_wrapper loc("de-DE");
        return true;
    }
    catch (const io_error&)
    {
        return false;
    }
}

// Builds a locale while the layout check says no and once it says yes, and ends the process: 0 if
// it was refused, refused again and then built, 2 if there was no import to redirect, 3 if it was
// built at first, 4 if it was the second time, 5 if it was refused to the end.
[[noreturn]] void build_once_the_layout_matches()
{
    if (iov2_test::redirect_import(GetModuleHandleW(nullptr), "GetLocaleInfoEx",
                                   reinterpret_cast<void*>(&other_separator_get_locale_info),
                                   reinterpret_cast<void**>(&g_real_get_locale_info)) == 0)
        std::_Exit(2);
    if (german_is_built())
        std::_Exit(3);
    if (german_is_built())
        std::_Exit(4);
    g_other_separator = false;
    std::_Exit(german_is_built() ? 0 : 5);
}
}
#endif

// A layout check that says no is asked again: en-US's formats are read from the UCRT and from NLS
// one after the other, and a user changing them in between makes them differ. That "no" used to be
// kept, and every named locale was refused from then on.
TEST(ClocaleWrapperWindowsDeathTest, ALayoutCheckThatFailedIsAskedAgain)
{
#if IOV2_TEST_WINDOWS
    EXPECT_EXIT(build_once_the_layout_matches(), testing::ExitedWithCode(0), "");
#else
    GTEST_SKIP() << "the UCRT only";
#endif
}

#if IOV2_TEST_WINDOWS
namespace
{
// The user's default locale the CRT is told of, in place of the system's.
const wchar_t* g_user_default = L"";
decltype(&GetProcAddress) g_real_get_proc_address = nullptr;

int WINAPI given_user_default(LPWSTR name, int size)
{
    const std::wstring_view given = g_user_default;
    if (size <= static_cast<int>(given.size()))
        return 0;
    *std::ranges::copy(given, name).out = L'\0';
    return static_cast<int>(given.size()) + 1;
}

FARPROC WINAPI get_proc_address(HMODULE module, LPCSTR name)
{
    if (reinterpret_cast<std::uintptr_t>(name) > 0xFFFF && std::string_view(name) == "GetUserDefaultLocaleName")
        return reinterpret_cast<FARPROC>(reinterpret_cast<void (*)()>(&given_user_default));
    return g_real_get_proc_address(module, name);
}

// What the CRT makes of ""; every name empty if it refuses.
detail::clocale_identity crt_user_default()
{
    detail::clocale_forget_parsed();
    const detail::clocale_crt_locale loc = detail::clocale_crt_create(LC_ALL, L"");
    if (!loc)
        return {};
    return detail::clocale_identity_of(detail::clocale_data_of(loc.get()));
}

// Resolves "" with each locale as the user's default, and ends the process: 0 if all was well, 1
// with the reason on stderr if not, 77 if nothing failed but the CRT took none of them as the
// user's default (it asks for that some other way, or does not know them).
[[noreturn]] void resolve_user_defaults()
{
    void* unused = nullptr;
    for (const HMODULE module : {GetModuleHandleW(nullptr), GetModuleHandleW(L"ucrtbase.dll"),
                                 GetModuleHandleW(L"ucrtbased.dll")})
        if (module != nullptr)
        {
            iov2_test::redirect_import(module, "GetUserDefaultLocaleName",
                                       reinterpret_cast<void*>(&given_user_default), &unused);
            iov2_test::redirect_import(module, "GetProcAddress", reinterpret_cast<void*>(&get_proc_address),
                                       reinterpret_cast<void**>(&g_real_get_proc_address));
        }

    int res = 0, seen = 0;
    const auto fail = [&res](const std::string& what) {
        std::fprintf(stderr, "%s\n", what.c_str());
        res = 1;
    };
    // Whether loc's name builds its LC_CTYPE again, in another thread and with user as the default.
    const auto builds_again = [](const clocale_wrapper& loc, const wchar_t* user) {
        g_user_default = user;
        bool again = false;
        std::thread([&] {
            try
            {
                const clocale_wrapper copy(loc.ctype_name());
                again = copy.handle()->ctype_bcp47 == loc.handle()->ctype_bcp47
                        && copy.handle()->ctype_cp == loc.handle()->ctype_cp;
            }
            catch (const std::exception&)
            {
            }
        }).join();
        return again;
    };
    // The first four have no ANSI code page, ru-RU and ja-JP another than an English system's. The
    // CRT's names for them parse into neutral locales, "Hindi_India.1252" into hi, or, as
    // "Ewe_Ghana.1252", into none; de-DE's gives it back on such a system.
    for (const wchar_t* user : {L"hi-IN", L"ka-GE", L"hy-AM", L"ee-GH", L"ru-RU", L"ja-JP", L"de-DE"})
    {
        std::string name;
        for (const wchar_t c : std::wstring_view(user))
            name += static_cast<char>(c);   // ASCII
        g_user_default = user;
        const detail::clocale_identity by_crt = crt_user_default();
        if (IsValidLocaleName(user) == FALSE || by_crt.nls[detail::clocale_category_index(LC_CTYPE)] != user)
            continue;
        ++seen;
        try
        {
            // The CRT's own locale, its code page included: the wide standard streams encode by it.
            const clocale_wrapper loc("");
            if (!(identity_of(loc) == by_crt))
                fail(name + ": built as another locale");
            const std::string native = detail::clocale_native_name(LC_CTYPE);
            if (native != loc.ctype_name())
                fail(name + ": ctype_name() is " + loc.ctype_name() + ", the native name " + native);
            // A code page alone is the user's default in that code page, which only the name given
            // gives back: a simple name, or LC_CTYPE's in a composite one.
            for (const char* given : {".850", "LC_COLLATE=C;LC_CTYPE=.850;LC_MONETARY=C;LC_NUMERIC=C;LC_TIME=C"})
            {
                const clocale_wrapper oem(given);
                if (oem.handle()->ctype_bcp47 != user || oem.handle()->ctype_cp != 850U)
                    fail(name + ": " + given + " is built as another locale");
            }
            if (!builds_again(loc, user))
                fail(name + ": " + loc.ctype_name() + " does not build it again");
        }
        catch (const std::exception& e)
        {
            fail(name + ": " + e.what());
        }
    }
    // Where another name gives LC_CTYPE back, the code page alone is not what is reported.
    try
    {
        g_user_default = L"en-US";
        const clocale_wrapper loc("LC_COLLATE=C;LC_CTYPE=.1252;LC_MONETARY=C;LC_NUMERIC=C;LC_TIME=C");
        if (!builds_again(loc, L"de-DE"))
            fail("LC_CTYPE=.1252 for en-US: " + loc.ctype_name() + " is another locale for de-DE");
    }
    catch (const std::exception& e)
    {
        fail(std::string("LC_CTYPE=.1252 for en-US: ") + e.what());
    }
    std::fflush(stderr);
    std::_Exit(res != 0 ? res : seen == 0 ? 77 : 0);
}
}
#endif

// The CRT gives the user's default locale the system's code page, whatever the locale's own: ru-RU
// is built with 1252 on an English system. Its name for that, "Russian_Russia.1252", parses into
// the neutral ru, and the BCP-47 name gives the locale's own code page (UTF-8 if it has none, as
// hi-IN), so no name was found and such a user got io_error from "" and "C" for the initial
// locale. The system's setting is left alone: the CRT is handed the default in its place. That
// does not take with every ucrtbase.dll (/MD), where the test is skipped, and an old UCRT gives
// ru-RU 1251 (10.0.10240, which the xwin builds link), so CI runs these tests with the setting
// itself switched too.
TEST(ClocaleWrapperWindowsDeathTest, AUserDefaultWithTheSystemsCodePageIsBuilt)
{
#if IOV2_TEST_WINDOWS
    int code = -1;
    EXPECT_EXIT(resolve_user_defaults(),
                [&code](int status) { code = status; return status == 0 || status == 77; }, "");
    if (code == 77)
        GTEST_SKIP() << "this CRT's user default cannot be replaced, or it knows none of the locales";
#else
    GTEST_SKIP() << "the UCRT only";
#endif
}

// A locale is built without switching a thread: _wcreate_locale, what the wrapper keeps read
// from the UCRT's own data. Every locale the system has, by every name add_system_locale gives,
// builds, if it does, the very locale a fresh thread setlocale sets to the name is in, and one
// whose ctype_name() builds its LC_CTYPE again, in another thread.
TEST(ClocaleWrapperWindows, EverySystemLocaleIsTheOneSetlocaleGives)
{
#if IOV2_TEST_WINDOWS
    std::vector<std::string> names;
    ASSERT_TRUE(EnumSystemLocalesEx(add_system_locale, LOCALE_ALL, reinterpret_cast<LPARAM>(&names), nullptr));
    std::size_t built = 0;
    std::vector<std::string> wrong;
    for (const std::string& name : names)
    {
        std::optional<clocale_wrapper> loc;
        try
        {
            loc.emplace(name);
        }
        catch (const io_error&)
        {
            continue;   // a locale whose LC_CTYPE no name gives back in every thread, refused as before
        }
        ++built;
        const detail::clocale_handle h = loc->handle();
        const detail::clocale_identity id = identity_of(*loc);
        bool same = false, ctype_again = false;
        std::thread([&] {
            _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
            // What the thread last parsed counts (see clocale_settle): parsed afresh. Set wide:
            // the narrow setlocale returns null when the name it reads back does not narrow
            // ("ZZZ_GTM" reads back as "Qʼeqchiʼ_Guatemala.936", with U+02BC), the locale set.
            _wsetlocale(LC_ALL, L"en-US");
            _wsetlocale(LC_ALL, L"C");
            const std::wstring wide(name.begin(), name.end());   // ASCII
            same = _wsetlocale(LC_ALL, wide.c_str()) != nullptr && thread_identity() == id;
        }).join();
        std::thread([&] {
            try
            {
                const clocale_wrapper ctype(loc->ctype_name());
                ctype_again = ctype.handle()->ctype_bcp47 == h->ctype_bcp47 && ctype.handle()->ctype_cp == h->ctype_cp;
            }
            catch (const std::exception&)
            {
            }
        }).join();
        if (!same || !ctype_again)
            wrong.push_back(name + (same ? "" : " not-setlocale's") +
                            (ctype_again ? "" : " ctype_name=" + loc->ctype_name()));
    }
    EXPECT_GT(built, names.size() / 2) << built << " of " << names.size() << " built";
    EXPECT_TRUE(wrong.empty()) << wrong.size() << " wrong, the first: " << wrong.front();
    std::printf("[          ] %zu names, %zu built\n", names.size(), built);
#else
    GTEST_SKIP() << "the CRT's locale names";
#endif
}

// "C" is built without the layout check, which reading its lconv makes up for.
TEST(ClocaleWrapperWindows, TheLconvOfCIsReadOnceTheLayoutIsChecked)
{
#if IOV2_TEST_WINDOWS
    const clocale_wrapper c("C");
    static_assert(!noexcept(detail::clocale_lconv(c.handle())));
    const lconv& data = detail::clocale_lconv(c.handle());
    EXPECT_STREQ(data.decimal_point, ".");
    EXPECT_STREQ(data.thousands_sep, "");
#else
    GTEST_SKIP() << "the UCRT only";
#endif
}

// The CRT does not know "POSIX", so neither does the wrapper.
TEST(ClocaleWrapperWindows, PosixIsNotAName)
{
#if IOV2_TEST_WINDOWS
    EXPECT_THROW((void)clocale_wrapper("POSIX"), io_error);
#else
    GTEST_SKIP() << "the CRT's locale names";
#endif
}

// The name is the CRT's spelling, and it builds the same locale again.
TEST(ClocaleWrapperWindows, NameIsTheCrtSpelling)
{
#if IOV2_TEST_WINDOWS
    const clocale_wrapper loc(kGerman);
    EXPECT_EQ(loc.ctype_name(), kGerman);
    EXPECT_EQ(clocale_wrapper(loc).ctype_name(), kGerman);
    EXPECT_EQ(clocale_wrapper(loc.ctype_name()).ctype_name(), kGerman);
#else
    GTEST_SKIP() << "the CRT's locale names";
#endif
}

// On newer Windows the CRT reports quc as "K'iche'_Guatemala.1252" and cannot read that back,
// so the wrapper keeps the name it was built from; older Windows reads it back, and the name
// is the CRT's. Either way it builds, copies and names itself like any other locale.
TEST(ClocaleWrapperWindows, ALocaleTheCrtCannotNameBackStillBuilds)
{
#if IOV2_TEST_WINDOWS
    const clocale_wrapper loc("quc");
    const std::string name = loc.ctype_name();
    EXPECT_TRUE(name == "quc" || name == "K'iche'_Guatemala.1252") << name;
    EXPECT_EQ(clocale_wrapper(loc).ctype_name(), name);
    EXPECT_EQ(clocale_wrapper(name).ctype_name(), name);
#else
    GTEST_SKIP() << "the CRT's locale names";
#endif
}

// A CRT name with non-ASCII characters is spelled in some code page, and the CRT reads a narrow
// name with the calling thread's: "Norwegian Bokm\xE5l_Norway.1252" names no locale in a .utf8
// thread (worse, E5 6C is invalid UTF-8, an invalid parameter that ends the process), nor does
// its UTF-8 spelling in a thread of code page 1252. ctype_name() reports the BCP-47 name instead
// ("nb-NO", "nb-NO.utf8"), in ASCII, which every thread reads back. Each locale is built in a
// thread of "C", where the CRT takes the bytes as they are.
TEST(ClocaleWrapperWindows, ANameWithNonAsciiCharactersIsReportedInAscii)
{
#if IOV2_TEST_WINDOWS
    for (const char* given : {"Norwegian Bokm\xE5l_Norway.1252", "Norwegian Bokm\xE5l_Norway.utf8"}) {
        SCOPED_TRACE(given);
        std::optional<clocale_wrapper> loc;
        std::thread([&] {
            _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
            std::setlocale(LC_ALL, "C");
            try { loc.emplace(given); } catch (const io_error& e) { ADD_FAILURE() << e.what(); }
        }).join();
        ASSERT_TRUE(loc.has_value());
        const std::string name = loc->ctype_name();
        EXPECT_TRUE(std::ranges::all_of(name, [](char c) { return static_cast<unsigned char>(c) < 0x80; }))
            << name;
        EXPECT_TRUE(name.starts_with("nb")) << name;
        EXPECT_EQ(name.ends_with(".utf8"), loc->is_utf8()) << name;
        for (const char* thread_name : {"C", ".utf8", "English_United States.1252", "Japanese_Japan.932"}) {
            SCOPED_TRACE(thread_name);
            std::thread([&] {
                _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
                ASSERT_NE(std::setlocale(LC_ALL, thread_name), nullptr);
                try {
                    const clocale_wrapper again(name);
                    EXPECT_EQ(again.ctype_name(), name);
                    EXPECT_EQ(again.is_utf8(), loc->is_utf8());
                } catch (const io_error& e) { ADD_FAILURE() << e.what(); }
            }).join();
        }
    }
#else
    GTEST_SKIP() << "the CRT's locale names";
#endif
}

// A name with non-ASCII characters and a code page no BCP-47 spelling carries (an OEM one, or
// ISCII, which a real machine takes for LC_CTYPE) had no ASCII spelling: ctype_name() reported
// the CRT's narrow name, which code page 850 garbles ("Norwegian Bokml_Norway.850", refused when
// handed back) and ISCII gives as null, reported "" and handed back as the user's default
// locale. It reports the three-letter abbreviation ("NOR_NOR.850"), handed back as the same
// LC_CTYPE in a thread of any code page. Built in a thread of "C", where the CRT takes the
// bytes as they are; a code page the CRT does not take there (ISCII on Wine) is passed over.
TEST(ClocaleWrapperWindows, ANonAsciiNameOfAnotherCodePageIsReportedByItsAbbreviation)
{
#if IOV2_TEST_WINDOWS
    for (const char* given : {"Norwegian Bokm\xE5l_Norway.850", "Norwegian Bokm\xE5l_Norway.57002"}) {
        SCOPED_TRACE(given);
        std::optional<clocale_wrapper> loc;
        bool taken = false;
        std::thread([&] {
            _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
            std::setlocale(LC_ALL, "C");
            taken = std::setlocale(LC_ALL, given) != nullptr;
            std::setlocale(LC_ALL, "C");
            if (!taken)
                return;
            try { loc.emplace(given); } catch (const io_error& e) { ADD_FAILURE() << e.what(); }
        }).join();
        if (!taken)
            continue;
        ASSERT_TRUE(loc.has_value());
        const std::string name = loc->ctype_name();
        EXPECT_FALSE(name.empty());
        EXPECT_TRUE(std::ranges::all_of(name, [](char c) { return static_cast<unsigned char>(c) < 0x80; }))
            << name;
        const unsigned int cp = loc->handle()->ctype_cp;
        const std::wstring nls = loc->handle()->ctype_bcp47;
        for (const char* thread_name : {"C", "English_United States.1252", "Japanese_Japan.932"}) {
            SCOPED_TRACE(thread_name);
            std::thread([&] {
                _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
                ASSERT_NE(std::setlocale(LC_ALL, thread_name), nullptr);
                try {
                    const clocale_wrapper again(name);
                    EXPECT_EQ(again.ctype_name(), name);
                    EXPECT_EQ(again.handle()->ctype_cp, cp);
                    EXPECT_EQ(again.handle()->ctype_bcp47, nls);
                } catch (const io_error& e) { ADD_FAILURE() << e.what(); }
            }).join();
        }
    }
#else
    GTEST_SKIP() << "the CRT's locale names";
#endif
}

// The CRT reads a narrow name with the calling thread's code page and takes a byte sequence that
// code page does not allow for an invalid parameter: on a .utf8 thread the 1252 spelling of
// "Norwegian Bokmål_Norway.1252" (E5 6C is invalid UTF-8), alone or in a composite name, ended
// the process there and then. It is refused with io_error; spelled in UTF-8 it builds there.
TEST(ClocaleWrapperWindows, ANarrowNameTheThreadsCodePageForbidsIsRefused)
{
#if IOV2_TEST_WINDOWS
    std::thread([] {
        _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
        ASSERT_NE(std::setlocale(LC_ALL, ".utf8"), nullptr);
        EXPECT_THROW((void)clocale_wrapper("Norwegian Bokm\xE5l_Norway.1252"), io_error);
        EXPECT_THROW((void)clocale_wrapper("LC_COLLATE=C;LC_CTYPE=Norwegian Bokm\xE5l_Norway.1252;"
                                           "LC_MONETARY=C;LC_NUMERIC=C;LC_TIME=C"), io_error);
        try {
            const clocale_wrapper utf8_spelled("Norwegian Bokm\xC3\xA5l_Norway.1252");
            EXPECT_FALSE(utf8_spelled.is_utf8());
        } catch (const io_error& e) { ADD_FAILURE() << e.what(); }
    }).join();
#else
    GTEST_SKIP() << "the CRT's per-thread locale mode";
#endif
}

// LC_CTYPE takes EBCDIC code pages (037, 500), and the narrow setlocale converts names with the
// code page of the thread's LC_CTYPE: asked or tried narrow while the thread was in the locale
// being named, the name came out in EBCDIC bytes ("English_United States.37" as C5 95 87 ...),
// and an ASCII candidate was read as EBCDIC, so ctype_name() reported bytes that no thread hands
// back. Names are asked and tried wide, so it reports the CRT's name in ASCII.
TEST(ClocaleWrapperWindows, AnEbcdicCodePageIsNamedInAscii)
{
#if IOV2_TEST_WINDOWS
    for (const char* given : {"English_United States.037", "German_Germany.500",
                              "LC_COLLATE=C;LC_CTYPE=English_United States.037;"
                              "LC_MONETARY=C;LC_NUMERIC=C;LC_TIME=C"}) {
        SCOPED_TRACE(given);
        for (const char* thread_name : {"C", "English_United States.1252"}) {
            SCOPED_TRACE(thread_name);
            std::thread([&] {
                _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
                ASSERT_NE(std::setlocale(LC_ALL, thread_name), nullptr);
                try {
                    const clocale_wrapper loc(given);
                    const std::string name = loc.ctype_name();
                    EXPECT_TRUE(std::ranges::all_of(name, [](char c) {
                        return static_cast<unsigned char>(c) < 0x80;
                    })) << name;
                    EXPECT_TRUE(name.ends_with(".37") || name.ends_with(".500")) << name;
                    const clocale_wrapper again(name);
                    EXPECT_EQ(again.ctype_name(), name);
                } catch (const io_error& e) { ADD_FAILURE() << e.what(); }
            }).join();
        }
    }
#else
    GTEST_SKIP() << "the CRT's code pages";
#endif
}

// A composite name the CRT reports runs past 130 characters easily, as here with three
// categories in one locale and one in another; the narrow _create_locale rejects that, so
// the wrapper builds and copies by the wide name.
TEST(ClocaleWrapperWindows, ALongCompositeNameBuilds)
{
#if IOV2_TEST_WINDOWS
    const std::string composite = "LC_COLLATE=German_Germany.1252;LC_CTYPE=German_Germany.1252;"
                                  "LC_MONETARY=German_Germany.1252;LC_NUMERIC=C;"
                                  "LC_TIME=German_Germany.1252";
    ASSERT_GT(composite.size(), 130U);
    const clocale_wrapper loc(composite);
    EXPECT_EQ(loc.ctype_name(), kGerman);
    const clocale_wrapper copy(loc);
    EXPECT_EQ(copy.ctype_name(), kGerman);
    EXPECT_EQ(read_back_of(copy), composite);
    EXPECT_STREQ(detail::clocale_lconv(copy.handle()).decimal_point, ".");
#else
    GTEST_SKIP() << "the CRT's locale names";
#endif
}

// setlocale takes a composite name as soon as one category is known, and leaves the missing
// and unknown ones as the thread had them. The wrapper takes only a name that gives each
// category once, each one the CRT knows, as glibc does; a single ';' may end it, as the CRT
// allows.
TEST(ClocaleWrapperWindows, ACompositeNameGivesEveryCategoryOnce)
{
#if IOV2_TEST_WINDOWS
    const clocale_wrapper numeric("LC_COLLATE=C;LC_CTYPE=C;LC_MONETARY=C;"
                                  "LC_NUMERIC=German_Germany.1252;LC_TIME=C");
    EXPECT_EQ(numeric.ctype_name(), "C");
    EXPECT_STREQ(detail::clocale_lconv(numeric.handle()).decimal_point, ",");
    EXPECT_EQ(clocale_wrapper("LC_COLLATE=C;LC_CTYPE=C;LC_MONETARY=C;"
                              "LC_NUMERIC=German_Germany.1252;LC_TIME=C;").ctype_name(), "C");

    EXPECT_THROW((void)clocale_wrapper("LC_COLLATE=C;LC_CTYPE=C;LC_MONETARY=C;"
                                       "LC_NUMERIC=C;LC_TIME=C;;"), io_error);
    EXPECT_THROW((void)clocale_wrapper("LC_CTYPE=C"), io_error);
    EXPECT_THROW((void)clocale_wrapper("LC_COLLATE=C;LC_CTYPE=Bogus;LC_MONETARY=C;"
                                       "LC_NUMERIC=C;LC_TIME=C"), io_error);
    EXPECT_THROW((void)clocale_wrapper("LC_COLLATE=C;LC_CTYPE=C;LC_CTYPE=C;LC_MONETARY=C;"
                                       "LC_NUMERIC=C;LC_TIME=C"), io_error);
    EXPECT_THROW((void)clocale_wrapper("LC_COLLATE=C;LC_CTYPE=C;LC_MONETARY=C;"
                                       "LC_NUMERIC=C;LC_TIME=C;LC_BOGUS=C"), io_error);
#else
    GTEST_SKIP() << "the CRT's composite locale names";
#endif
}

// setlocale reports a simple name as set once one category takes it: LC_CTYPE refuses code
// pages such as 10001 and 50220 that the other four take, and is left as the thread had it.
// The wrapper takes a simple name only when every category does.
TEST(ClocaleWrapperWindows, ASimpleNameSetForSomeCategoriesOnlyIsRefused)
{
#if IOV2_TEST_WINDOWS
    EXPECT_THROW((void)clocale_wrapper(".10001"), io_error);
    EXPECT_THROW((void)clocale_wrapper("English_United States.10001"), io_error);
    EXPECT_EQ(clocale_wrapper("English_United States.1252").ctype_name(), "English_United States.1252");
#else
    GTEST_SKIP() << "the CRT's locale names";
#endif
}

// No CRT function reports LC_TIME's code page, and LC_CTYPE, which the backend asks instead,
// refuses code pages LC_TIME takes (Windows: 10001, 50220, 52936, 55000, 57006; Wine: 10001
// only), so a composite name can give LC_TIME one. Its code page is the one the CRT reads
// back, the one strftime narrows the time names with.
TEST(ClocaleWrapperWindows, LcTimesCodePageIsTheOneTheCrtGoesBy)
{
#if IOV2_TEST_WINDOWS
    int built = 0;
    for (const unsigned int cp : {10001U, 50220U, 52936U, 55000U, 57006U})
    {
        SCOPED_TRACE(cp);
        const std::string name = "LC_COLLATE=German_Germany.1252;LC_CTYPE=German_Germany.1252;"
                                 "LC_MONETARY=German_Germany.1252;LC_NUMERIC=German_Germany.1252;"
                                 "LC_TIME=German_Germany." + std::to_string(cp);
        std::optional<clocale_wrapper> loc;
        try
        {
            loc.emplace(name);
        }
        catch (const io_error&)
        {
            continue;   // LC_TIME refuses it too: Wine installs few code pages
        }
        ++built;
        EXPECT_EQ(loc->handle()->ctype_cp, 1252U);
        EXPECT_EQ(loc->handle()->time_cp, cp);

        std::tm march{};
        march.tm_mon = 2;
        march.tm_mday = 1;
        march.tm_year = 126;
        char narrow[64];
        wchar_t wide[64];
        const std::size_t n = _strftime_l(narrow, sizeof narrow, "%B", &march, loc->handle()->loc);
        const std::size_t w = _wcsftime_l(wide, std::size(wide), L"%B", &march, loc->handle()->loc);
        ASSERT_GT(w, 0U);
        if (n == 0)
            continue;   // 52936 and 55000: the CRT's own strftime gives nothing
        char by_time_cp[64];
        const int m = WideCharToMultiByte(loc->handle()->time_cp, 0, wide, static_cast<int>(w),
                                          by_time_cp, static_cast<int>(sizeof by_time_cp), nullptr, nullptr);
        EXPECT_EQ(std::string(narrow, n), std::string(by_time_cp, m > 0 ? static_cast<std::size_t>(m) : 0));
    }
    EXPECT_GT(built, 0);   // 10001 on Windows and on Wine
#else
    GTEST_SKIP() << "the CRT's composite locale names";
#endif
}

// The CRT tells a composite name by "LC_" at the start, case-sensitively: any other name is a
// simple one, '=' or not, and a ',' starts a modifier it ignores. The wrapper tells them the
// same way, so such a name never reaches the CRT's parser of composite names, which ends the
// process on a long value.
TEST(ClocaleWrapperWindows, ANameNotStartingWithLcIsASimpleOne)
{
#if IOV2_TEST_WINDOWS
    EXPECT_EQ(clocale_wrapper("English_United States.1252,a=b").ctype_name(), "English_United States.1252");
    EXPECT_EQ(clocale_wrapper("English_United States.1252,a=" + std::string(200, 'x')).ctype_name(),
              "English_United States.1252");
    EXPECT_THROW((void)clocale_wrapper("lc_collate=C;lc_ctype=C;lc_monetary=C;lc_numeric=C;"
                                       "lc_time=English_United States.1252," + std::string(200, 'x')),
                 io_error);
#else
    GTEST_SKIP() << "the CRT's locale names";
#endif
}

// Only a name shaped as the CRT's own names are reaches the CRT: on Windows, not on Wine, the
// UCRT ends the process for some others, such as 16 characters or more after the '.' behind
// "de-DE" or "Ewe_Togo", a modifier counted. Here such names throw, or lose the modifier.
TEST(ClocaleWrapperWindows, ANameShapedUnlikeTheCrtsOwnIsRefused)
{
#if IOV2_TEST_WINDOWS
    const std::string composite = "LC_COLLATE=C;LC_CTYPE=C;LC_MONETARY=C;LC_NUMERIC=C;LC_TIME=";
    for (const std::string& name : {"de-DE." + std::string(16, 'Z'), "Ewe_Togo." + std::string(16, 'Z'),
                                    std::string("Lao_Laos.mfSqx0(LXJPOgiCrH0RK"),
                                    std::string("QYt.NPnovrroTI9YLWqAtMvo~F_Liberia"),
                                    std::string("German_Germany.123456"), std::string("German_Germany.0"),
                                    std::string("German_Germany.65536"), std::string("German_Germany."),
                                    std::string("German;Germany.1252"), std::string("German_Ger_many"),
                                    std::string(65, 'a') + "_Germany.1252", "German_" + std::string(65, 'b'),
                                    composite + "de-DE." + std::string(16, 'Z')})
    {
        SCOPED_TRACE(name);
        EXPECT_THROW((void)clocale_wrapper(name), io_error);
    }

    // The modifier stays away from the CRT, whatever follows the ',': with it the first two
    // end the process on Windows.
    for (const std::string& name : {"Ewe_Togo.1252," + std::string(12, 'x'), "de-DE.utf8," + std::string(11, 'x')})
    {
        SCOPED_TRACE(name);
        try
        {
            (void)clocale_wrapper(name);
        }
        catch (const io_error&)
        {
        }
    }
    EXPECT_EQ(clocale_wrapper("German_Germany.1252," + std::string(60, 'x')).ctype_name(), "German_Germany.1252");
    EXPECT_EQ(clocale_wrapper("de-DE,x").ctype_name(), "de-DE");   // the CRT refuses it with the modifier
    EXPECT_EQ(clocale_wrapper(composite + "German_Germany.1252," + std::string(20, 'x')).ctype_name(), "C");
    EXPECT_NO_THROW((void)clocale_wrapper(".1252"));
    EXPECT_NO_THROW((void)clocale_wrapper(".ACP"));
#else
    GTEST_SKIP() << "the CRT's locale names";
#endif
}

// setlocale takes a category's name of any length when "," starts a modifier it ignores, but
// the CRT's parser of composite names ends the process on a value of 131 characters or more.
// The wrapper sets a composite name a category at a time and keeps the name the CRT reports.
TEST(ClocaleWrapperWindows, ACompositeNameWithALongValueBuilds)
{
#if IOV2_TEST_WINDOWS
    const std::string time = "English_United States.1252," + std::string(200, 'x');
    const clocale_wrapper loc("LC_COLLATE=C;LC_CTYPE=C;LC_MONETARY=C;LC_NUMERIC=C;LC_TIME=" + time);
    EXPECT_EQ(loc.ctype_name(), "C");
    const clocale_wrapper copy(loc);
    EXPECT_EQ(read_back_of(copy), "LC_COLLATE=C;LC_CTYPE=C;LC_MONETARY=C;LC_NUMERIC=C;"
                                  "LC_TIME=English_United States.1252");
#else
    GTEST_SKIP() << "the CRT's composite locale names";
#endif
}

// A thread in per-thread mode whose locale is quc keeps it while wrappers are built and copied;
// on newer Windows the narrow name quc reports does not read back.
TEST(ClocaleWrapperWindows, ALocaleTheCrtCannotNameBackIsLeftAlone)
{
#if IOV2_TEST_WINDOWS
    std::thread t([&] {
        _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
        ASSERT_NE(std::setlocale(LC_ALL, "quc"), nullptr);
        const std::string before = thread_locale();
        {
            const clocale_wrapper other(kGerman);
            const clocale_wrapper copy(other);
            const clocale_wrapper quc("quc");
        }
        EXPECT_EQ(thread_locale(), before);
    });
    t.join();
#else
    GTEST_SKIP() << "the CRT's per-thread locale mode";
#endif
}

// The UCRT remembers, per thread, the last name it parsed and the name it read back, and takes
// either again without parsing: a wrapper kept the name read back, which another thread then
// refused (copy and clocale_user threw io_error, and so did a wrapper built from ctype_name()),
// or parsed into another locale (ZZZ_TGO: Ewe data became English). A wrapper and its copies now
// hold the locale the name gives a fresh thread, and ctype_name() builds it again anywhere.
TEST(ClocaleWrapperWindows, ALocaleReadBackUnderANameOnlyItsThreadTakesIsTheOneNamed)
{
#if IOV2_TEST_WINDOWS
    for (const char* given : kNamesReadBackOddly) {
        SCOPED_TRACE(given);
        const std::optional<std::string> data = locale_data_of(given);
        if (!data)
            continue;
        std::optional<clocale_wrapper> loc;
        try { loc.emplace(given); } catch (const io_error& e) { ADD_FAILURE() << e.what(); continue; }
        const std::string name = loc->ctype_name();
        SCOPED_TRACE(name);
        EXPECT_EQ(locale_data(*loc), *data);
        std::thread([&] {
            try {
                const clocale_wrapper copy(*loc);
                EXPECT_EQ(locale_data(copy), *data);
                const clocale_wrapper again(name);
                EXPECT_EQ(again.ctype_name(), name);
                EXPECT_EQ(again.is_utf8(), loc->is_utf8());
            } catch (const io_error& e) { ADD_FAILURE() << e.what(); }
        }).join();
    }
#else
    GTEST_SKIP() << "the CRT's locale names";
#endif
}

// A name builds the same locale whatever the thread last parsed. Right after "ZZZ_TGO" the CRT
// takes "Ewe_Togo.utf8" from its memory as Ewe; parsed afresh it is another locale, with English
// data. Built in either thread, a wrapper is the fresh one, or refused in both.
TEST(ClocaleWrapperWindows, ANameBuildsTheSameLocaleWhateverTheThreadLastParsed)
{
#if IOV2_TEST_WINDOWS
    for (const char* producer : kNamesReadBackOddly) {
        SCOPED_TRACE(producer);
        std::string read_back;
        std::thread([&] {
            _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
            if (std::setlocale(LC_ALL, producer) != nullptr)
                read_back = thread_locale();
        }).join();
        if (read_back.empty() || read_back.starts_with("LC_"))
            continue;
        SCOPED_TRACE(read_back);
        // Built in a fresh thread, and in one that has just parsed producer.
        std::optional<clocale_wrapper> fresh, primed;
        bool fresh_refused = false, primed_refused = false;
        std::thread([&] {
            try { fresh.emplace(read_back); } catch (const io_error&) { fresh_refused = true; }
        }).join();
        std::thread([&] {
            _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
            ASSERT_NE(std::setlocale(LC_ALL, producer), nullptr);
            try { primed.emplace(read_back); } catch (const io_error&) { primed_refused = true; }
        }).join();
        EXPECT_EQ(fresh_refused, primed_refused);
        if (!fresh || !primed)
            continue;
        EXPECT_EQ(locale_data(*primed), locale_data(*fresh));
        EXPECT_EQ(identity_of(*primed), identity_of(*fresh));
    }
#else
    GTEST_SKIP() << "the CRT's locale names";
#endif
}

// A thread in per-thread mode, in a locale whose name the CRT takes back only where it was just
// parsed, used to get std::bad_alloc from building any wrapper, its locale changed nonetheless.
// Building and copying wrappers now leave it alone, name and all.
TEST(ClocaleWrapperWindows, APerThreadLocaleReadBackUnderANameOnlyItsThreadTakesIsLeftAlone)
{
#if IOV2_TEST_WINDOWS
    std::vector<const char*> names(std::begin(kNamesReadBackOddly), std::end(kNamesReadBackOddly));
    names.push_back("English_SHN.850");
    for (const char* given : names) {
        SCOPED_TRACE(given);
        std::thread([&] {
            _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
            if (std::setlocale(LC_ALL, given) == nullptr)
                return;
            const std::string before = locale_data();
            const std::string name_before = thread_locale();
            try {
                {
                    const clocale_wrapper other(kGerman);
                    const clocale_wrapper copy(other);
                    const clocale_wrapper env("");
                }
                EXPECT_EQ(locale_data(), before);
                EXPECT_EQ(thread_locale(), name_before);
            } catch (const std::exception& e) { ADD_FAILURE() << e.what(); }
            EXPECT_EQ(thread_mode(), _ENABLE_PER_THREAD_LOCALE);
        }).join();
    }
#else
    GTEST_SKIP() << "the CRT's per-thread locale mode";
#endif
}

// A locale is built by _wcreate_locale, which switches no thread: the thread's locale and mode
// are as they were afterwards.
TEST(ClocaleWrapperWindows, ConstructionLeavesTheThreadLocaleAlone)
{
#if IOV2_TEST_WINDOWS
    const std::string before = thread_locale();
    const int mode = thread_mode();
    {
        const clocale_wrapper env("");
        const clocale_wrapper german(kGerman);
    }
    EXPECT_EQ(thread_locale(), before);
    EXPECT_EQ(thread_mode(), mode);
#else
    GTEST_SKIP() << "the CRT's per-thread locale mode";
#endif
}

// Apple's newlocale keeps the data it loaded last in static pointers with no lock, so threads
// building different locales at once crashed the process; clocale_create takes a lock there.
// "C" takes none, and is built alongside.
TEST(ClocaleWrapper, ThreadsBuildLocalesAtTheSameTime)
{
#if IOV2_TEST_WINDOWS
    const std::vector<std::string> names = {"en-US", "de-DE", "fr-FR", "ja-JP"};
    constexpr int rounds = 50;
#else
    const std::vector<std::string> names = {"en_US.UTF-8", "de_DE.UTF-8", "fr_FR.UTF-8", "ja_JP.UTF-8"};
    constexpr int rounds = 2000;
#endif
    std::vector<std::string> expected;
    for (const auto& name : names)
        expected.push_back(clocale_wrapper(name).ctype_name());

    std::atomic<int> wrong{0};
    std::vector<std::thread> threads;
    for (std::size_t t = 0; t < 8; ++t)
        threads.emplace_back([&, t] {
            for (int i = 0; i < rounds; ++i)
            {
                const std::size_t n = (t + static_cast<std::size_t>(i)) % names.size();
                try
                {
                    if (clocale_wrapper(names[n]).ctype_name() != expected[n]) ++wrong;
                    if (clocale_wrapper("C").ctype_name() != "C") ++wrong;
                }
                catch (const std::exception&) { ++wrong; }
            }
        });
    for (auto& t : threads) t.join();
    EXPECT_EQ(wrong, 0);
}

// One "C" locale for the library's own use, the same in every thread.
TEST(ClocaleWrapper, TheSharedCLocaleIsOneObject)
{
    const clocale_wrapper* here = &IOv2::detail::c_clocale();
    const clocale_wrapper* there = nullptr;
    std::thread([&] { there = &IOv2::detail::c_clocale(); }).join();
    EXPECT_EQ(here, there);
    EXPECT_EQ(here->ctype_name(), "C");
    EXPECT_FALSE(here->is_utf8());
}

TEST(CommonDefs, DefaultEofErrorMessage)
{
    const eof_error error;
    EXPECT_STREQ(error.what(), "end of file");
}
