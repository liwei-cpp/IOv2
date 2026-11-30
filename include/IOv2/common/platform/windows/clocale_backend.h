// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file clocale_backend.h
 * @lang{ZH}
 * `clocale_wrapper` 的 Windows（UCRT）后端。
 *
 * UCRT 的 `_locale_t` 既不能复制、也报不出名字，也没有 `uselocale`。于是本后端在创建时把
 * 名字解析成具体名字并保存下来：复制即按保存的名字再 `_create_locale` 一次；临时切换线程
 * locale 则让本线程进入 `_ENABLE_PER_THREAD_LOCALE` 模式后 `setlocale`，此时 `setlocale` 只改
 * 本线程，全局 locale 与其他线程不受影响。解析名字时也在这一模式下进行，用完即恢复。
 *
 * 解析时还一并保存 `LC_CTYPE` 与 `LC_COLLATE` 的 BCP-47 名字（如 `en-US`，取自
 * `___lc_locale_name_func`），供 facet 后端调用 `LCMapStringEx`、`CompareStringEx` 等以名字定
 * locale 的 NLS 函数；`"C"` locale 没有此名字。`LC_COLLATE` 的代码页（`___lc_collate_cp_func`）
 * 也一并保存，`collate` 后端用它把窄字符串转成 UTF-16。`LC_CTYPE` 的代码页
 * （`___lc_codepage_func`）同样保存，用来回答该 locale 的编码是否为 UTF-8。`LC_TIME` 的 BCP-47
 * 名字与代码页供 `timeio` 后端读 NLS 的日期时间数据并窄化；UCRT 没有报 `LC_TIME` 代码页的函数，
 * 于是把 `LC_CTYPE` 临时设成 `LC_TIME` 的名字，读 `___lc_codepage_func`。
 *
 * `clocale_native_name` 供 `ori_facet_buf` 解析初始 locale：同样在 per-thread 模式下取
 * `setlocale(category, "")` 的结果，即用户缺省 locale 加 ANSI 代码页（UCRT 不读环境变量）。
 * @endif
 * @lang{EN}
 * Windows (UCRT) backend of `clocale_wrapper`.
 *
 * A UCRT `_locale_t` can neither be copied nor report its name, and there is no
 * `uselocale`. So this backend resolves the name when the locale is created and keeps it:
 * a copy is another `_create_locale` from the kept name, and switching the thread's
 * locale puts the thread in `_ENABLE_PER_THREAD_LOCALE` mode and calls `setlocale`, which
 * in that mode changes this thread alone, leaving the global locale and other threads
 * untouched. Resolving the name happens in the same mode and is undone at once.
 *
 * Resolving also keeps the BCP-47 names of `LC_CTYPE` and `LC_COLLATE` (`en-US`, say, from
 * `___lc_locale_name_func`), for facet backends calling `LCMapStringEx`, `CompareStringEx` and
 * the other NLS functions that take a locale by name; the `"C"` locale has no such name. It
 * keeps the code page of `LC_COLLATE` (`___lc_collate_cp_func`) as well, which the `collate`
 * backend converts narrow strings to UTF-16 with, and the code page of `LC_CTYPE`
 * (`___lc_codepage_func`), which answers whether the locale's encoding is UTF-8. The BCP-47
 * name and the code page of `LC_TIME` are for the `timeio` backend, which reads NLS's date and
 * time data and narrows it; the UCRT has no function reporting `LC_TIME`'s code page, so
 * `LC_CTYPE` is set to `LC_TIME`'s name for a moment and `___lc_codepage_func` read.
 *
 * `clocale_native_name` is for `ori_facet_buf`'s initial locales: what
 * `setlocale(category, "")` gives, read in per-thread mode as well -- the user's default
 * locale with the ANSI code page (the UCRT reads no environment variable).
 * @endif
 */

#pragma once

#include <IOv2/common/defs.h>

#include <clocale>
#include <memory>
#include <string>

namespace IOv2::detail
{
struct windows_clocale
{
    _locale_t    loc = nullptr;
    std::string  all_name;     // setlocale(LC_ALL) after switching to it: rebuilds the locale
    std::string  ctype_name;   // setlocale(LC_CTYPE) likewise: what name() reports
    std::wstring ctype_bcp47;  // LC_CTYPE's BCP-47 name ("en-US") for the NLS APIs; empty for "C"
    std::wstring collate_bcp47;   // LC_COLLATE's, likewise
    std::wstring time_bcp47;      // LC_TIME's, likewise
    unsigned int ctype_cp = 0;    // LC_CTYPE's code page; 0 for "C"
    unsigned int collate_cp = 0;  // LC_COLLATE's code page; 0 for "C"
    unsigned int time_cp = 0;     // LC_TIME's code page; 0 for "C"
};

using clocale_handle = windows_clocale*;

/**
 * @lang{ZH}
 * 切换线程 locale 前的状态：线程的 locale 模式与 locale 名字。本线程原先就在 per-thread
 * 模式下（嵌套）时，恢复的也是原先的模式与 locale。
 *
 * 名字用宽字符的（`_wsetlocale`）。窄名字要经 ANSI 代码页转换，NLS 名字里代码页表示不了的字符
 * 会换成形近的字符，交回去 CRT 就不认了：较新的 Windows 把 quc 的英文名写作 `Kʼicheʼ`（U+02BC），
 * 窄名字成了读不回的 `"K'iche'_Guatemala.1252"`。
 * @endif
 * @lang{EN}
 * The state before switching the thread's locale: the thread's locale mode and locale
 * name. When the thread was already in per-thread mode (nesting), what comes back is that
 * mode and that locale.
 *
 * The name is the wide one (`_wsetlocale`). A narrow name goes through the ANSI code page,
 * which swaps any character of the NLS name it cannot represent for a look-alike the CRT
 * then does not take back: newer Windows spells quc's English name `Kʼicheʼ` (U+02BC), and
 * the narrow name becomes `"K'iche'_Guatemala.1252"`, which reads back as no locale.
 * @endif
 */
struct clocale_saved
{
    int          mode = _DISABLE_PER_THREAD_LOCALE;
    std::wstring name;
};

// Puts this thread in per-thread locale mode, where setlocale changes this thread alone,
// and returns what clocale_restore needs to undo it.
inline clocale_saved clocale_enter_thread_mode()
{
    clocale_saved res;
    res.mode = _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
    try
    {
        res.name = _wsetlocale(LC_ALL, nullptr);
    }
    catch (...)
    {
        _configthreadlocale(res.mode);
        throw;
    }
    return res;
}

// Puts back the thread locale and mode clocale_use (or clocale_enter_thread_mode) replaced.
inline void clocale_restore(const clocale_saved& old) noexcept
{
    _wsetlocale(LC_ALL, old.name.c_str());
    _configthreadlocale(old.mode);
}

// A locale with all categories from name; null if the CRT rejects it. Throws only
// std::bad_alloc.
inline clocale_handle clocale_create(const char* name)
{
    auto res = std::make_unique<windows_clocale>();
    const clocale_saved old = clocale_enter_thread_mode();
    const char* all = nullptr;
    try
    {
        all = std::setlocale(LC_ALL, name);
        if (all)
        {
            res->all_name   = all;   // copied before the next setlocale reuses the buffer
            res->ctype_name = std::setlocale(LC_CTYPE, nullptr);
            if (const wchar_t* bcp47 = ___lc_locale_name_func()[LC_CTYPE])
                res->ctype_bcp47 = bcp47;
            if (const wchar_t* bcp47 = ___lc_locale_name_func()[LC_COLLATE])
                res->collate_bcp47 = bcp47;
            res->ctype_cp   = ___lc_codepage_func();
            res->collate_cp = ___lc_collate_cp_func();
            if (const wchar_t* bcp47 = ___lc_locale_name_func()[LC_TIME])
            {
                res->time_bcp47 = bcp47;
                // No ___lc_*_func reports LC_TIME's code page: let LC_CTYPE take LC_TIME's name.
                // clocale_restore below puts LC_CTYPE back. The name is the wide one, as in
                // clocale_saved.
                const std::wstring time_name = _wsetlocale(LC_TIME, nullptr);
                res->time_cp = _wsetlocale(LC_CTYPE, time_name.c_str()) ? ___lc_codepage_func()
                                                                        : res->ctype_cp;
            }
        }
    }
    catch (...)
    {
        clocale_restore(old);
        throw;
    }
    clocale_restore(old);
    if (!all)
        return nullptr;

    res->loc = _create_locale(LC_ALL, res->all_name.c_str());
    if (!res->loc)
    {
        // The narrow name may not read back (see clocale_saved): on newer Windows "quc" comes
        // back as "K'iche'_Guatemala.1252". The caller's name was read just now, so that one
        // is kept instead.
        res->loc = _create_locale(LC_ALL, name);
        if (res->loc)
            res->all_name = res->ctype_name = name;
    }
    return res->loc ? res.release() : nullptr;
}

// An independent copy of loc; null on failure. Throws only std::bad_alloc.
inline clocale_handle clocale_duplicate(clocale_handle loc)
{
    auto res = std::make_unique<windows_clocale>(
        windows_clocale{.all_name = loc->all_name, .ctype_name = loc->ctype_name,
                        .ctype_bcp47 = loc->ctype_bcp47, .collate_bcp47 = loc->collate_bcp47,
                        .time_bcp47 = loc->time_bcp47, .ctype_cp = loc->ctype_cp,
                        .collate_cp = loc->collate_cp, .time_cp = loc->time_cp});
    res->loc = _create_locale(LC_ALL, res->all_name.c_str());
    return res->loc ? res.release() : nullptr;
}

inline void clocale_release(clocale_handle loc) noexcept
{
    // Owned since clocale_create / clocale_duplicate released it from a unique_ptr.
    const std::unique_ptr<windows_clocale> owned(loc);
    _free_locale(owned->loc);
}

// The name of loc's LC_CTYPE category, as setlocale reports it. "POSIX" is not a name the
// CRT knows, so no locale has it.
inline const char* clocale_ctype_name(clocale_handle loc) noexcept
{
    return loc->ctype_name.c_str();
}

// Whether loc's LC_CTYPE code page is UTF-8 (65001, CP_UTF8).
inline bool clocale_ctype_is_utf8(clocale_handle loc) noexcept
{
    return loc->ctype_cp == 65001U;
}

// Makes loc the calling thread's locale. Throws io_error, with nothing changed, if
// setlocale refuses the switch.
inline clocale_saved clocale_use(clocale_handle loc)
{
    clocale_saved old = clocale_enter_thread_mode();
    if (!std::setlocale(LC_ALL, loc->all_name.c_str()))
    {
        clocale_restore(old);
        throw io_error("clocale_user: setlocale rejected " + loc->all_name);
    }
    return old;
}

// The name setlocale(category, "") gives: the user's default locale with the ANSI code
// page. The UCRT reads no environment variable for it. "C" if the CRT refuses. Only this
// thread's locale is touched, and it is put back.
inline std::string clocale_native_name(int category)
{
    const clocale_saved old = clocale_enter_thread_mode();
    std::string res;
    try
    {
        if (const char* name = std::setlocale(category, ""))
            res = name;
    }
    catch (...)
    {
        clocale_restore(old);
        throw;
    }
    clocale_restore(old);
    return res.empty() ? "C" : res;
}
}
