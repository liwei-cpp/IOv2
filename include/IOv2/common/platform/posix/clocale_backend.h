// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file clocale_backend.h
 * @lang{ZH}
 * `clocale_wrapper` 的 POSIX 后端：`newlocale`/`duplocale`/`freelocale`，以及供 POSIX 各后端
 * 临时切换调用线程 locale 的 `posix_locale_scope`（`uselocale`）。
 * 取 `LC_CTYPE` 名字没有 POSIX 接口，glibc 上用扩展 `nl_langinfo_l(_NL_LOCALE_NAME(LC_CTYPE), …)`；
 * macOS 上不问 C 库——`querylocale` 报的 `"C"`、`"POSIX"` 是两者共用的一块缓冲区，随别处建另一个而
 * 改写——而按 `newlocale` 自己的规则从构造时给的名字得出。其他 libc 不受支持。
 * `LC_CTYPE` 的编码是否为 UTF-8：glibc 上看 `nl_langinfo_l(CODESET, …)`；macOS 的 CODESET 由名字
 * 推出，改为要求名字不声明别的编码、且该 locale 实际按 UTF-8 解码（见 `clocale_ctype_is_utf8`）。
 * macOS 有只含 `LC_CTYPE` 类别的 locale（`"UTF-8"`），也有缺某些类别的（`la_LN.*`、
 * `sr_RS.ISO8859-2`），`newlocale(LC_ALL_MASK, …)` 拒绝它们；缺文件（`ENOENT`）时改为只设
 * `LC_CTYPE`，其余类别为 `"C"`，别的原因的失败照样拒绝（见 `clocale_create`）。
 *
 * `clocale_native_name` 供 `ori_facet_buf` 解析初始 locale：没有设置任何 locale 环境变量时
 * `setlocale(category, "")` 给出的名字，glibc 与 macOS 上都是 `"C"`。
 * @endif
 * @lang{EN}
 * POSIX backend of `clocale_wrapper`: `newlocale`/`duplocale`/`freelocale`, and
 * `posix_locale_scope` (`uselocale`), for the POSIX backends to switch the calling thread's
 * locale for a while.
 * POSIX has no call that names a locale's `LC_CTYPE`, so the name comes from the glibc
 * extension `nl_langinfo_l(_NL_LOCALE_NAME(LC_CTYPE), …)` on glibc. On macOS the C library is
 * not asked -- what `querylocale` reports for `"C"` and `"POSIX"` is one buffer the two share,
 * rewritten whenever the other one is built elsewhere -- and the name is worked out from the
 * one the locale was built from, by `newlocale`'s own rules. Other C libraries are not
 * supported. Whether `LC_CTYPE`'s encoding is UTF-8 is read from `nl_langinfo_l(CODESET, …)` on
 * glibc; macOS works that CODESET out from the name, so there the name must claim no other
 * encoding and the locale must decode as UTF-8 does (see `clocale_ctype_is_utf8`). macOS has a
 * locale with an `LC_CTYPE` category alone (`"UTF-8"`), and some lacking a category or more
 * (`la_LN.*`, `sr_RS.ISO8859-2`), which `newlocale(LC_ALL_MASK, …)` rejects; when a file is
 * missing (`ENOENT`) only `LC_CTYPE` is set and the other categories are `"C"`, while a failure
 * for any other reason is still a rejection (see `clocale_create`).
 *
 * `clocale_native_name` is for `ori_facet_buf`'s initial locales: the name
 * `setlocale(category, "")` gives when no locale variable is set, `"C"` on glibc and macOS
 * alike.
 * @endif
 */

#pragma once

#include <IOv2/common/platform/env_backend.h>

// glibc defines __GLIBC__ in <features.h>, which <clocale> includes.
#include <cerrno>
#include <clocale>
#include <cstring>
#include <string>
#include <langinfo.h>

#if defined(__APPLE__)
#include <IOv2/common/copyable_mutex.h>
#include <IOv2/common/iov2_export.h>

#include <cstddef>
#include <cwchar>
#include <mutex>
#include <xlocale.h>
#include <xlocale/_langinfo.h>
#elif !defined(__GLIBC__)
#error "IOv2 common: clocale_wrapper supports glibc and macOS only among POSIX C libraries"
#endif

namespace IOv2::detail
{
using clocale_handle = locale_t;

#if defined(__APPLE__)
// The lock clocale_create loads a named locale under. Apple's newlocale keeps the LC_MONETARY
// and LC_NUMERIC data it loaded last in static pointers it reads, frees and replaces with no
// lock of its own, so two threads in it at once use freed memory. One lock in the process, like
// the standard stream objects: single module, or every module built with IOV2_SHARED. Never
// destroyed, as locales are built during exit too.
#if defined(IOV2_SHARED)
IOV2_API copyable_mutex<std::mutex>& clocale_load_mutex();   // defined in iov2_objects.cpp
#else
inline copyable_mutex<std::mutex>& clocale_load_mutex()
{
    // Never deleted on purpose: see above.
    static auto* const m = new copyable_mutex<std::mutex>(); // NOLINT(cppcoreguidelines-owning-memory)
    return *m;
}
#endif
#endif

// A locale with all categories from name; null if the C library rejects it. On macOS a name
// some category has no file for gives LC_CTYPE alone, the rest staying "C", as "" builds it
// under LC_CTYPE=UTF-8: "UTF-8" has nothing but LC_CTYPE, and a few locales macOS ships
// (la_LN.*, sr_RS.ISO8859-2) lack a category or more.
//
// Only a missing file (ENOENT, which Apple's loader also reports for one it cannot read) falls
// back so. Apple's newlocale gives up on the first category that fails to load, for a lack of
// memory or of file descriptors too, while LC_CTYPE may sit in its cache and load without
// either: falling back then gave a complete locale's LC_CTYPE alone, quietly.
//
// "C" and "POSIX" are built from a null name. Apple's newlocale looks for its locale directory
// before it reads any name but a null one, and fails with ENAMETOOLONG for a PATH_LOCALE of 980
// bytes or more, "C" included; a null name gives the C locale without looking. It loads no
// data either, so only other names take clocale_load_mutex().
//
// "C" and "POSIX" still build the lock, without taking it. The lock is a function-local static,
// and a fork() by another thread while it is first built leaves its guard taken in the child,
// where the next named locale would wait forever. c_clocale() builds "C" at program start, as
// the standard streams' locales are constructed, when there usually are no other threads yet:
// the lock is built then even where no named locale is (no LANG, say).
inline clocale_handle clocale_create(const char* name)
{
#if defined(__APPLE__)
    if (std::strcmp(name, "C") == 0 || std::strcmp(name, "POSIX") == 0)
    {
        (void)clocale_load_mutex();
        return newlocale(LC_ALL_MASK, nullptr, nullptr);
    }

    const std::lock_guard guard(clocale_load_mutex());
    locale_t loc = newlocale(LC_ALL_MASK, name, nullptr);
    if (loc == nullptr && *name != '\0' && errno == ENOENT)
    {
        // Apple's newlocale bases a partial mask on the thread's current locale when base is
        // null, and copies base rather than taking it, so base is "C" and freed here.
        if (const locale_t c = newlocale(LC_ALL_MASK, nullptr, nullptr))
        {
            loc = newlocale(LC_CTYPE_MASK, name, c);
            freelocale(c);
        }
    }
#else
    locale_t loc = newlocale(LC_ALL_MASK, name, nullptr);
#endif
    return loc;
}

// An independent copy of loc; null on failure.
inline clocale_handle clocale_duplicate(clocale_handle loc) noexcept
{
    return duplocale(loc);
}

inline void clocale_release(clocale_handle loc) noexcept
{
    freelocale(loc);
}

// The name of loc's LC_CTYPE category, asked once, when clocale_wrapper builds loc from
// requested. glibc reports "POSIX" as "C". macOS's querylocale is not asked: "C" and
// "POSIX" share one LC_CTYPE component, whose name each newlocale of the other rewrites.
// The name is the one newlocale went by instead: requested, or for "" the first of LC_ALL,
// LC_CTYPE and LANG that is set and not empty, "C" if none is -- macOS keeps "POSIX".
inline std::string clocale_ctype_name([[maybe_unused]] clocale_handle loc,
                                      [[maybe_unused]] const char* requested)
{
#if defined(__APPLE__)
    if (*requested)
        return requested;
    for (const char* var : {"LC_ALL", "LC_CTYPE", "LANG"})
        if (std::string value = get_env(var); !value.empty())
            return value;
    return "C";
#else
    return nl_langinfo_l(_NL_LOCALE_NAME(LC_CTYPE), loc);
#endif
}

// The POSIX backends' way to the C library functions that read the thread's locale
// (localeconv, nl_langinfo, mbrtowc and the like): makes loc the calling thread's locale with
// uselocale, which affects this thread alone, and puts back the one it replaced as it ends.
// loc has to outlive the scope, and scopes on a thread end in the reverse order of their
// construction. Library-internal; Windows has no such thing and switches no thread.
class posix_locale_scope
{
public:
    explicit posix_locale_scope(clocale_handle loc) noexcept
        : m_old(uselocale(loc))
    { }

    posix_locale_scope(const posix_locale_scope&) = delete;
    posix_locale_scope& operator=(const posix_locale_scope&) = delete;
    posix_locale_scope(posix_locale_scope&&) = delete;
    posix_locale_scope& operator=(posix_locale_scope&&) = delete;

    ~posix_locale_scope() noexcept { uselocale(m_old); }

private:
    locale_t m_old;
};

// Whether loc's LC_CTYPE encoding is UTF-8. glibc's CODESET comes from the LC_CTYPE data and
// is "UTF-8" in every UTF-8 locale, C.UTF-8 included. macOS's is worked out from the name
// (Apple Libc's nl_langinfo.c): "" without ".codeset", as for "en_US", whose data is UTF-8,
// and "UTF-8@latin" with a modifier. There loc counts as UTF-8 only if the name claims no
// other encoding and loc decodes U+00E9, U+4E2D and U+1F600 (2, 3 and 4 bytes) as UTF-8 does.
// Apple's other decoders all fail that: a single-byte one takes one byte, ASCII's rejects it,
// the multibyte ones (EUC, GBK, GB18030, GB2312, Big5, MSKanji) store the bytes packed, not a
// code point, and UTF2, a UTF-8 of at most 3 bytes, rejects the 4-byte character.
inline bool clocale_ctype_is_utf8(clocale_handle loc) noexcept
{
    const char* codeset = nl_langinfo_l(CODESET, loc);
#if defined(__APPLE__)
    if (*codeset != '\0' && std::strcmp(codeset, "UTF-8") != 0
        && std::strncmp(codeset, "UTF-8@", 6) != 0)
        return false;
    const auto decodes = [](const char* bytes, std::size_t size, wchar_t code_point) {
        std::mbstate_t state{};
        wchar_t wc = 0;
        return std::mbrtowc(&wc, bytes, size, &state) == size && wc == code_point; // NOLINT(bugprone-unsafe-functions): under the scope below
    };
    const posix_locale_scope scope(loc);
    return decodes("\xC3\xA9", 2, 0xE9) && decodes("\xE4\xB8\xAD", 3, 0x4E2D)
           && decodes("\xF0\x9F\x98\x80", 4, 0x1F600);
#else
    return std::strcmp(codeset, "UTF-8") == 0;
#endif
}

// The name setlocale(category, "") gives when no locale variable is set: "C", on glibc
// and macOS alike. The variables themselves are the caller's to read.
inline std::string clocale_native_name(int /*category*/)
{
    return "C";
}
}
