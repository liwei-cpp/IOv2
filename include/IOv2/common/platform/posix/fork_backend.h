// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file fork_backend.h
 * @lang{ZH}
 * 登记 `fork()` 回调的 POSIX 后端：`pthread_atfork`，进程号取自 `getpid()`，fork 标记页在
 * Linux 上是 fork 记录里整页对齐的成员，用 `MADV_WIPEONFORK`。macOS 与 glibc 上，header-only
 * 模式的模块与 libiov2 自己登记前，先把回调所在的模块钉住。
 * @endif
 * @lang{EN}
 * POSIX backend for registering `fork()` handlers: `pthread_atfork`, with the process id
 * from `getpid()` and, on Linux, a fork mark page from `MADV_WIPEONFORK`, a page-aligned
 * member of the fork record. On macOS and glibc a module in header-only mode, and libiov2
 * itself, pins the modules holding the handlers before registering them.
 * @endif
 */

#pragma once

#include <IOv2/common/iov2_export.h>

#include <atomic>

#include <pthread.h>
#include <sched.h>
#include <unistd.h>

#if defined(__linux__)
#include <array>
#include <cstddef>

#include <sys/mman.h>

#if !defined(MADV_WIPEONFORK)
#define MADV_WIPEONFORK 18 // Linux 4.14; older C libraries' headers lack the name
#endif
#endif

#if defined(__GLIBC__)
#include <dlfcn.h>
#include <link.h>
#endif

#if defined(__APPLE__) && (!defined(IOV2_SHARED) || defined(IOV2_EXPORTS))
#include <cstdint>
#include <cstring>

#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#endif

namespace IOv2::detail
{
#if defined(__APPLE__) && (!defined(IOV2_SHARED) || defined(IOV2_EXPORTS))
/**
 * @lang{ZH}
 * 钉住 `addr` 所在的映像，使它不可卸载（macOS，header-only 模式，以及 libiov2 自己）。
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
 * Pins the image holding `addr`, so that it cannot be unloaded (macOS, header-only mode, and
 * libiov2 itself).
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

#if defined(__GLIBC__)
/**
 * @lang{ZH}
 * 钉住 `addr` 所在的模块，使它不可卸载（glibc）。两种模式共用这一份：header-only 模式下由
 * 下面的 `register_fork_handlers` 调用；共享库模式下只在库里调用，由 `register_fork_handlers`
 * 钉住库自己，由 `pin_module_of`（`src/iov2_objects.cpp`）钉住消费者模块，后者的头文件里虽有
 * 它却不调用，用不到 libdl。
 *
 * 登记回调的模块为什么要钉：glibc 卸载模块时注销它登记的回调，却不等待正在进行的
 * `fork`：`fork` 在调用每个回调之前释放登记表的锁，`dlclose` 注销回调时不等它。另一线程的
 * `fork` 已取到本模块的回调、尚未执行完时模块解除映射，那次 `fork` 就执行到已解除映射的代码，
 * 宿主进程崩溃，崩在与模块无关的线程里。钉住后模块永不卸载，回调一直有效。这是 glibc 2.36 起，
 * 以及带 BZ #24595 回补的 2.34、2.35 稳定分支的行为（发行版不一定带，Ubuntu 22.04 的 2.35 没带）；
 * 实测 2.31、Ubuntu 的 2.35 上 `dlclose` 与 `fork` 互相等待，不会崩，钉住在那里不必要，但无害。
 *
 * 做法：`dladdr1` 取模块的 `link_map`，按其中的名字以 `RTLD_NOLOAD | RTLD_NODELETE` 再打开一次。
 * 不用 `dladdr` 给的名字：主程序的那个取自 `argv[0]`，由 exec 的调用方决定，按它 `dlopen` 会去
 * 查找、打开那个路径（FIFO 会在 main 之前阻塞）；`link_map` 里是加载器匹配用的名字，主程序的
 * 为空，它本来不会卸载，跳过。失败时什么都不做。
 *
 * `dladdr1` 与这两个标志是 GNU 扩展；g++ 与 clang++ 编译 C++ 时预定义 `_GNU_SOURCE`，用户另
 * 定义 `_POSIX_C_SOURCE` 也看得见。glibc 2.34 以前它们在 libdl 里，IOv2 的 CMake 包与 `iov2.pc`
 * 在 header-only 模式下带上 `-ldl`。musl 从不卸载模块，不需要钉住。
 *
 * 静态链接（`-static`）时 glibc 的链接器会告警 `Using 'dlopen' in statically linked
 * applications requires at runtime the shared libraries...`，加 `-Wl,--fatal-warnings` 即链接失败。
 * 告警可以忽略：静态程序只有主程序一个模块，名字为空，上面就返回了，运行时从不调用 `dlopen`。
 * @endif
 *
 * @lang{EN}
 * Pins the module holding `addr`, so that it cannot be unloaded (glibc). Both modes share this
 * one: in header-only mode `register_fork_handlers` below calls it; in shared mode only the
 * library does, `register_fork_handlers` to pin the library itself and `pin_module_of`
 * (`src/iov2_objects.cpp`) to pin a consumer module, whose headers have it without calling it,
 * and need no libdl.
 *
 * Why a module that registers handlers is pinned: glibc drops a module's handlers as it unloads the module, but
 * does not wait for a `fork` under way: `fork` releases the handler table's lock before it
 * calls each handler, and `dlclose` does not wait for it as it drops them. Should the module
 * be unmapped while another thread's `fork` has taken one of its handlers and not finished it,
 * that `fork` runs unmapped code, and the host crashes, in a thread with nothing to do with the
 * module. Pinned, the module is never unloaded, and its handlers stay valid. That is glibc's
 * behaviour from 2.36 on, and on the 2.34 and 2.35 stable branches with the backport for
 * BZ #24595 (which distributions need not carry; Ubuntu 22.04's 2.35 does not); on 2.31 and
 * Ubuntu's 2.35, as tested, `dlclose` and `fork` wait for each other and nothing crashes: the
 * pin is needless there, though harmless.
 *
 * How: `dladdr1` gives the module's `link_map`, and the module is opened once more by the name
 * there, with `RTLD_NOLOAD | RTLD_NODELETE`. Not by the name `dladdr` gives: the main
 * program's is `argv[0]`, which the caller of exec chose, and a `dlopen` of it would search
 * for, open and read that path (a FIFO blocks before main). The `link_map` has the name the
 * loader matches; the main program's is empty, and it is never unloaded anyway, so it is
 * skipped. A failure does nothing.
 *
 * `dladdr1` and both flags are GNU extensions; g++ and clang++ predefine `_GNU_SOURCE` for
 * C++, so they are seen even where the user defines `_POSIX_C_SOURCE`. Before glibc 2.34 they
 * are in libdl, which IOv2's CMake package and `iov2.pc` add in header-only mode. musl never
 * unloads a module, and needs no pin.
 *
 * Linked with `-static`, a program draws glibc's linker warning `Using 'dlopen' in statically
 * linked applications requires at runtime the shared libraries...`, and fails to link with
 * `-Wl,--fatal-warnings`. The warning can be ignored: a static program has the main program as
 * its only module, whose name is empty, so the function returns above and never calls `dlopen`.
 * @endif
 */
inline void pin_image_of(const void* addr) noexcept
{
    ::Dl_info info;
    void* found = nullptr;
    if (::dladdr1(addr, &info, &found, RTLD_DL_LINKMAP) == 0 || found == nullptr)
        return;
    const auto* map = static_cast<const ::link_map*>(found);
    if (map->l_name == nullptr || map->l_name[0] == '\0')
        return;
    // A failure leaves an error pending for the program's next dlerror(); drop it.
    if (::dlopen(map->l_name, RTLD_LAZY | RTLD_NOLOAD | RTLD_NODELETE) == nullptr)
        ::dlerror();
}
#endif

// Has the handlers run around every later fork(); returns pthread_atfork's result. On macOS
// and glibc the module holding each handler is pinned first, in header-only mode and in libiov2
// itself (IOV2_EXPORTS), which a plugin that includes no header reaching iov2_export.h, and so
// is not pinned, would otherwise take with it as it is unloaded; a consumer of libiov2 that gets
// here has been pinned by iov2_export.h. Pin and registration take the same addresses, so the
// modules pinned are the ones the registered handlers live in. Pinned before registering, a
// module never has a handler registered while it can still be unloaded.
inline int register_fork_handlers(void (*prepare)(), void (*parent)(), void (*child)()) noexcept
{
#if (defined(__APPLE__) || defined(__GLIBC__)) && (!defined(IOV2_SHARED) || defined(IOV2_EXPORTS))
    // A function pointer becomes an object pointer only through reinterpret_cast.
    // NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast)
    pin_image_of(reinterpret_cast<const void*>(prepare));
    pin_image_of(reinterpret_cast<const void*>(parent));
    pin_image_of(reinterpret_cast<const void*>(child));
    // NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)
#endif
    return ::pthread_atfork(prepare, parent, child);
}

// pid_t is int on Linux and macOS.
inline long current_process_id() noexcept
{
    return static_cast<long>(::getpid());
}

// Gives up the processor, for a thread spinning on the fork record's rebuild lock. Here and not
// std::this_thread::yield, which would bring <thread> into every user of copyable_mutex.h.
inline void fork_yield() noexcept
{
    ::sched_yield();
}

#if defined(__linux__)
// Storage for the fork mark, a member of the module's fork record: page-aligned and filling
// whole pages, a page on x86 and the largest page Linux has elsewhere (64 KiB, on arm64 and
// ppc64). Zero-initialized, it lies in .bss past the file's contents, which the loader maps
// anonymous and private, as MADV_WIPEONFORK needs; it belongs to the module, which takes no
// process-wide page for it. The fork record's other members are on other pages, out of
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
