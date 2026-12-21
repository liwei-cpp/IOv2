// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

// The Windows clocale backend under allocations failing inside the UCRT (crt_heap_injection.h).
// It tells such a failure by errno, which the UCRT sets to ENOMEM on every one (clocale_crt_set):
// the first two cases check that the UCRT does so, and does so only then; the others fail one or
// two allocations at every point an operation reaches and check what it promises:
//  - construction, copying and resolving the native name leave the calling thread as it was,
//    name and all, and a wrapper they give copies and switches in another thread;
//  - a guard that does not throw has the thread in the wrapper's locale, and one that does has it
//    put back;
//  - an operation that does not throw gives what it gives with no failure, and one that does
//    throws std::bad_alloc, never io_error: unarmed, every one of them succeeds;
//  - once the injection is over, the thread switches as before.
// Each run is on a fresh thread, so no per-thread answer one run kept is there in the next.

#include "crt_heap_injection.h"

#include <support/platform_macros.h>

#include <IOv2/common/clocale_wrapper.h>

#include <gtest/gtest.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <memory>
#include <new>
#include <ostream>
#include <string>
#include <thread>
#include <vector>

// MSVC STL's iterator debugging, under which the library's operations cannot be run here: a
// noexcept constructor of std::string allocates a container proxy, and a failure there ends the
// process. What only those cases use is left out there, as cl.exe warns of functions nothing
// calls (C4505).
#if defined(_ITERATOR_DEBUG_LEVEL)
#define ITERATOR_DEBUGGING (_ITERATOR_DEBUG_LEVEL != 0)
#else
#define ITERATOR_DEBUGGING 0
#endif

#define SWEEPS_RUN (IOV2_TEST_WINDOWS && !ITERATOR_DEBUGGING)

namespace
{
    enum class op : int
    {
        construct,
        copy,
        guard,
        native_name,
    };

    struct sweep_case
    {
        const char* target;
        bool        per_thread;   // the calling thread in per-thread mode, on kOwn
        op          what;
    };

    std::string case_name(const testing::TestParamInfo<sweep_case>& info)
    {
        static const char* const ops[] = {"Construct", "Copy", "Guard", "NativeName"};
        std::string name = ops[static_cast<int>(info.param.what)];
        name += info.param.per_thread ? "PerThread" : "Global";
        const std::string target = info.param.target;
        name += target == "en-US" ? "Bcp47" : target == "C" ? "C" : "CrtName";
        return name;
    }

    // How googletest prints a case. Without it, it dumps the object's bytes, padding included,
    // which valgrind reports as uninitialised.
    void PrintTo(const sweep_case& c, std::ostream* os)
    {
        *os << c.target << ' ' << case_name(testing::TestParamInfo<sweep_case>(c, 0));
    }

    class ClocaleCrtAllocFailure : public testing::TestWithParam<sweep_case>
    {
    };

    class ClocaleCrtAllocFailureHelper : public testing::TestWithParam<sweep_case>
    {
    };

    class ClocaleCrtAllocFailureNoThread : public testing::TestWithParam<sweep_case>
    {
    };
}

#if IOV2_TEST_WINDOWS
namespace
{
    using namespace IOv2;
    namespace heap = iov2_test::crt_heap;

    // vcruntime allocates a thread's exception-handling data at its first throw and ends the
    // process if it cannot: done before any injection, as a thread that has run a while has it.
    void warm_up()
    {
        try
        {
            throw 0;
        }
        catch (int)
        {
        }
    }

    // Runs f on a fresh, warmed-up thread.
    template <class F>
    void on_fresh_thread(F f)
    {
        std::thread([&] {
            warm_up();
            f();
        }).join();
    }

    // Whether a failure injected here reaches the UCRT's allocator: not under ASan, whose
    // allocator does not take the UCRT's road to the heap.
    bool injection_reaches_the_ucrt()
    {
        heap::install();
        bool reaches = false;
        on_fresh_thread([&] {
            errno = 0;
            heap::arm(heap::counted::target_thread, 1);
            void* volatile p = std::malloc(64);
            heap::disarm();
            reaches = p == nullptr && errno == ENOMEM;
            std::free(p);
        });
        return reaches;
    }

#define REQUIRE_INJECTION()                                                                         \
    do                                                                                              \
    {                                                                                               \
        if (!injection_reaches_the_ucrt())                                                          \
            GTEST_SKIP() << "the allocator is not the UCRT's (ASan?)";                              \
    } while (0)
}
#endif

#if SWEEPS_RUN
namespace
{
    // The widest gap between the two failing allocations, from IOV2_TEST_CRT_ALLOC_WIDTH.
    long width()
    {
        char* value = nullptr;
        std::size_t size = 0;
        long w = 30;
        if (_dupenv_s(&value, &size, "IOV2_TEST_CRT_ALLOC_WIDTH") == 0 && value != nullptr)
            w = std::atol(value);
        std::free(value);
        return w;
    }

    const wchar_t* const kOwn = L"Japanese_Japan.932";   // a per-thread thread's own locale

    // What one run found: how many allocations failed, and what broke a promise ("" for none).
    struct outcome
    {
        long        failures = 0;
        std::string broken;
    };

    // Whether a copy of w switches another thread.
    std::string usable_elsewhere(const clocale_wrapper& w)
    {
        std::string res;
        std::thread([&] {
            try
            {
                clocale_wrapper copy(w);
                clocale_user guard(copy);
            }
            catch (const std::exception& e)
            {
                res = e.what();
            }
        }).join();
        return res;
    }

    // One run of c, where the calling thread's (who: target_thread) or the library's own threads'
    // (who: other_threads) first-th and second-th allocations fail. seed: the thread has asked
    // about w before, as one that has run a while has.
    outcome run(const sweep_case& c, const clocale_wrapper& w, const std::string& native, heap::counted who,
                long first, long second, bool seed)
    {
        outcome o;
        on_fresh_thread([&] {
            if (c.per_thread)
            {
                _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
                _wsetlocale(LC_ALL, kOwn);
            }
            if (seed)
            {
                clocale_user guard(w);
            }
            const std::wstring before = _wsetlocale(LC_ALL, nullptr);
            const auto id_before = detail::clocale_identify();
            std::unique_ptr<clocale_wrapper> made;
            std::string name;
            bool threw = false, guard_in = true;
            std::string thrown;

            heap::arm(who, first, second);
            try
            {
                switch (c.what)
                {
                case op::construct:
                    made = std::make_unique<clocale_wrapper>(c.target);
                    break;
                case op::copy:
                    made = std::make_unique<clocale_wrapper>(w);
                    break;
                case op::guard:
                {
                    clocale_user guard(w);
                    guard_in = detail::clocale_is(w.handle()->id, LC_ALL);
                    break;
                }
                case op::native_name:
                    name = detail::clocale_native_name(LC_ALL);
                    break;
                }
            }
            catch (const std::bad_alloc&)
            {
                threw = true;
            }
            catch (const std::exception& e)
            {
                threw = true;
                thrown = e.what();
            }
            heap::disarm();
            o.failures = heap::failures();

            // Not checked: a thread put back after a throw, or by a guard's destructor, as one
            // more failure while putting it back may leave it on a locale switched in part
            // (clocale_user's notes).
            const bool as_before = _wsetlocale(LC_ALL, nullptr) == before && detail::clocale_identify() == id_before;
            if (!thrown.empty())
                o.broken += " threw(" + thrown + ")";
            if (!threw && c.per_thread && c.what != op::guard && !as_before)
                o.broken += " thread-changed";
            if (!threw && c.what == op::guard && !guard_in)
                o.broken += " guard-outside";
            if (!threw && c.what == op::native_name && !native.empty() && name != native)
                o.broken += " native=" + name;
            if (made)
            {
                const std::string e = usable_elsewhere(*made);
                if (!e.empty())
                    o.broken += " unusable(" + e + ")";
            }
            if (as_before)
            {
                try
                {
                    clocale_wrapper copy(w);
                    clocale_user guard(copy);
                }
                catch (const std::exception& e)
                {
                    o.broken += std::string(" stuck(") + e.what() + ")";
                }
            }
        });
        return o;
    }
}
#endif

// The calling thread's allocations: every one alone, then every second one up to width()
// after it.
TEST_P(ClocaleCrtAllocFailure, OneOrTwoAllocationsOfTheCallingThreadFail)
{
#if SWEEPS_RUN
    REQUIRE_INJECTION();
    const sweep_case c = GetParam();
    const clocale_wrapper w(c.target);
    std::string native;
    on_fresh_thread([&] {
        if (c.per_thread)
        {
            _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
            _wsetlocale(LC_ALL, kOwn);
        }
        native = detail::clocale_native_name(LC_ALL);
    });
    const long w_max = width();
    long points = 0, runs = 0;
    for (long first = 1;; ++first)
    {
        const outcome alone = run(c, w, native, heap::counted::target_thread, first, 0, true);
        ++runs;
        if (alone.failures == 0)
            break;
        ++points;
        EXPECT_EQ(alone.broken, "") << "allocation " << first << " failing";
        for (long second = first + 1; second <= first + w_max; ++second)
        {
            const outcome both = run(c, w, native, heap::counted::target_thread, first, second, true);
            ++runs;
            if (both.failures < 2)
                break;
            EXPECT_EQ(both.broken, "") << "allocations " << first << " and " << second << " failing";
        }
    }
    // A copy shares the locale: what it may allocate is the wrapper's own copy of the name.
    if (c.what != op::copy)
        EXPECT_GT(points, 0) << "no allocation reached";
    std::printf("[          ] %ld allocations, %ld runs\n", points, runs);
#elif IOV2_TEST_WINDOWS
    GTEST_SKIP() << "MSVC STL's iterator debugging: a noexcept constructor allocates on the way, "
                    "and a failure there ends the process";
#else
    GTEST_SKIP() << "the UCRT";
#endif
}

INSTANTIATE_TEST_SUITE_P(, ClocaleCrtAllocFailure,
                         testing::Values(sweep_case{"en-US", false, op::construct},
                                         sweep_case{"en-US", false, op::copy},
                                         sweep_case{"en-US", false, op::guard},
                                         sweep_case{"en-US", false, op::native_name},
                                         sweep_case{"en-US", true, op::construct},
                                         sweep_case{"en-US", true, op::copy},
                                         sweep_case{"en-US", true, op::guard},
                                         sweep_case{"en-US", true, op::native_name},
                                         sweep_case{"English_United States.1252", false, op::construct},
                                         sweep_case{"English_United States.1252", false, op::copy},
                                         sweep_case{"English_United States.1252", false, op::guard},
                                         sweep_case{"English_United States.1252", true, op::construct},
                                         sweep_case{"English_United States.1252", true, op::copy},
                                         sweep_case{"English_United States.1252", true, op::guard},
                                         // "C" is built without the CRT's parser (clocale_create_c).
                                         sweep_case{"C", false, op::construct},
                                         sweep_case{"C", false, op::copy},
                                         sweep_case{"C", false, op::guard},
                                         sweep_case{"C", true, op::construct},
                                         sweep_case{"C", true, op::copy},
                                         sweep_case{"C", true, op::guard}),
                         case_name);

// Construction, copying and resolving the native name start no thread, whatever mode the calling
// thread is in: nothing is allocated on another thread while they run (a thread the library
// started would allocate its CRT data), and the first such allocation failing changes nothing.
// So they can be done under the loader lock.
TEST_P(ClocaleCrtAllocFailureNoThread, TheLibraryStartsNoThread)
{
#if SWEEPS_RUN
    REQUIRE_INJECTION();
    const sweep_case c = GetParam();
    const clocale_wrapper w(c.target);
    const outcome o = run(c, w, "", heap::counted::other_threads, 1, 0, false);
    EXPECT_EQ(o.failures, 0) << "an allocation on another thread";
    EXPECT_EQ(o.broken, "");
#elif IOV2_TEST_WINDOWS
    GTEST_SKIP() << "MSVC STL's iterator debugging: a noexcept constructor allocates on the way, "
                    "and a failure there ends the process";
#else
    GTEST_SKIP() << "the UCRT";
#endif
}

INSTANTIATE_TEST_SUITE_P(, ClocaleCrtAllocFailureNoThread,
                         testing::Values(sweep_case{"en-US", false, op::construct},
                                         sweep_case{"en-US", false, op::copy},
                                         sweep_case{"en-US", false, op::native_name},
                                         sweep_case{"en-US", true, op::construct},
                                         sweep_case{"en-US", true, op::copy},
                                         sweep_case{"en-US", true, op::native_name},
                                         sweep_case{"English_United States.1252", true, op::construct},
                                         sweep_case{"English_United States.1252", true, op::copy}),
                         case_name);

// The threads the library starts for a guard on a calling thread in per-thread mode (to ask
// whether it can be put back): every allocation of theirs alone, a process each. The CRT
// ends the process when a new thread's own data or its first exception's cannot be allocated;
// such a run is counted and let be, a broken promise exits with 1.
TEST_P(ClocaleCrtAllocFailureHelper, OneAllocationOfTheLibrarysThreadsFails)
{
#if SWEEPS_RUN
    REQUIRE_INJECTION();
    const sweep_case c = GetParam();
    const clocale_wrapper w(c.target);
    // The exit code of the latest run, set by the predicate in this process only: a death test's
    // child runs this function again up to its own EXPECT_EXIT, past those before it.
    static int last = -1;
    constexpr int reached = 2, broken = 1, none_failed = 0;
    long points = 0, ended = 0;
    for (long n = 1; n < 1000; ++n)
    {
        last = -1;
        EXPECT_EXIT(
            {
                const outcome o = run(c, w, "", heap::counted::other_threads, n, 0, false);
                if (!o.broken.empty())
                    std::fprintf(stderr, "allocation %ld failing:%s\n", n, o.broken.c_str());
                std::fflush(stderr);
                std::_Exit(!o.broken.empty() ? broken : o.failures == 0 ? none_failed : reached);
            },
            [](int code) {
                last = code;
                return code != broken;
            },
            "");
        if (last == none_failed)
            break;
        if (last == reached)
            ++points;
        else if (last != broken)
            ++ended;
    }
    EXPECT_GT(points, 0) << "no allocation reached";
    std::printf("[          ] %ld allocations, %ld ended by the CRT\n", points, ended);
#elif IOV2_TEST_WINDOWS
    GTEST_SKIP() << "MSVC STL's iterator debugging: a noexcept constructor allocates on the way, "
                    "and a failure there ends the process";
#else
    GTEST_SKIP() << "the UCRT";
#endif
}

INSTANTIATE_TEST_SUITE_P(, ClocaleCrtAllocFailureHelper,
                         testing::Values(sweep_case{"en-US", true, op::guard},
                                         sweep_case{"English_United States.1252", true, op::guard}),
                         case_name);

// What the backend goes by: the UCRT sets errno to ENOMEM when an allocation fails, whatever
// _wsetlocale then returns.
TEST(UcrtErrno, AnAllocationFailingInsideSetlocaleSetsEnomem)
{
#if IOV2_TEST_WINDOWS
    REQUIRE_INJECTION();
    for (const wchar_t* name : {L"en-US", L"English_United States.1252", L"Japanese_Japan.932", L".utf8", L"",
                                L"LC_COLLATE=de-DE;LC_CTYPE=en-US;LC_MONETARY=C;LC_NUMERIC=ja-JP;LC_TIME=fr-FR"})
    {
        long points = 0;
        for (long n = 1;; ++n)
        {
            long failures = 0;
            int error = 0;
            on_fresh_thread([&] {
                _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
                errno = 0;
                heap::arm(heap::counted::target_thread, n);
                _wsetlocale(LC_ALL, name);
                heap::disarm();
                error = errno;
                failures = heap::failures();
            });
            if (failures == 0)
                break;
            ++points;
            EXPECT_EQ(error, ENOMEM) << "allocation " << n << " failing, name \"" << testing::PrintToString(std::wstring(name))
                                     << "\"";
        }
        EXPECT_GT(points, 0);
    }
#else
    GTEST_SKIP() << "the UCRT";
#endif
}

#if IOV2_TEST_WINDOWS
namespace
{
    BOOL CALLBACK add_locale(LPWSTR name, DWORD, LPARAM names)
    {
        reinterpret_cast<std::vector<std::wstring>*>(names)->emplace_back(name);
        return TRUE;
    }
}
#endif

// And only then: no name the system has, refused or not, sets ENOMEM with nothing failing.
TEST(UcrtErrno, NoLocaleNameSetsEnomemOtherwise)
{
#if IOV2_TEST_WINDOWS
    std::vector<std::wstring> names;
    EnumSystemLocalesEx(add_locale, LOCALE_ALL, reinterpret_cast<LPARAM>(&names), nullptr);
    ASSERT_FALSE(names.empty());
    std::thread([&] {
        _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
        for (const std::wstring& base : names)
            for (const wchar_t* suffix : {L"", L".utf8", L".1252", L".932"})
            {
                const std::wstring name = base + suffix;
                errno = 0;
                _wsetlocale(LC_ALL, name.c_str());
                EXPECT_NE(errno, ENOMEM) << testing::PrintToString(name);
                _wsetlocale(LC_ALL, L"C");
            }
    }).join();
#else
    GTEST_SKIP() << "the UCRT";
#endif
}
