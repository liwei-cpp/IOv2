// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file fork_backend.h
 * @lang{ZH}
 * 登记 `fork()` 子进程回调的平台后端选择入口。各后端在 `IOv2::detail` 中提供同名的
 * `register_fork_child(void (*handler)())`：让 `handler` 在此后每次 `fork()` 的子进程里执行，
 * 返回值只供调用方初始化一个变量。没有 `fork()` 的平台上什么都不做。
 *
 * 登记的回调无法注销，它所在的模块就得一直留在内存里。Linux 上 glibc 卸载模块时注销它登记的
 * 回调；macOS 上不会，POSIX 后端于是在 header-only 模式下把模块钉住（共享库模式下各模块已由
 * `iov2_export.h` 钉住）。
 * @endif
 * @lang{EN}
 * Platform-selection entry point for registering a `fork()` child handler. Each backend
 * provides, in `IOv2::detail`, the same name, `register_fork_child(void (*handler)())`: it has
 * `handler` run in the child of every later `fork()`, and returns a value only for the caller
 * to initialize a variable with. On platforms without `fork()` it does nothing.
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
