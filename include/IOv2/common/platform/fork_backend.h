// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file fork_backend.h
 * @lang{ZH}
 * 登记 `fork()` 回调的平台后端选择入口。各后端在 `IOv2::detail` 中提供同名的四个函数：
 * - `register_fork_handlers(prepare, parent, child)`：三个都是 `void (*)()`，此后每次 `fork()`
 *   前在父进程里执行 `prepare`，之后在父进程里执行 `parent`、在子进程里执行 `child`；返回值只供
 *   调用方初始化一个变量。登记可能失败（POSIX 后端返回 `pthread_atfork` 的错误码），失败后的
 *   `fork()` 不执行这三个回调：glibc 只在内存不足时失败；macOS 的登记表有上限（`vm_page_size / 24`
 *   项，x86_64 上 170、arm64 上 682），登记永不删除，满了即 `ENOMEM`，header-only 模式下每个使用
 *   IOv2 的模块各占一项。
 * - `current_process_id()`：本进程号，类型为 `long`。
 * - `make_fork_mark()`：一页内存，每次 `fork()` 的子进程里由内核清零；没有这种页时返回空指针。
 * - `drop_fork_mark(page)`：交还 `make_fork_mark()` 给出的页。
 *
 * 没有 `fork()` 的平台上第一个什么都不做，第二个返回 0，第三个返回空指针。
 *
 * 登记的回调无法注销，它所在的模块就得一直留在内存里。Linux 上 glibc 卸载模块时注销它登记的
 * 回调；macOS 上不会，POSIX 后端于是在 header-only 模式下把模块钉住（共享库模式下各模块已由
 * `iov2_export.h` 钉住）。
 * @endif
 * @lang{EN}
 * Platform-selection entry point for registering `fork()` handlers. Each backend provides, in
 * `IOv2::detail`, the same four functions:
 * - `register_fork_handlers(prepare, parent, child)`, all three `void (*)()`: before every
 *   later `fork()` it has `prepare` run in the parent, and after it `parent` in the parent and
 *   `child` in the child; it returns a value only for the caller to initialize a variable with.
 *   Registration can fail (the POSIX backend returns `pthread_atfork`'s error code), and a
 *   later `fork()` then runs none of the three: glibc fails only when out of memory; macOS
 *   caps its table (`vm_page_size / 24` entries, 170 on x86_64 and 682 on arm64), never
 *   removes an entry, and returns `ENOMEM` once it is full, and in header-only mode every
 *   module using IOv2 takes an entry.
 * - `current_process_id()`: this process's id, as a `long`.
 * - `make_fork_mark()`: a page of memory the kernel fills with zeros in the child of every
 *   `fork()`, or a null pointer where there is no such page.
 * - `drop_fork_mark(page)`: gives back a page `make_fork_mark()` returned.
 *
 * On platforms without `fork()` the first does nothing, the second returns 0 and the third a
 * null pointer.
 *
 * A registered handler cannot be removed, so the module holding it has to stay in memory.
 * glibc drops a module's handlers when it unloads the module; macOS does not, so in
 * header-only mode the POSIX backend pins the module (in shared mode `iov2_export.h` already
 * pins every module).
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
