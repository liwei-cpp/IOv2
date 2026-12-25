// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file fork_backend.h
 * @lang{ZH}
 * 登记 `fork()` 回调的平台后端选择入口。各后端在 `IOv2::detail` 中提供同名的四个函数与一个类型：
 * - `register_fork_handlers(prepare, parent, child)`：三个都是 `void (*)()`，此后每次 `fork()`
 *   前在父进程里执行 `prepare`，之后在父进程里执行 `parent`、在子进程里执行 `child`；返回值只供
 *   调用方初始化一个变量。登记可能失败（POSIX 后端返回 `pthread_atfork` 的错误码），失败后的
 *   `fork()` 不执行这三个回调：glibc 只在内存不足时失败；macOS 的登记表有上限（`vm_page_size / 24`
 *   项，x86_64 上 170、arm64 上 682），登记永不删除，满了即 `ENOMEM`，header-only 模式下每个使用
 *   IOv2 的模块各占一项。
 * - `current_process_id()`：本进程号，类型为 `long`。
 * - `fork_yield()`：让出处理器，供在 fork 记录的重建锁上自旋的线程用。
 * - `fork_mark_storage`：fork 记录里放标记页的存储；没有标记页的平台上是空类型。
 * - `make_fork_mark(storage)`：把 `storage` 里的一页设为每次 `fork()` 的子进程里由内核清零的页，
 *   返回页里的标记；没有这种页时返回空指针。
 *
 * 没有 `fork()` 的平台上第一个函数什么都不做，第二个返回 0，`fork_yield()` 什么都不做（不会被
 * 调用），`make_fork_mark` 返回空指针。
 *
 * 登记的回调无法注销，它所在的模块就得一直留在内存里。macOS 卸载模块时不注销它的回调；glibc
 * 注销，但不等待正在进行的 `fork`，那次 `fork` 仍可能执行到已解除映射的模块。POSIX 后端于是在
 * header-only 模式下把登记回调的模块钉住（macOS 与 glibc；musl 从不卸载模块）；共享库模式下
 * 登记回调的消费者模块已由 `iov2_export.h` 钉住，libiov2 自己由 POSIX 后端钉住。
 * @endif
 * @lang{EN}
 * Platform-selection entry point for registering `fork()` handlers. Each backend provides, in
 * `IOv2::detail`, the same four functions and one type:
 * - `register_fork_handlers(prepare, parent, child)`, all three `void (*)()`: before every
 *   later `fork()` it has `prepare` run in the parent, and after it `parent` in the parent and
 *   `child` in the child; it returns a value only for the caller to initialize a variable with.
 *   Registration can fail (the POSIX backend returns `pthread_atfork`'s error code), and a
 *   later `fork()` then runs none of the three: glibc fails only when out of memory; macOS
 *   caps its table (`vm_page_size / 24` entries, 170 on x86_64 and 682 on arm64), never
 *   removes an entry, and returns `ENOMEM` once it is full, and in header-only mode every
 *   module using IOv2 takes an entry.
 * - `current_process_id()`: this process's id, as a `long`.
 * - `fork_yield()`: gives up the processor, for a thread spinning on the fork record's rebuild
 *   lock.
 * - `fork_mark_storage`: the storage in the fork record for the mark page; an empty type where
 *   there is no mark page.
 * - `make_fork_mark(storage)`: makes a page in `storage` one the kernel fills with zeros in
 *   the child of every `fork()`, and returns the mark in it; a null pointer where there is no
 *   such page.
 *
 * On platforms without `fork()` the first function does nothing, the second returns 0,
 * `fork_yield()` does nothing (and is never called), and `make_fork_mark` returns a null
 * pointer.
 *
 * A registered handler cannot be removed, so the module holding it has to stay in memory.
 * macOS does not drop a module's handlers as it unloads the module; glibc does, but does not
 * wait for a `fork` under way, which may still run the unmapped module. So in header-only mode
 * the POSIX backend pins a module registering the handlers (on macOS and glibc; musl never
 * unloads a module); in shared mode `iov2_export.h` has pinned a consumer module registering
 * them, and the POSIX backend pins libiov2 itself.
 * @endif
 */

#pragma once

#if defined(_WIN32)
#include <IOv2/common/platform/windows/fork_backend.h>
#elif defined(__unix__) || defined(__unix) || defined(__APPLE__)
#include <IOv2/common/platform/posix/fork_backend.h>
#else
#error "IOv2 common: unsupported platform"
#endif
