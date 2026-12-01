// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file fork_backend.h
 * @lang{ZH}
 * 登记 `fork()` 子进程回调的 Windows 后端：Windows 没有 `fork()`，什么都不做。
 * @endif
 * @lang{EN}
 * Windows backend for registering a `fork()` child handler: Windows has no `fork()`, so it
 * does nothing.
 * @endif
 */

#pragma once

namespace IOv2::detail
{
// constexpr, so the caller's variable is constant-initialized rather than given a dynamic
// initializer that does nothing.
constexpr int register_fork_child(void (*)()) noexcept { return 0; }
}
