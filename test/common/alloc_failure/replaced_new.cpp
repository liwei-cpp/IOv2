// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

// This suite is an executable of its own, as it replaces the global operator new (see
// replaced_new.h). Blocks freed with their size are filled first, so reading a freed node gives
// garbage rather than what it held. Every form but the aligned ones is replaced, so none is left
// to a sanitizer's operator new, which free() would not match.

#include "replaced_new.h"

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <new>

namespace
{
    thread_local int t_alloc_countdown = 0;   // 0: disarmed
    thread_local long t_alloc_count = 0;
}

namespace iov2_test::alloc
{
    void arm(int n) { t_alloc_countdown = n; }
    void disarm() { t_alloc_countdown = 0; }
    long count() { return t_alloc_count; }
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
    ++t_alloc_count;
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
