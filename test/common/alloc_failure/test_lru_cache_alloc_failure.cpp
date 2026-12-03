// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

// An executable of its own, as it replaces the global operator new: after arm(n), the n-th
// allocation on this thread throws std::bad_alloc. Blocks freed with their size are filled
// first, so reading a freed node gives garbage rather than what it held. Every form but the
// aligned ones is replaced, so none is left to a sanitizer's operator new, which free() would
// not match.

#include <IOv2/common/lru_cache.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <type_traits>
#include <utility>

namespace
{
    thread_local int t_alloc_countdown = 0;   // 0: disarmed
}

// Never inlined: Valgrind swaps each of these for its own by name, and a copy inlined where it
// cannot would pair its operator new with our free(). Inlined, GCC also takes free() on what
// operator new returned for a mismatch.
#if defined(__GNUC__)
#define NOT_INLINED [[gnu::noinline]]
#else
#define NOT_INLINED
#endif

NOT_INLINED void* operator new(std::size_t size)
{
    if (t_alloc_countdown > 0 && --t_alloc_countdown == 0)
        throw std::bad_alloc();
    if (void* p = std::malloc(size == 0 ? 1 : size))
        return p;
    throw std::bad_alloc();
}

NOT_INLINED void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    try
    {
        return ::operator new(size);
    }
    catch (const std::bad_alloc&)
    {
        return nullptr;
    }
}

NOT_INLINED void* operator new[](std::size_t size) { return ::operator new(size); }

NOT_INLINED void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return ::operator new(size, std::nothrow);
}

NOT_INLINED void operator delete(void* p) noexcept
{
    std::free(p);
}

NOT_INLINED void operator delete(void* p, std::size_t size) noexcept
{
    if (p != nullptr)
        std::memset(p, 0xDD, size);
    std::free(p);
}

NOT_INLINED void operator delete(void* p, const std::nothrow_t&) noexcept
{
    ::operator delete(p);
}

NOT_INLINED void operator delete[](void* p) noexcept { ::operator delete(p); }

NOT_INLINED void operator delete[](void* p, std::size_t size) noexcept
{
    ::operator delete(p, size);
}

NOT_INLINED void operator delete[](void* p, const std::nothrow_t&) noexcept
{
    ::operator delete(p);
}

// MSVC STL's iterator debugging, under which the case below cannot run. What only the case uses
// is left out there, as cl.exe warns of functions nothing calls (C4505).
#if defined(_ITERATOR_DEBUG_LEVEL)
#define ITERATOR_DEBUGGING (_ITERATOR_DEBUG_LEVEL != 0)
#else
#define ITERATOR_DEBUGGING 0
#endif

#if !ITERATOR_DEBUGGING
namespace
{
    using cache_type = IOv2::lru_cache<int, int, 4>;

    void arm(int n) { t_alloc_countdown = n; }
    void disarm() { t_alloc_countdown = 0; }

    void fill(cache_type& cache)
    {
        cache.put(1, 10);
        cache.put(2, 20);
        cache.put(3, 30);
    }

    // Holds what fill() put, and goes on as a cache of four: two more puts evict the least
    // recently used.
    void expect_filled_and_working(cache_type& cache)
    {
        EXPECT_EQ(cache.get(1), 10);
        EXPECT_EQ(cache.get(2), 20);
        EXPECT_EQ(cache.get(3), 30);
        cache.put(4, 40);
        cache.put(5, 50);
        EXPECT_FALSE(cache.get(1).has_value());
        EXPECT_EQ(cache.get(5), 50);
    }
}
#endif

// MSVC STL's list and unordered_map allocate in their move constructors before they take the
// nodes over. Defaulted, lru_cache's moved the list, then the map: a failure in the map's left
// the source's map pointing into nodes the half-built cache had taken and freed on the way out.
// The members are now built empty and swapped with the source's, so whichever allocation fails,
// the source keeps its contents and works on. Each allocation of the move fails in turn.
TEST(LruCacheAllocFailure, AFailedMoveConstructionLeavesTheSourceIntact)
{
    // In #else, not after the skip: cl.exe would warn that the rest is unreachable (C4702).
#if ITERATOR_DEBUGGING
    GTEST_SKIP() << "MSVC STL allocates a container proxy in a noexcept constructor on the way, "
                    "and a failure there ends the process";
#else
    int failures = 0;
    bool moved = false;
    for (int n = 1; !moved && n <= 64; ++n)
    {
        SCOPED_TRACE("allocation #" + std::to_string(n) + " fails");
        cache_type src;
        fill(src);

        arm(n);
        try
        {
            cache_type dst(std::move(src));
            disarm();
            moved = true;
            expect_filled_and_working(dst);
            src.put(7, 70);   // moved-from, and usable
            EXPECT_EQ(src.get(7), 70);
        }
        catch (const std::bad_alloc&)
        {
            disarm();
            ++failures;
            expect_filled_and_working(src);
        }
    }
    ASSERT_TRUE(moved);

    // A move constructor that may throw is one that allocates, and only then did the loop test
    // anything; one that may not allocates nothing.
    EXPECT_EQ(failures > 0, !std::is_nothrow_move_constructible_v<cache_type>);
#endif
}
