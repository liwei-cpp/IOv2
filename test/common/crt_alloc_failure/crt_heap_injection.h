// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

// Allocation failures injected under the UCRT, on Windows: the import table entries for HeapAlloc
// and HeapReAlloc of the module holding the UCRT (the executable under /MT, ucrtbase.dll under /MD,
// ucrtbased.dll under /MDd) are pointed here. The UCRT's own allocator keeps running and only sees
// the heap say no, so it sets errno as it does on a real failure; replacing malloc or
// _malloc_base would skip that. Its own suite: the redirection is process-wide and stays.

#pragma once

#include <support/platform_macros.h>

#if IOV2_TEST_WINDOWS

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <cstring>

namespace iov2_test::crt_heap
{
    // Whose allocations are counted while armed.
    enum class counted : int
    {
        target_thread,   // the target thread's, on one counter: the first-th and second-th fail
        other_threads,   // every other thread's, each on a counter of its own: its first-th fails
    };

    namespace detail
    {
        inline std::atomic<long> first{0};    // 0: disarmed
        inline std::atomic<long> second{0};   // 0: none
        inline std::atomic<int> who{0};
        inline std::atomic<DWORD> target{0};
        inline std::atomic<long> target_count{0};
        inline std::atomic<long> failures{0};
        inline thread_local long own_count = 0;   // an other thread's (plain TLS: no allocation)

        using alloc_fn = LPVOID(WINAPI*)(HANDLE, DWORD, SIZE_T);
        using realloc_fn = LPVOID(WINAPI*)(HANDLE, DWORD, LPVOID, SIZE_T);
        inline alloc_fn real_alloc = nullptr;
        inline realloc_fn real_realloc = nullptr;

        inline bool fail_now()
        {
            const long at = first.load(std::memory_order_relaxed);
            if (at == 0)
                return false;
            const bool on_target = GetCurrentThreadId() == target.load(std::memory_order_relaxed);
            long n = 0;
            if (static_cast<counted>(who.load(std::memory_order_relaxed)) == counted::target_thread)
            {
                if (!on_target)
                    return false;
                n = target_count.fetch_add(1) + 1;
                if (n != at && n != second.load(std::memory_order_relaxed))
                    return false;
            }
            else
            {
                if (on_target)
                    return false;
                n = ++own_count;
                if (n != at)
                    return false;
            }
            failures.fetch_add(1);
            return true;
        }

        inline LPVOID WINAPI hooked_alloc(HANDLE heap, DWORD flags, SIZE_T size)
        {
            return fail_now() ? nullptr : real_alloc(heap, flags, size);
        }

        inline LPVOID WINAPI hooked_realloc(HANDLE heap, DWORD flags, LPVOID block, SIZE_T size)
        {
            return fail_now() ? nullptr : real_realloc(heap, flags, block, size);
        }

        // Points module's import of fn at replacement; the first original found is kept.
        inline int redirect(HMODULE module, const char* fn, void* replacement, void** original)
        {
            auto* const base = reinterpret_cast<BYTE*>(module);
            const auto* const dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
            const auto* const nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
            const IMAGE_DATA_DIRECTORY imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
            if (imports.VirtualAddress == 0)
                return 0;
            int found = 0;
            for (auto* d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + imports.VirtualAddress); d->Name != 0; ++d)
            {
                const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA*>(
                    base + (d->OriginalFirstThunk != 0 ? d->OriginalFirstThunk : d->FirstThunk));
                auto* slots = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->FirstThunk);
                for (; names->u1.AddressOfData != 0; ++names, ++slots)
                {
                    if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))
                        continue;
                    const auto* by_name = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
                    if (std::strcmp(reinterpret_cast<const char*>(by_name->Name), fn) != 0)
                        continue;
                    DWORD protection = 0;
                    if (!VirtualProtect(&slots->u1.Function, sizeof(slots->u1.Function), PAGE_READWRITE, &protection))
                        continue;
                    if (*original == nullptr)
                        *original = reinterpret_cast<void*>(slots->u1.Function);
                    slots->u1.Function = reinterpret_cast<ULONG_PTR>(replacement);
                    VirtualProtect(&slots->u1.Function, sizeof(slots->u1.Function), protection, &protection);
                    ++found;
                }
            }
            return found;
        }

        inline int redirect_heap(HMODULE module)
        {
            if (module == nullptr)
                return 0;
            return redirect(module, "HeapAlloc", reinterpret_cast<void*>(&hooked_alloc), reinterpret_cast<void**>(&real_alloc))
                 + redirect(module, "HeapReAlloc", reinterpret_cast<void*>(&hooked_realloc),
                            reinterpret_cast<void**>(&real_realloc));
        }
    }

    // Redirects the heap imports of the executable and of whichever UCRT DLL is loaded, once.
    // Whether the allocator under test now fails on demand is for the caller to check: an
    // allocator that is not the UCRT's (ASan's) never comes here.
    inline void install()
    {
        static const int found = detail::redirect_heap(GetModuleHandleW(nullptr))
                               + detail::redirect_heap(GetModuleHandleW(L"ucrtbase.dll"))
                               + detail::redirect_heap(GetModuleHandleW(L"ucrtbased.dll"));
        (void)found;
    }

    // Arms the injection for the allocations of the calling thread (counted::target_thread) or of
    // every other thread (counted::other_threads). second: 0 for none.
    inline void arm(counted who, long first, long second = 0)
    {
        detail::target = GetCurrentThreadId();
        detail::target_count = 0;
        detail::failures = 0;
        detail::who = static_cast<int>(who);
        detail::second = second;
        detail::first = first;
    }

    inline void disarm() noexcept { detail::first = 0; }

    // How many allocations failed since arm().
    inline long failures() noexcept { return detail::failures.load(); }
}

#endif
