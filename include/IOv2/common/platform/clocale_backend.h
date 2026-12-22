// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file clocale_backend.h
 * @lang{ZH}
 * `clocale_wrapper` 平台后端的选择入口。各后端在 `IOv2::detail` 中提供同名的
 * `clocale_handle`、`clocale_create`、`clocale_duplicate`、`clocale_release`、
 * `clocale_ctype_name`、`clocale_ctype_is_utf8`、`clocale_native_name`。`clocale_ctype_name` 只在
 * `clocale_wrapper` 构造时调用一次，结果由 wrapper 保存。没有切换线程 locale 的公共接口：POSIX
 * 后端另有库内部用的 `posix_locale_scope`，Windows 后端不切换任何线程。
 * @endif
 * @lang{EN}
 * Platform-selection entry point for the `clocale_wrapper` backends. Each backend provides,
 * in `IOv2::detail`, the same names: `clocale_handle`, `clocale_create`, `clocale_duplicate`,
 * `clocale_release`, `clocale_ctype_name`, `clocale_ctype_is_utf8` and `clocale_native_name`.
 * `clocale_ctype_name` is called once, when `clocale_wrapper` is constructed, and the wrapper
 * keeps what it returns. There is no common way to switch the thread's locale: the POSIX backend
 * has `posix_locale_scope` for the library's own use, and the Windows backend switches no thread.
 * @endif
 */

#pragma once

#if defined(_WIN32)
#include <IOv2/common/platform/windows/clocale_backend.h>
#elif defined(__unix__) || defined(__unix) || defined(__APPLE__)
#include <IOv2/common/platform/posix/clocale_backend.h>
#else
#error "IOv2 common: unsupported platform"
#endif
