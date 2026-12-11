// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file clocale_backend.h
 * @lang{ZH}
 * `clocale_wrapper` 的 Windows（UCRT）后端。
 *
 * UCRT 的 `_locale_t` 既不能复制、也报不出名字，也没有 `uselocale`。于是本后端在创建时把
 * 名字解析成具体名字并保存下来；临时切换线程 locale 则让本线程进入
 * `_ENABLE_PER_THREAD_LOCALE` 模式后 `_wsetlocale`，此时它只改本线程，全局 locale 与其他线程
 * 不受影响。解析名字时也在这一模式下进行，用完即恢复。`_locale_t` 取自这时的线程
 * （`_get_current_locale`），复制也是按保存的名字切过去再取一次：`_wcreate_locale` 中途分配
 * 失败时有的类别留作 `"C"`，却照样返回，查不出来；线程切换后读回的名字则查得出。恢复线程
 * 也查读回的名字，原在 per-thread 模式的线程恢复不完整时抛 `std::bad_alloc`（析构除外）。
 *
 * 保存的是宽字符名字，原因见 `clocale_saved`；窄的 `_create_locale` 还拒绝长于 130 个字符的
 * 名字，两三个类别不同的复合名字就超过了。复合名字（`"LC_COLLATE=…;LC_CTYPE=…"`）须五个类别
 * 各给一次、每个都是 CRT 认得的名字，否则拒绝：`setlocale` 自己只要有一个类别认得就接受，缺的
 * 和不认得的类别沿用线程原来的 locale。`ctype_name()` 报的 `LC_CTYPE` 名字是窄的，由
 * `clocale_readable_ctype_name` 选一个 CRT 读得回的写法，而且只选纯 ASCII 的：CRT 按调用线程的
 * 代码页把窄名字转成宽字符，含非 ASCII 字符的名字（如 `Norwegian Bokmål_Norway`）换一个代码页
 * 的线程就不认，甚至被当作无效参数而终止进程。同样的道理，调用方给的窄名字一进来就由
 * `clocale_widen_name` 照 CRT 的转法转成宽字符，该代码页下不合法的字节序列在这里拒绝，此后只用
 * 宽名字；只有纯 ASCII 的名字例外，不论线程代码页都按 ASCII 逐字节加宽（与 CRT 只在 EBCDIC
 * 代码页下不同）。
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
 * `setlocale(LC_ALL, "")` 的结果，即用户缺省 locale 加 ANSI 代码页（UCRT 不读环境变量，各类别
 * 都一样），名字的写法与 `ctype_name()` 相同。
 * @endif
 * @lang{EN}
 * Windows (UCRT) backend of `clocale_wrapper`.
 *
 * A UCRT `_locale_t` can neither be copied nor report its name, and there is no
 * `uselocale`. So this backend resolves the name when the locale is created and keeps it;
 * switching the thread's locale puts the thread in `_ENABLE_PER_THREAD_LOCALE` mode and calls
 * `_wsetlocale`, which in that mode changes this thread alone, leaving the global locale and
 * other threads untouched. Resolving the name happens in the same mode and is undone at once.
 * The `_locale_t` is the thread's at that point (`_get_current_locale`), and a copy switches
 * to the kept name and takes it once more: an allocation failing partway through
 * `_wcreate_locale` leaves some categories `"C"` and still returns, with nothing to tell,
 * while the name a switched thread reads back tells. Putting the thread back checks the name
 * read back as well, and throws `std::bad_alloc` (but in a destructor) when a thread that was
 * in per-thread mode is not put back in full.
 *
 * The name kept is the wide one, for the reason given at `clocale_saved`; the narrow
 * `_create_locale` also rejects names longer than 130 characters, which a composite name
 * with two or three categories apart already is. A composite name (`"LC_COLLATE=...;
 * LC_CTYPE=..."`, told by its `LC_` at the start as the CRT tells it, a single `;` allowed at
 * the end) has to give each of the five categories once, each a name the CRT knows, or it is
 * rejected: `setlocale` itself takes one as soon as a single category is known, and leaves
 * the missing and unknown ones as the thread had them. The `LC_CTYPE` name that
 * `ctype_name()` reports is narrow, spelled the way `clocale_readable_ctype_name` picks so that
 * the CRT takes it back, and in ASCII only: the CRT widens a narrow name with the calling
 * thread's code page, so a name with non-ASCII characters (`Norwegian Bokmål_Norway`) names no
 * locale in a thread of another code page, or is even taken for an invalid parameter that ends
 * the process. For the same reason a narrow name the caller gives is widened on the way in by
 * `clocale_widen_name`, as the CRT would widen it, a byte sequence that code page does not allow
 * refused there, and the name used wide from then on; only an ASCII name is read as ASCII, byte
 * for byte, whatever the thread's code page (which differs from the CRT in an EBCDIC code page
 * alone).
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
 * `setlocale(LC_ALL, "")` gives, read in per-thread mode as well -- the user's default
 * locale with the ANSI code page (the UCRT reads no environment variable, so every category
 * is the same) -- spelled as `ctype_name()` is.
 * @endif
 */

#pragma once

#include <IOv2/common/defs.h>

#include <algorithm>
#include <array>
#include <clocale>
#include <cstddef>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace IOv2::detail
{
// Declared as <windows.h> declares it, without including it; the same redeclaration as the
// facet layer's nls_api.h, which common/ cannot include.
extern "C" __declspec(dllimport) int __stdcall MultiByteToWideChar(unsigned int CodePage, unsigned long dwFlags,
                                                                   const char* lpMultiByteStr, int cbMultiByte,
                                                                   wchar_t* lpWideCharStr, int cchWideChar);

struct windows_clocale
{
    _locale_t    loc = nullptr;
    std::wstring all_name;     // _wsetlocale(LC_ALL) after switching to it: rebuilds the locale
    std::string  ctype_name;   // LC_CTYPE's name as the CRT takes it back: what ctype_name() reports
    // For a "Language_Country" name the CRT may report a neutral name ("en", not "en-US"), as the
    // thread's history has it. NLS gives a neutral the data of its default specific locale, the
    // one the CRT matched by country, so the results do not change.
    std::wstring ctype_bcp47;  // LC_CTYPE's BCP-47 name ("en-US") for the NLS APIs; empty for "C"
    std::wstring collate_bcp47;   // LC_COLLATE's, likewise
    std::wstring time_bcp47;      // LC_TIME's, likewise
    unsigned int ctype_cp = 0;    // LC_CTYPE's code page; 0 for "C"
    unsigned int collate_cp = 0;  // LC_COLLATE's code page; 0 for "C"
    unsigned int time_cp = 0;     // LC_TIME's code page; 0 for "C". LC_CTYPE's for a name that
                                  // LC_CTYPE refuses and whose read-back ends in no code page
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
        // Even a query allocates inside the CRT, and reports a failure as null.
        const wchar_t* name = _wsetlocale(LC_ALL, nullptr);
        if (name == nullptr)
            throw std::bad_alloc();
        res.name = name;
    }
    catch (...)
    {
        _configthreadlocale(res.mode);
        throw;
    }
    return res;
}

// Puts back the thread locale and mode clocale_use (or clocale_enter_thread_mode) replaced, and
// says whether it did so in full. When the CRT fails to allocate partway, the categories it did
// not get to stay as clocale_use set them, and the name read back differs from the one saved
// (the CRT's own reading of LC_ALL, which a full restore reads back verbatim). A thread going
// back to global mode leaves its own locale behind, so that always counts as in full.
inline bool clocale_restore(const clocale_saved& old) noexcept
{
    const wchar_t* now = _wsetlocale(LC_ALL, old.name.c_str());
    const bool whole = now != nullptr && old.name == now;
    _configthreadlocale(old.mode);
    return whole || old.mode != _ENABLE_PER_THREAD_LOCALE;
}

// Sets every category of the calling thread, in per-thread mode, to loc's, and says whether
// that went through in full. all_name is the CRT's own reading of LC_ALL, which a full switch
// reads back verbatim; one leaving a category as it was (an allocation failing partway) reads
// back otherwise, composite name or simple.
inline bool clocale_switch_to(const windows_clocale& loc) noexcept
{
    const wchar_t* now = _wsetlocale(LC_ALL, loc.all_name.c_str());
    return now != nullptr && loc.all_name == now;
}

// Frees a windows_clocale and its _locale_t (null for none).
struct windows_clocale_delete
{
    void operator()(windows_clocale* loc) const noexcept
    {
        const std::unique_ptr<windows_clocale> owned(loc);
        _free_locale(owned->loc);
    }
};
using windows_clocale_ptr = std::unique_ptr<windows_clocale, windows_clocale_delete>;

// Whether name is a composite one ("LC_COLLATE=...;LC_CTYPE=..."), as asked for or as the CRT
// reads one back. The CRT tells one by "LC_" at the start, case-sensitively: any other name is
// a simple one, '=' or not ("English_United States.1252,a=b" has a modifier after the ',').
inline bool clocale_is_composite(std::wstring_view name) noexcept
{
    return name.starts_with(L"LC_");
}

// Whether s is lower, ASCII case ignored; lower is in lower case.
inline bool clocale_ascii_iequals(std::wstring_view s, std::wstring_view lower) noexcept
{
    return std::ranges::equal(s, lower, [](wchar_t c, wchar_t l) {
        return (c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c - L'A' + L'a') : c) == l;
    });
}

// The code page at the end of a name the CRT reads back for one category: "German_Germany.10001"
// gives 10001, a ".utf8" or ".utf-8" ending 65001. Nothing for a name with none, such as a
// BCP-47 one ("de-DE"), which has its locale's ANSI code page.
inline std::optional<unsigned int> clocale_code_page_of(std::wstring_view name) noexcept
{
    const std::size_t dot = name.rfind(L'.');
    if (dot == std::wstring_view::npos)
        return std::nullopt;
    const std::wstring_view tail = name.substr(dot + 1);
    if (clocale_ascii_iequals(tail, L"utf8") || clocale_ascii_iequals(tail, L"utf-8"))
        return 65001U;
    if (tail.empty() || tail.size() > 5)
        return std::nullopt;
    unsigned int cp = 0;
    for (const wchar_t c : tail)
    {
        if (c < L'0' || c > L'9')
            return std::nullopt;
        cp = cp * 10 + static_cast<unsigned int>(c - L'0');
    }
    if (cp == 0 || cp > 65535U)
        return std::nullopt;
    return cp;
}

// The part of a simple name the CRT is handed: name without the modifier its first ',' starts,
// if what is left has the shape of the names the CRT itself knows; nothing otherwise. "" and
// "C" are their own. The shape is language[_country][.code_page], or .code_page alone: a code
// page 1 to 5 digits naming 1 to 65535, or ACP, OCP, utf8, utf-8 (ASCII case ignored); a
// language or a country 1 to 64 characters among ASCII letters and digits, space, - ( ) ' &,
// and anything from U+00A0 on but surrogates, U+FFFE and U+FFFF.
//
// A list of what is allowed, not of what is not: the UCRT parses a name only when handed it to
// set, and it ends the process (0xC0000409, an invalid parameter) for some names instead of
// refusing them. On Windows, not on Wine, it does so for 16 characters or more after the '.',
// a modifier counted, behind languages such as "de-DE", "Ewe_Togo" or "Lao_Laos"; an invalid
// parameter handler does not stop it. Without the modifier a code page has 5 characters at
// most. Windows' own names have this shape: those of its 887 to 943 locales (Server 2022 and
// 2025) and of their alternate sorts, as BCP-47 names and as English or abbreviated
// "language_country" ones, with or without a code page, and the names the CRT reads them back
// as; no part is longer than 38 characters.
inline std::optional<std::wstring_view> clocale_simple_name_core(std::wstring_view name) noexcept
{
    if (name.empty() || name == L"C")
        return name;
    name = name.substr(0, name.find(L','));
    std::wstring_view base = name;
    if (const std::size_t dot = name.rfind(L'.'); dot != std::wstring_view::npos)
    {
        const std::wstring_view code_page = name.substr(dot + 1);
        if (!clocale_ascii_iequals(code_page, L"acp") && !clocale_ascii_iequals(code_page, L"ocp")
            && !clocale_code_page_of(name))
            return std::nullopt;
        base = name.substr(0, dot);
        if (base.empty())
            return name;   // ".1252", ".utf8"
    }
    const auto part_ok = [](std::wstring_view part) {
        return !part.empty() && part.size() <= 64 && std::ranges::all_of(part, [](wchar_t c) {
            return (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9')
                   || c == L' ' || c == L'-' || c == L'(' || c == L')' || c == L'\'' || c == L'&'
                   || (c >= 0xA0 && (c < 0xD800 || c > 0xDFFF) && c != 0xFFFE && c != 0xFFFF);
        });
    };
    const std::size_t underscore = base.find(L'_');
    if (!part_ok(base.substr(0, underscore))
        || (underscore != std::wstring_view::npos && !part_ok(base.substr(underscore + 1))))
        return std::nullopt;
    return name;
}

// Whether name, if it is a composite one ("LC_COLLATE=...;LC_CTYPE=..."), gives each of the
// five categories once, each a name the CRT knows. setlocale(LC_ALL, ...) takes a composite
// name as soon as one category is known, and leaves the missing and unknown ones as the
// thread had them. Each category is handed its name's clocale_simple_name_core, a name
// without one failing the check. Run in per-thread mode; changes the thread's locale, and when
// a composite name passes, leaves the thread in it, every category set.
inline bool clocale_composite_name_ok(std::wstring_view name)
{
    if (!clocale_is_composite(name))
        return true;

    constexpr std::array<std::pair<std::wstring_view, int>, 5> categories{{
        {L"LC_COLLATE", LC_COLLATE}, {L"LC_CTYPE", LC_CTYPE}, {L"LC_MONETARY", LC_MONETARY},
        {L"LC_NUMERIC", LC_NUMERIC}, {L"LC_TIME", LC_TIME}}};
    std::array<bool, categories.size()> seen{};
    for (;;)
    {
        const std::size_t end = name.find(L';');
        const std::wstring_view part = name.substr(0, end);
        const std::size_t eq = part.find(L'=');
        std::size_t i = 0;
        while (i < categories.size()
               && (eq == std::wstring_view::npos || part.substr(0, eq) != categories[i].first))
            ++i;
        if (i == categories.size() || seen[i])
            return false;
        const std::optional<std::wstring_view> core = clocale_simple_name_core(part.substr(eq + 1));
        if (!core || !_wsetlocale(categories[i].second, std::wstring(*core).c_str()))
            return false;
        seen[i] = true;
        if (end == std::wstring_view::npos)
            break;
        name.remove_prefix(end + 1);
        if (name.empty())   // one ';' at the end, as the CRT allows
            break;
    }
    return seen == std::array<bool, categories.size()>{true, true, true, true, true};
}

// name widened as the CRT widens a narrow locale name in the calling thread: with the thread's
// LC_CTYPE code page, byte for byte under "C" (code page 0). A byte sequence that code page does
// not allow gives nullopt, where the CRT would take it for an invalid parameter and end the
// process. An ASCII name is read as ASCII, byte for byte, whatever the code page: the same as
// the CRT in every ASCII-compatible code page, unlike it in an EBCDIC one, where the CRT would
// read the bytes as EBCDIC; clocale_readable_ctype_name reads names back the same way. Call
// before the thread's locale changes.
inline std::optional<std::wstring> clocale_widen_name(const std::string& name)
{
    const unsigned int cp = ___lc_codepage_func();
    const bool ascii = std::ranges::all_of(name, [](char c) { return static_cast<unsigned char>(c) < 0x80; });
    if (ascii || cp == 0)
    {
        std::wstring res;
        for (const char c : name)
            res += static_cast<wchar_t>(static_cast<unsigned char>(c));
        return res;
    }
    if (name.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)()))
        return std::nullopt;
    constexpr unsigned long mb_err_invalid_chars = 0x00000008;   // MB_ERR_INVALID_CHARS
    const int in_len = static_cast<int>(name.size());
    const int len = MultiByteToWideChar(cp, mb_err_invalid_chars, name.data(), in_len, nullptr, 0);
    if (len <= 0)
        return std::nullopt;
    std::wstring res(static_cast<std::size_t>(len), L'\0');
    if (MultiByteToWideChar(cp, mb_err_invalid_chars, name.data(), in_len, res.data(), len) != len)
        return std::nullopt;
    return res;
}

// LC_CTYPE's name spelled so the CRT takes it back, for ctype_name(): the narrow name the CRT
// reports, when that reads back as the same locale; or else the simple name the caller gave,
// without its modifier, as clocale_simple_name_core hands it to the CRT (newer Windows reports
// quc as "K'iche'_Guatemala.1252"); or else, as for "", the BCP-47 name
// ("quc-Latn-GT"), which the CRT gives the locale's ANSI code page, or UTF-8 with ".utf8".
// Failing all three, the narrow name. Only ASCII names count: the CRT widens a narrow name with
// the calling thread's code page, so "Norwegian Bokmål_Norway" spelled in one code page names
// no locale, or is an invalid parameter, in a thread of another. Run in per-thread mode with
// the locale being named in place; leaves LC_CTYPE changed for the caller to put back.
//
// Names are asked and tried wide, an ASCII one spelled byte for byte, as clocale_widen_name
// widens a name handed back: the narrow setlocale converts with the thread's LC_CTYPE code
// page, the one of the locale being named, and an EBCDIC code page (037, 500, ...) turns an
// ASCII name into other bytes either way.
inline std::string clocale_readable_ctype_name(const char* given)
{
    const auto ascii = [](char c) { return static_cast<unsigned char>(c) < 0x80; };
    std::string reported;
    {
        const wchar_t* reported_p = _wsetlocale(LC_CTYPE, nullptr);
        if (reported_p == nullptr)
            throw std::bad_alloc();   // a query fails only to allocate, as in clocale_enter_thread_mode
        const std::wstring_view reported_wide = reported_p;
        if (std::ranges::all_of(reported_wide, [](wchar_t c) { return c < 0x80; }))
        {
            for (const wchar_t c : reported_wide)
                reported += static_cast<char>(c);
        }
        else if (const char* narrow = std::setlocale(LC_CTYPE, nullptr))
            reported = narrow;   // the last resort below; no spelling of it reads back everywhere
    }
    const wchar_t* bcp47_p = ___lc_locale_name_func()[LC_CTYPE];
    const std::wstring bcp47 = bcp47_p ? bcp47_p : L"";
    const unsigned int cp = ___lc_codepage_func();

    const auto reads_back = [&](const std::string& candidate) {
        if (candidate.empty() || !std::ranges::all_of(candidate, ascii))
            return false;
        std::wstring wide;
        for (const char c : candidate)
            wide += static_cast<wchar_t>(c);
        if (!_wsetlocale(LC_CTYPE, wide.c_str()))
            return false;
        const wchar_t* now = ___lc_locale_name_func()[LC_CTYPE];
        return ___lc_codepage_func() == cp && bcp47 == (now ? now : L"");
    };
    if (reads_back(reported))
        return reported;
    if (const std::string_view given_name = given; !given_name.starts_with("LC_"))
    {
        // Byte for byte the wide core: an ASCII name, as reads_back only takes, widens so.
        const std::string core(given_name.substr(0, given_name.find(',')));
        if (reads_back(core))
            return core;
    }
    std::string from_bcp47;
    for (const wchar_t c : bcp47)
        from_bcp47 += static_cast<char>(c);   // BCP-47 names are ASCII
    if (cp == 65001U)
        from_bcp47 += ".utf8";
    return reads_back(from_bcp47) ? from_bcp47 : reported;
}

// A locale with all categories from name; null if the CRT rejects it, if name is a composite
// name leaving a category out or giving one the CRT does not know, if the CRT sets a simple
// name for some categories only (LC_CTYPE refuses code pages such as 10001 or 50220 that the
// other categories take, and an allocation failing partway leaves the rest as they were), if
// the calling thread's code page does not allow its bytes, or if a simple name, or a category's
// name in a composite one, has a shape the CRT's own names do not (see
// clocale_simple_name_core). The name is widened once, as the CRT would widen it here, and used
// wide from then on. Throws only std::bad_alloc, among others when the calling thread, in
// per-thread mode, cannot be put back in full.
inline clocale_handle clocale_create(const char* name)
{
    windows_clocale_ptr res(std::make_unique<windows_clocale>().release());
    const std::optional<std::wstring> wide = clocale_widen_name(name);
    if (!wide)
        return nullptr;
    const bool composite = clocale_is_composite(*wide);
    // A simple name reaches the CRT without its modifier, and only in a shape the CRT's own
    // names have; clocale_composite_name_ok does the same for each category's name.
    const std::optional<std::wstring_view> core = composite ? std::optional<std::wstring_view>(*wide)
                                                            : clocale_simple_name_core(*wide);
    if (!core)
        return nullptr;
    const clocale_saved old = clocale_enter_thread_mode();
    try
    {
        // A composite name is set by the check, a category at a time, and never handed to the
        // CRT's parser of composite names: it ends the process on a value of 131 characters or
        // more, which setlocale takes for a category alone. The name read back is the CRT's own.
        const wchar_t* all = nullptr;
        if (clocale_composite_name_ok(*wide)
            && (composite || _wsetlocale(LC_ALL, std::wstring(*core).c_str())))
        {
            // Set, so a query giving null failed to allocate, as in clocale_enter_thread_mode.
            all = _wsetlocale(LC_ALL, nullptr);
            if (all == nullptr)
                throw std::bad_alloc();
        }
        // A simple name set for some categories only reads back composite: rejected.
        if (all && (composite || !clocale_is_composite(all)))
        {
            res->all_name = all;   // copied before the next setlocale reuses the buffer
            // The thread's locale as it stands, every category set and checked by the name read
            // back. _wcreate_locale would parse the name again, and an allocation failing partway
            // there leaves a category "C" with the name and nothing else to tell.
            res->loc = _get_current_locale();
            if (res->loc == nullptr)
                throw std::bad_alloc();
            if (const wchar_t* bcp47 = ___lc_locale_name_func()[LC_CTYPE])
                res->ctype_bcp47 = bcp47;
            if (const wchar_t* bcp47 = ___lc_locale_name_func()[LC_COLLATE])
                res->collate_bcp47 = bcp47;
            res->ctype_cp   = ___lc_codepage_func();
            res->collate_cp = ___lc_collate_cp_func();
            res->ctype_name = clocale_readable_ctype_name(name);
            if (const wchar_t* bcp47 = ___lc_locale_name_func()[LC_TIME])
            {
                res->time_bcp47 = bcp47;
                // No ___lc_*_func reports LC_TIME's code page: let LC_CTYPE take LC_TIME's name.
                // clocale_restore below puts LC_CTYPE back. The name is the wide one, as in
                // clocale_saved; null means the CRT failed to allocate, as there.
                const wchar_t* queried = _wsetlocale(LC_TIME, nullptr);
                if (queried == nullptr)
                    throw std::bad_alloc();
                const std::wstring time_name = queried;   // copied before setlocale reuses the buffer
                // LC_CTYPE refuses code pages LC_TIME takes (10001, 50220, 52936, 55000, 57006, ...).
                // The name read back ends in the code page the CRT went by, the one strftime
                // narrows with; only a name without one gets LC_CTYPE's.
                if (_wsetlocale(LC_CTYPE, time_name.c_str()))
                    res->time_cp = ___lc_codepage_func();
                else
                    res->time_cp = clocale_code_page_of(time_name).value_or(res->ctype_cp);
            }
        }
    }
    catch (...)
    {
        clocale_restore(old);
        throw;
    }
    // A thread left on a mixed locale has to hear of it, and only an exception can tell it.
    if (!clocale_restore(old))
        throw std::bad_alloc();
    return res->loc ? res.release() : nullptr;
}

// An independent copy of loc; null on failure. Throws only std::bad_alloc, among others when
// the calling thread, in per-thread mode, cannot be put back in full. A _locale_t cannot be
// copied, and _wcreate_locale from the kept name may set some categories only (see
// clocale_create), so the thread switches to loc for a moment and its locale is taken as
// clocale_create takes it.
inline clocale_handle clocale_duplicate(clocale_handle loc)
{
    windows_clocale_ptr res(std::make_unique<windows_clocale>(
        windows_clocale{.all_name = loc->all_name, .ctype_name = loc->ctype_name,
                        .ctype_bcp47 = loc->ctype_bcp47, .collate_bcp47 = loc->collate_bcp47,
                        .time_bcp47 = loc->time_bcp47, .ctype_cp = loc->ctype_cp,
                        .collate_cp = loc->collate_cp, .time_cp = loc->time_cp}).release());
    const clocale_saved old = clocale_enter_thread_mode();
    try
    {
        if (clocale_switch_to(*loc))
        {
            res->loc = _get_current_locale();
            if (res->loc == nullptr)
                throw std::bad_alloc();
        }
    }
    catch (...)
    {
        clocale_restore(old);
        throw;
    }
    if (!clocale_restore(old))
        throw std::bad_alloc();
    return res->loc ? res.release() : nullptr;
}

inline void clocale_release(clocale_handle loc) noexcept
{
    // Owned since clocale_create / clocale_duplicate released it.
    const windows_clocale_ptr owned(loc);
}

// The name of loc's LC_CTYPE category, asked once, when clocale_wrapper builds loc from
// requested: the one clocale_create picked, requested among the candidates. "POSIX" is not
// a name the CRT knows, so no locale has it.
inline std::string clocale_ctype_name(clocale_handle loc, const char* /*requested*/)
{
    return loc->ctype_name;
}

// Whether loc's LC_CTYPE code page is UTF-8 (65001, CP_UTF8).
inline bool clocale_ctype_is_utf8(clocale_handle loc) noexcept
{
    return loc->ctype_cp == 65001U;
}

// Makes loc the calling thread's locale. Throws io_error, with nothing changed, if
// setlocale refuses the switch or makes it for some categories only, as it does when an
// allocation fails partway; std::bad_alloc if putting the thread back then fails partway
// too, which leaves a thread that was in per-thread mode on a mixed locale.
inline clocale_saved clocale_use(clocale_handle loc)
{
    clocale_saved old = clocale_enter_thread_mode();
    if (!clocale_switch_to(*loc))
    {
        if (!clocale_restore(old))
            throw std::bad_alloc();
        throw io_error("clocale_user: setlocale rejected " + loc->ctype_name);
    }
    return old;
}

// The locale setlocale(category, "") gives: the user's default locale with the ANSI code
// page, the same for every category since the UCRT reads no environment variable for it.
// Named as ctype_name() names LC_CTYPE, so that the CRT takes the name back; "C" if the CRT
// refuses. "" gives every category the same name, so one read back composite is the CRT
// failing to allocate partway, and LC_CTYPE may still be the thread's own: std::bad_alloc.
// Only this thread's locale is touched, and it is put back; std::bad_alloc too if that fails
// partway for a thread in per-thread mode.
inline std::string clocale_native_name(int /*category*/)
{
    const clocale_saved old = clocale_enter_thread_mode();
    std::string res;
    try
    {
        if (const wchar_t* set = _wsetlocale(LC_ALL, L""))
        {
            if (clocale_is_composite(set))
                throw std::bad_alloc();
            res = clocale_readable_ctype_name("");
        }
    }
    catch (...)
    {
        clocale_restore(old);
        throw;
    }
    if (!clocale_restore(old))
        throw std::bad_alloc();
    return res.empty() ? "C" : res;
}
}
