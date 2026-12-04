// Allocation-failure injection for the static UCRT (/MT). _malloc_base, _calloc_base and
// _realloc_base are each their own member of libucrt.lib, so these definitions replace them for
// the whole program: the CRT's internal allocations (_malloc_crt / _calloc_crt) and operator new
// (through malloc) alike. Once armed, the k-th allocation fails; the caller's return address is
// kept for symbolizing.
#pragma once
#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

extern "C" HANDLE __acrt_heap;   // what the library's _free_base frees into

inline volatile long g_armed = 0, g_count = 0, g_fail_at = 0, g_failed = 0;
inline void* volatile g_fail_ret = nullptr;

#pragma optimize("", off)
__declspec(noinline) inline bool hook_should_fail(void* ret)
{
    if (!g_armed)
        return false;
    const long c = g_count + 1;
    g_count = c;
    if (c == g_fail_at)
    {
        g_failed = 1;
        g_fail_ret = ret;
        return true;
    }
    return false;
}
#pragma optimize("", on)

extern "C" __declspec(noinline) void* __cdecl _malloc_base(size_t n)
{
    if (hook_should_fail(_ReturnAddress()))
    {
        errno = ENOMEM;
        return nullptr;
    }
    return HeapAlloc(__acrt_heap, 0, n ? n : 1);
}

extern "C" __declspec(noinline) void* __cdecl _calloc_base(size_t c, size_t s)
{
    if (s && c > SIZE_MAX / s)
    {
        errno = ENOMEM;
        return nullptr;
    }
    if (hook_should_fail(_ReturnAddress()))
    {
        errno = ENOMEM;
        return nullptr;
    }
    const size_t n = c * s;
    return HeapAlloc(__acrt_heap, HEAP_ZERO_MEMORY, n ? n : 1);
}

extern "C" __declspec(noinline) void* __cdecl _realloc_base(void* p, size_t n)
{
    if (!p)
        return _malloc_base(n);
    if (n == 0)
    {
        _free_base(p);
        return nullptr;
    }
    if (hook_should_fail(_ReturnAddress()))
    {
        errno = ENOMEM;
        return nullptr;
    }
    return HeapReAlloc(__acrt_heap, 0, p, n);
}

inline void hook_arm(long k)
{
    g_count = 0;
    g_failed = 0;
    g_fail_ret = nullptr;
    g_fail_at = k;
    g_armed = 1;
}
inline long hook_disarm()
{
    g_armed = 0;
    return g_count;
}

// Offset of an address from the image base, for llvm-symbolizer at 0x140000000 + offset.
inline unsigned long long hook_rva(const void* p)
{
    return reinterpret_cast<unsigned long long>(p)
         - reinterpret_cast<unsigned long long>(GetModuleHandleW(nullptr));
}

inline LONG WINAPI hook_crash_filter(EXCEPTION_POINTERS* ep)
{
    std::printf("CRASH code=0x%08lX at rva=0x%llX (failed alloc #%ld from rva=0x%llX)\n",
                ep->ExceptionRecord->ExceptionCode, hook_rva(ep->ExceptionRecord->ExceptionAddress),
                g_fail_at, g_fail_ret ? hook_rva(g_fail_ret) : 0ULL);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 3);
    return EXCEPTION_EXECUTE_HANDLER;
}

inline void hook_install_crash_reporting()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    SetUnhandledExceptionFilter(hook_crash_filter);
}
