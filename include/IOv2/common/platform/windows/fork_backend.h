// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file fork_backend.h
 * @lang{ZH}
 * 登记 `fork()` 回调的 Windows 后端：Windows 没有 `fork()`，什么都不做。
 * @endif
 * @lang{EN}
 * Windows backend for registering `fork()` handlers: Windows has no `fork()`, so it does
 * nothing.
 * @endif
 */

#pragma once

namespace IOv2::detail
{
// constexpr, so the caller's variable is constant-initialized rather than given a dynamic
// initializer that does nothing.
constexpr int register_fork_handlers(void (*)(), void (*)(), void (*)()) noexcept { return 0; }

// Never asked: with no fork(), the count of forks under way stays zero.
constexpr long current_process_id() noexcept { return 0; }

// Never called, for the same reason.
constexpr void* make_fork_mark() noexcept { return nullptr; }
constexpr void drop_fork_mark(void*) noexcept {}
}
