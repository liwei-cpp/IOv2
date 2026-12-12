// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file fork_backend.h
 * @lang{ZH}
 * 登记 `fork()` 回调的 POSIX 后端：`pthread_atfork`，进程号取自 `getpid()`，fork 标记页在
 * Linux 上是 fork 记录里整页对齐的成员，用 `MADV_WIPEONFORK`。macOS 上 header-only 模式下，
 * 先把回调所在的映像钉住。
 * @endif
 * @lang{EN}
 * POSIX backend for registering `fork()` handlers: `pthread_atfork`, with the process id
 * from `getpid()` and, on Linux, a fork mark page from `MADV_WIPEONFORK`, a page-aligned
 * member of the fork record. On macOS in
 * header-only mode the images holding the handlers are pinned first.
 * @endif
 */

#pragma once

#include <IOv2/common/iov2_export.h>

#include <array>
#include <atomic>
#include <cstddef>

#include <pthread.h>
#include <unistd.h>

#if defined(__linux__)
#include <sys/mman.h>

#if !defined(MADV_WIPEONFORK)
#define MADV_WIPEONFORK 18 // Linux 4.14; older C libraries' headers lack the name
#endif
#endif

#if defined(__APPLE__) && !defined(IOV2_SHARED)
#include <cstdint>
#include <cstring>

#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#endif

namespace IOv2::detail
{
#if defined(__APPLE__) && !defined(IOV2_SHARED)
/**
 * @lang{ZH}
 * 钉住 `addr` 所在的映像，使它不可卸载（macOS，header-only 模式）。
 *
 * Apple 的 libpthread 只把 `pthread_atfork` 的回调追加进进程级数组，不记来自哪个映像，也没有
 * 删除的接口；dyld 却会在 `dlclose` 时真正卸载 dylib 与 bundle。登记过回调的模块一旦卸载，此后
 * 每次 `fork` 的子进程都会跳进已解除映射的地址。
 *
 * 不用 `dladdr` 与 `RTLD_NODELETE`：它们是 Darwin 扩展，定义了 `_POSIX_C_SOURCE`（IOv2 的 CMake
 * 包就这样做）而没有定义 `_DARWIN_C_SOURCE` 时看不见，头文件又改不了特性宏。这里逐个检查已载入
 * 映像的 `__TEXT` 段，找到 `addr` 所在的映像，用 POSIX 的 `dlopen` 再打开它一次、不关闭：引用计数
 * 不归零，宿主的 `dlclose` 就卸不掉它。主程序本来不会卸载，跳过；失败时什么都不做。
 *
 * arm64e 上函数指针的高位带有指针认证的签名，比较之前先剥掉，否则 `addr` 落不进任何映像，
 * 什么都钉不住。
 * @endif
 *
 * @lang{EN}
 * Pins the image holding `addr`, so that it cannot be unloaded (macOS, header-only mode).
 *
 * Apple's libpthread appends a `pthread_atfork` handler to a process-wide array, recording
 * neither the image it came from nor offering a way to remove it, while dyld does unload a
 * dylib or bundle on `dlclose`. Once a module that registered the handler is unloaded, the
 * child of every later `fork` jumps into unmapped memory.
 *
 * Neither `dladdr` nor `RTLD_NODELETE` is used: both are Darwin extensions, hidden when
 * `_POSIX_C_SOURCE` is defined (IOv2's CMake package defines it) without `_DARWIN_C_SOURCE`,
 * and a header cannot change the feature macros. Instead the `__TEXT` segment of each loaded
 * image is checked for the one holding `addr`, which is opened once more with POSIX `dlopen`
 * and never closed: its reference count never drops to zero, so the host's `dlclose` cannot
 * unload it. The main program is never unloaded and is skipped; a failure does nothing.
 *
 * On arm64e a function pointer carries a pointer-authentication signature in its high bits,
 * stripped before the comparison: with it `addr` would fall in no image and nothing be pinned.
 * @endif
 */
inline void pin_image_of(const void* addr) noexcept
{
#if defined(__arm64e__)
    addr = __builtin_ptrauth_strip(addr, 0); // 0: ptrauth_key_asia, the key of function pointers
#endif
    const auto target = reinterpret_cast<std::uintptr_t>(addr);
    for (std::uint32_t i = 0, n = ::_dyld_image_count(); i < n; ++i)
    {
        const auto* header = reinterpret_cast<const ::mach_header_64*>(::_dyld_get_image_header(i));
        if (header == nullptr || header->magic != MH_MAGIC_64)
            continue;
        const auto slide = static_cast<std::uintptr_t>(::_dyld_get_image_vmaddr_slide(i));
        const auto* cmd = reinterpret_cast<const ::load_command*>(header + 1);
        for (std::uint32_t c = 0; c < header->ncmds; ++c)
        {
            if (cmd->cmd == LC_SEGMENT_64)
            {
                const auto* seg = reinterpret_cast<const ::segment_command_64*>(cmd);
                if (std::strncmp(seg->segname, SEG_TEXT, sizeof seg->segname) == 0
                    && target - (seg->vmaddr + slide) < seg->vmsize)
                {
                    if (header->filetype == MH_EXECUTE)
                        return;
                    // RTLD_LOCAL: without it dyld makes an image the host loaded with RTLD_LOCAL
                    // global, its weak definitions then merged into later images'. It never hides
                    // a global one. A failure leaves an error pending for the program's next
                    // dlerror(); drop it.
                    const char* name = ::_dyld_get_image_name(i);
                    if (name == nullptr || ::dlopen(name, RTLD_LAZY | RTLD_LOCAL) == nullptr)
                        ::dlerror();
                    return;
                }
            }
            cmd = reinterpret_cast<const ::load_command*>(reinterpret_cast<const char*>(cmd) + cmd->cmdsize);
        }
    }
}
#endif

// Has the handlers run around every later fork(); returns pthread_atfork's result. On macOS
// in header-only mode the image holding each handler is pinned first; pin and registration
// take the same addresses, so the images pinned are the ones the registered handlers live in.
inline int register_fork_handlers(void (*prepare)(), void (*parent)(), void (*child)()) noexcept
{
#if defined(__APPLE__) && !defined(IOV2_SHARED)
    pin_image_of(reinterpret_cast<const void*>(prepare));
    pin_image_of(reinterpret_cast<const void*>(parent));
    pin_image_of(reinterpret_cast<const void*>(child));
#endif
    return ::pthread_atfork(prepare, parent, child);
}

// pid_t is int on Linux and macOS.
inline long current_process_id() noexcept
{
    return static_cast<long>(::getpid());
}

#if defined(__linux__)
// Storage for the fork mark, a member of the module's fork record: page-aligned and filling
// whole pages, a page on x86 and the largest page Linux has elsewhere (64 KiB, on arm64 and
// ppc64). Zero-initialized, it lies in .bss past the file's contents, which the loader maps
// anonymous and private, as MADV_WIPEONFORK needs; it is unmapped with the module, so a plugin
// unloaded leaves no page behind. The fork record's other members are on other pages, out of
// the wipe's reach. The mark is an object from the start, so two threads making the page at
// once construct nothing.
#if defined(__x86_64__) || defined(__i386__)
inline constexpr std::size_t fork_mark_storage_size = 4096;
#else
inline constexpr std::size_t fork_mark_storage_size = 65536;
#endif
struct alignas(fork_mark_storage_size) fork_mark_storage
{
    std::atomic<unsigned char> mark{0};
    std::array<unsigned char, fork_mark_storage_size - sizeof(std::atomic<unsigned char>)> rest{};
};
#else
struct fork_mark_storage {};   // no mark page: the process id is compared instead
#endif

// The mark in storage, its page made one the kernel fills with zeros in the child of every
// fork (Linux 4.14 and later); null where there is none: no such advice, a page larger than
// the storage, or storage that is not anonymous memory (the kernel refuses MADV_WIPEONFORK
// there). Some emulators (qemu's user mode) accept any madvise() and do nothing, so an advice
// no kernel knows has to be refused first, as BoringSSL checks it. Two threads may advise the
// same page at once, to the same end.
inline std::atomic<unsigned char>* make_fork_mark([[maybe_unused]] fork_mark_storage& storage) noexcept
{
#if defined(__linux__)
    const long page_size = ::sysconf(_SC_PAGESIZE);
    if (page_size <= 0 || static_cast<std::size_t>(page_size) > sizeof storage)
        return nullptr;
    void* page = &storage;
    const auto size = static_cast<std::size_t>(page_size);
    if (::madvise(page, size, -1) == 0 || ::madvise(page, size, MADV_WIPEONFORK) != 0)
        return nullptr;
    return &storage.mark;
#else
    return nullptr;
#endif
}
}
