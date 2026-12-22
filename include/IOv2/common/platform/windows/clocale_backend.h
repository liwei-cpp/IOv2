// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file clocale_backend.h
 * @lang{ZH}
 * `clocale_wrapper` 的 Windows（UCRT）后端。
 *
 * UCRT 的 `_locale_t` 报不出名字，也没有 `uselocale`。于是本后端在创建时把名字解析成具体名字
 * 并保存下来。构造在调用线程上用 `_wcreate_locale` 完成：它不改任何线程的 locale，也不起线程，
 * 持有加载器锁时同样可用。构造所需的信息（各类别的 NLS 名、代码页、读回的名字）从 `_locale_t`
 * 指向的 UCRT 内部结构 `__crt_locale_data` 读出（`clocale_ucrt_data`）。这个结构没有公开，但从
 * Windows SDK 10.0.10240 到 10.0.26100，UCRT 源码里的布局都一样；每个进程第一次构造时核对一次
 * （`clocale_check_layout`），不符就抛 `io_error`。Wine 自带的 `ucrtbase.dll` 布局不同，会被拒绝；
 * 静态链接 UCRT（`/MT`）的程序在 Wine 下跑的是 UCRT 自己的代码，不受影响。对象建好后不再改变，
 * 复制只是共享它、计数加一。
 *
 * `clocale_user` 临时切换线程 locale：让本线程进入 `_ENABLE_PER_THREAD_LOCALE` 模式后
 * `_wsetlocale`，此时它只改本线程，全局 locale 与其他线程不受影响，用完即恢复。恢复线程查读回的
 * 名字，原在 per-thread 模式的线程恢复不完整时抛 `std::bad_alloc`（析构除外）。
 *
 * 保存的名字须在任何线程里都切得回同一个 locale。CRT 读回的名字不一定做得到：UCRT 按线程记着
 * 上一次解析的名字及其读回名，再交进其中任一个时不重新解析，于是有的读回名只在刚解析过它的线程
 * 里收得回（真机上 `English_St Helena, Ascension, Tristan da Cunha.1252`、`Edo_Nigeria.1252` 等，
 * 换个线程即被拒绝），有的重新解析成了另一个 locale（`ZZZ_TGO` 读回 `Ewe_Togo.utf8`，重新解析得
 * 英文数据）。所以 `clocale_settle` 先让 CRT 解析一个别的名字冲掉这份记忆
 * （`clocale_forget_parsed`，同样只是 `_wcreate_locale`），再用 `_wcreate_locale` 解析候选名，看是否
 * 得到同一个 locale（`clocale_identity`：各类别的 NLS 名与代码页），依次试 CRT 的读回名、调用方的
 * 名字、BCP-47 写法（`clocale_bcp47_spelling`），都不行就拒绝构造。`ctype_name()` 的名字同样挑选。
 * 解析调用方的名字之前也先冲掉，同一个名字在哪个线程里构造都得到同一个 locale。冲掉的是调用线程的
 * 这份记忆，与调用方自己调 `_wcreate_locale` 或 `setlocale` 时一样。`clocale_user` 切换与恢复不成时
 * 冲掉再试一次（`clocale_forget`，在线程上）。原在 per-thread 模式的线程，其名字按原样恢复不了时
 * 改用 BCP-47 写法恢复；两者都不行的（名字只在本线程收得回，代码页又非 ANSI 默认或 UTF-8）就恢复
 * 不了。所以调用线程已在 per-thread 模式时，`clocale_user` 先在一个自己的线程上确认它恢复得了
 * （`clocale_can_put_back`，每线程记住最近几个答案），恢复不了时抛 `io_error`，线程不动。此后恢复
 * 不完整只可能出自 CRT 内部分配失败。
 *
 * CRT 内部分配失败由 errno 判别：UCRT 每次分配失败都把 errno 设成 `ENOMEM`，`_wsetlocale` 事后
 * 不清掉。这样的一次调用可能返回空指针，可能只设上部分类别，也可能各类别都设上了、读回名一切
 * 正常而某类别的 NLS 数据是空的，单看结果分不出来；`_wcreate_locale` 用的是同一套代码。所以本后端
 * 只经 `clocale_crt_set` 调 `_wsetlocale`、只经 `clocale_crt_create` 调 `_wcreate_locale`：调用后
 * errno 为 `ENOMEM` 即抛 `std::bad_alloc`，不论返回了什么，于是空指针只表示 CRT 拒绝这个名字。
 * errno 按线程各有一份，调用方的 errno 原样还回。分配失败若发生在 Windows NLS 函数内部（走系统堆，
 * 不经 UCRT），errno 不变，仍查不出来。
 *
 * 保存的是宽字符名字，原因见 `clocale_saved`；窄的 `_create_locale` 还拒绝长于 130 个字符的
 * 名字，两三个类别不同的复合名字就超过了。复合名字（`"LC_COLLATE=…;LC_CTYPE=…"`）须五个类别
 * 各给一次、每个都是 CRT 认得的名字，否则拒绝：`setlocale` 自己只要有一个类别认得就接受，缺的
 * 和不认得的类别沿用线程原来的 locale。交给 CRT 的是按 `clocale_categories` 顺序重新拼成的复合
 * 名字；某个类别的名字达到 131 个字符的也拒绝，CRT 解析复合名字时会因此终止进程（Windows 自己的
 * 名字没有一段超过 38 个字符）。`ctype_name()` 报的 `LC_CTYPE` 名字是窄的，由
 * `clocale_pick_ctype_name` 选一个 CRT 读得回、合乎 `clocale_simple_name_core` 的写法，而且只选
 * 纯 ASCII 的：CRT 按调用线程的代码页把窄名字转成宽字符，含非 ASCII 字符的名字（如
 * `Norwegian Bokmål_Norway`）换一个代码页的线程就不认，甚至被当作无效参数而终止进程；四个候选
 * （读回名、调用方的名字、BCP-47 写法、三字母缩写写法）都不成的 locale 拒绝构造。同样的
 * 道理，调用方给的窄名字一进来就由 `clocale_widen_name` 照 CRT 的转法转成宽字符，该代码页下不
 * 合法的字节序列在这里拒绝，此后只用宽名字；只有纯 ASCII 的名字例外，不论线程代码页都按 ASCII
 * 逐字节加宽（与 CRT 只在 EBCDIC 代码页下不同）。
 *
 * 解析时还一并保存 `LC_CTYPE` 与 `LC_COLLATE` 的 BCP-47 名字（如 `en-US`，取自内部结构的
 * `locale_name`，即 `___lc_locale_name_func` 报的那一份），供 facet 后端调用 `LCMapStringEx`、
 * `CompareStringEx` 等以名字定 locale 的 NLS 函数；`"C"` locale 没有此名字。`LC_COLLATE` 的
 * 代码页也一并保存，`collate` 后端用它把窄字符串转成 UTF-16。`LC_CTYPE` 的代码页同样保存，用来
 * 回答该 locale 的编码是否为 UTF-8。`LC_TIME` 的 BCP-47 名字与代码页供 `timeio` 后端读 NLS 的
 * 日期时间数据并窄化；代码页取自内部结构的 `lc_time_cp`，即 `strftime` 窄化所用的那个，它可以是
 * `LC_CTYPE` 不接受的代码页。没有 NLS 名字的类别（`"C"`）代码页记作 0。
 *
 * `clocale_native_name` 供 `ori_facet_buf` 解析初始 locale：取 `_wcreate_locale(LC_ALL, L"")`
 * 的结果，即 `setlocale(LC_ALL, "")` 会得到的用户缺省 locale 加 ANSI 代码页（UCRT 不读环境变量，
 * 各类别都一样），名字的写法与 `ctype_name()` 相同。它同样不改线程、不起线程。
 * @endif
 * @lang{EN}
 * Windows (UCRT) backend of `clocale_wrapper`.
 *
 * A UCRT `_locale_t` cannot report its name, and there is no `uselocale`. So this backend
 * resolves the name when the locale is created and keeps it. A locale is built on the calling
 * thread by `_wcreate_locale`, which changes no thread's locale and starts no thread, so it can
 * be built under the loader lock too. What building it needs (each category's NLS name, the
 * code pages, the names read back) is read from the UCRT's internal `__crt_locale_data` that the
 * `_locale_t` points to (`clocale_ucrt_data`): undocumented, but laid out the same in the UCRT
 * sources of every Windows SDK from 10.0.10240 to 10.0.26100, and checked once per process, at
 * the first construction (`clocale_check_layout`), which throws `io_error` if it does not match.
 * Wine's own `ucrtbase.dll` lays it out otherwise and is refused; a program linking the UCRT
 * statically (`/MT`) runs the UCRT's own code under Wine and is not. A locale never changes once
 * built, and a copy shares it, counted once more.
 *
 * `clocale_user` switches the thread's locale for a while: it puts the thread in
 * `_ENABLE_PER_THREAD_LOCALE` mode and calls `_wsetlocale`, which in that mode changes this
 * thread alone, leaving the global locale and other threads untouched, and puts it back
 * afterwards. Putting the thread back checks the name read back, and throws `std::bad_alloc`
 * (but in a destructor) when a thread that was in per-thread mode is not put back in full.
 *
 * The name kept has to switch any thread to the same locale. The name the CRT reads back need
 * not: the UCRT remembers, per thread, the last name it parsed and the name it read back for it,
 * and takes either again without parsing, so some names read back only in the thread that has
 * just parsed them (on Windows `English_St Helena, Ascension, Tristan da Cunha.1252`,
 * `Edo_Nigeria.1252` and others, refused in another thread), and some parse afresh into
 * another locale (`ZZZ_TGO` reads back as `Ewe_Togo.utf8`, which parses into English data). So
 * `clocale_settle` has the CRT parse another name first, which makes it forget
 * (`clocale_forget_parsed`, a `_wcreate_locale` as well), then parses a candidate with
 * `_wcreate_locale` and checks that the locale is the same (`clocale_identity`: each category's
 * NLS name and code page), trying the CRT's name, the caller's and a BCP-47 spelling
 * (`clocale_bcp47_spelling`) in turn, and the locale is refused if none does. The name
 * `ctype_name()` reports is picked the same way. The caller's name, too, is parsed after the
 * CRT is made to forget, so that a name builds the same locale in every thread. What is
 * forgotten is the calling thread's memory, as when the caller calls `_wcreate_locale` or
 * `setlocale` itself. A switch or a restore by `clocale_user` that does not go through is tried
 * once more after forgetting (`clocale_forget`, on the thread). A thread that was in per-thread
 * mode, whose name does not put it back, is put back by a BCP-47 spelling; one where neither
 * does (a name taken back only in the thread, and a code page neither the ANSI one nor UTF-8)
 * cannot be put back. So when the calling thread is in per-thread mode already, `clocale_user`
 * first makes sure, on a thread of its own, that it can be put back (`clocale_can_put_back`, the
 * last few answers kept per thread), and throws `io_error`, the thread left alone, if not. A
 * restore is then incomplete only when an allocation fails inside the CRT.
 *
 * An allocation failing inside the CRT is told by errno: the UCRT sets it to `ENOMEM` whenever
 * one fails, and `_wsetlocale` does not clear it afterwards. Such a call may have returned null,
 * set some categories only, or set every one with a category's NLS data missing while the name
 * reads back as if all went well, and the result alone does not tell; `_wcreate_locale` runs the
 * same code. So this backend calls `_wsetlocale` through `clocale_crt_set` alone, and
 * `_wcreate_locale` through `clocale_crt_create` alone, which throw `std::bad_alloc` on `ENOMEM`
 * whatever the call returned, and null then means the CRT refusing the name and nothing else.
 * errno is per thread, and the caller's is left as it was. An allocation failing inside the
 * Windows NLS functions (on the system heap, not the UCRT's) leaves errno alone and still goes
 * untold.
 *
 * The name kept is the wide one, for the reason given at `clocale_saved`; the narrow
 * `_create_locale` also rejects names longer than 130 characters, which a composite name
 * with two or three categories apart already is. A composite name (`"LC_COLLATE=...;
 * LC_CTYPE=..."`, told by its `LC_` at the start as the CRT tells it, a single `;` allowed at
 * the end) has to give each of the five categories once, each a name the CRT knows, or it is
 * rejected: `setlocale` itself takes one as soon as a single category is known, and leaves
 * the missing and unknown ones as the thread had them. The CRT is handed a composite name put
 * together again in the order of `clocale_categories`; one where a category's name has 131
 * characters or more is refused as well, as the CRT's parser of composite names ends the process
 * on it (no part of a Windows name is longer than 38). The `LC_CTYPE` name that `ctype_name()`
 * reports is narrow, spelled the way `clocale_pick_ctype_name` picks so that the CRT takes it
 * back and `clocale_simple_name_core` lets it through, and in ASCII only: the CRT widens a
 * narrow name with the calling thread's code page, so a name with non-ASCII characters
 * (`Norwegian Bokmål_Norway`) names no locale in a thread of another code page, or is even taken
 * for an invalid parameter that ends the process; a locale none of the four candidates (the name
 * read back, the caller's name, the BCP-47 spelling and the three-letter abbreviated one) names
 * is refused. For the same reason a narrow name the caller gives is widened on the way in by
 * `clocale_widen_name`, as the CRT would widen it, a byte sequence that code page does not allow
 * refused there, and the name used wide from then on; only an ASCII name is read as ASCII, byte
 * for byte, whatever the thread's code page (which differs from the CRT in an EBCDIC code page
 * alone).
 *
 * Resolving also keeps the BCP-47 names of `LC_CTYPE` and `LC_COLLATE` (`en-US`, say, from the
 * internal `locale_name`, which `___lc_locale_name_func` reports), for facet backends calling
 * `LCMapStringEx`, `CompareStringEx` and the other NLS functions that take a locale by name; the
 * `"C"` locale has no such name. It keeps the code page of `LC_COLLATE` as well, which the
 * `collate` backend converts narrow strings to UTF-16 with, and the code page of `LC_CTYPE`,
 * which answers whether the locale's encoding is UTF-8. The BCP-47 name and the code page of
 * `LC_TIME` are for the `timeio` backend, which reads NLS's date and time data and narrows it;
 * the code page is the internal `lc_time_cp`, the one `strftime` narrows with, which may be one
 * `LC_CTYPE` refuses. A category with no NLS name (`"C"`) has code page 0.
 *
 * `clocale_native_name` is for `ori_facet_buf`'s initial locales: what `_wcreate_locale(LC_ALL,
 * L"")` gives, as `setlocale(LC_ALL, "")` would -- the user's default locale with the ANSI code
 * page (the UCRT reads no environment variable, so every category is the same) -- spelled as
 * `ctype_name()` is. It too switches no thread and starts none.
 * @endif
 */

#pragma once

#include <IOv2/common/defs.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <climits>
#include <clocale>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <initializer_list>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace IOv2::detail
{
// Declared as <windows.h> declares it, without including it; the same redeclaration as the
// facet layer's nls_api.h, which common/ cannot include.
extern "C" __declspec(dllimport) int __stdcall MultiByteToWideChar(unsigned int CodePage, unsigned long dwFlags,
                                                                   const char* lpMultiByteStr, int cbMultiByte,
                                                                   wchar_t* lpWideCharStr, int cchWideChar);
extern "C" __declspec(dllimport) int __stdcall GetLocaleInfoEx(const wchar_t* lpLocaleName, unsigned long LCType,
                                                               wchar_t* lpLCData, int cchData);

// The five categories, in the order the CRT names them in a composite name.
inline constexpr std::array<std::pair<std::wstring_view, int>, 5> clocale_categories{{
    {L"LC_COLLATE", LC_COLLATE}, {L"LC_CTYPE", LC_CTYPE}, {L"LC_MONETARY", LC_MONETARY},
    {L"LC_NUMERIC", LC_NUMERIC}, {L"LC_TIME", LC_TIME}}};

// category's place in clocale_categories.
inline constexpr std::size_t clocale_category_index(int category) noexcept
{
    std::size_t i = 0;
    while (i < clocale_categories.size() && clocale_categories[i].second != category)
        ++i;
    return i;
}

// Which locale the thread is in, as far as the CRT tells: each category's NLS name (in the order
// of clocale_categories; empty for "C") and the code pages of LC_CTYPE and LC_COLLATE. Two
// settings giving the same are the same locale here. Read with clocale_identify, compared
// with clocale_is.
struct clocale_identity
{
    std::array<std::wstring, clocale_categories.size()> nls;
    unsigned int ctype_cp = 0;
    unsigned int collate_cp = 0;

    bool operator==(const clocale_identity&) const = default;
};

inline clocale_identity clocale_identify()
{
    clocale_identity res;
    for (std::size_t i = 0; i < clocale_categories.size(); ++i)
        if (const wchar_t* nls = ___lc_locale_name_func()[clocale_categories[i].second])
            res.nls[i] = nls;
    res.ctype_cp   = ___lc_codepage_func();
    res.collate_cp = ___lc_collate_cp_func();
    return res;
}

// Whether a locale whose categories have the NLS names nls (indexed by LC_* constant; null for
// none) and the code pages ctype_cp and collate_cp is id, in category (LC_ALL: in all of them;
// others: one of the five). NLS names compare with '-' and '_' alike: for a name NLS does not
// know, such as "Ewe_Togo" (which the CRT takes, with English data), the CRT makes one up,
// "Ewe-Togo" or "Ewe_Togo" as the thread's history has it.
inline bool clocale_same(const clocale_identity& id, int category, const wchar_t* const* nls, unsigned int ctype_cp,
                         unsigned int collate_cp) noexcept
{
    const auto same_nls = [](wchar_t a, wchar_t b) {
        return a == b || ((a == L'-' || a == L'_') && (b == L'-' || b == L'_'));
    };
    for (std::size_t i = 0; i < clocale_categories.size(); ++i)
    {
        const int cat = clocale_categories[i].second;
        if (category != LC_ALL && category != cat)
            continue;
        const wchar_t* name = nls[cat];   // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic): the CRT's array
        if (!std::ranges::equal(std::wstring_view(id.nls[i]), std::wstring_view(name ? name : L""), same_nls))
            return false;
    }
    const bool ctype   = category == LC_ALL || category == LC_CTYPE;
    const bool collate = category == LC_ALL || category == LC_COLLATE;
    return (!ctype || ctype_cp == id.ctype_cp) && (!collate || collate_cp == id.collate_cp);
}

// Whether the thread is in id, in category (see clocale_same).
inline bool clocale_is(const clocale_identity& id, int category) noexcept
{
    return clocale_same(id, category, ___lc_locale_name_func(), ___lc_codepage_func(), ___lc_collate_cp_func());
}

// A locale, never changed once built, shared by the wrappers copied from the one that built it:
// clocale_duplicate counts one more, clocale_release one less, and the last frees it.
struct windows_clocale
{
    std::atomic<long> refs{1};
    _locale_t    loc = nullptr;
    std::wstring all_name;        // set as LC_ALL, from any thread, it gives the locale (see clocale_settle)
    std::wstring all_read_back;   // _wsetlocale(LC_ALL) reads back after all_name is set
    clocale_identity id;          // the locale all_name gives
    std::string  ctype_name;   // LC_CTYPE's name as the CRT takes it back: what ctype_name() reports
    // For a "Language_Country" name the CRT may report a neutral name ("es", not "es-ES"): parsed
    // afresh, as clocale_create has it parsed, "Spanish_Spain.1252" gives "es", taken from the
    // CRT's memory of "ESN_ESP" (see clocale_settle) "es-ES". NLS gives a neutral the data of its
    // default specific locale, the one the CRT matched by country, so the results do not change.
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
    // Only for a thread that was in per-thread mode: one back in global mode follows the
    // global locale again, whatever its own was.
    std::wstring     name;   // the CRT's reading of LC_ALL
    clocale_identity id;     // the locale name is to give
};

inline std::wstring clocale_bcp47_spelling(const clocale_identity& id, std::wstring_view all_read_back, int category);

// _wsetlocale, the one way this backend reaches it. The UCRT sets errno to ENOMEM whenever an
// allocation fails inside it, and a setlocale during which one did may have returned null, set
// some categories only, or set every one with a category's NLS data missing while it reads back
// as if all went well; nothing else tells these apart. So such a call is std::bad_alloc, whatever
// it returned, and from here on null is the CRT refusing the name and nothing else. A query
// (name null) giving null failed to allocate too. errno is per thread in the UCRT, and is left
// as the caller had it.
inline const wchar_t* clocale_crt_set(int category, const wchar_t* name)
{
    const int saved = errno;
    errno = 0;
    const wchar_t* res = _wsetlocale(category, name);
    const bool failed_to_allocate = errno == ENOMEM || (name == nullptr && res == nullptr);
    errno = saved;
    if (failed_to_allocate)
        throw std::bad_alloc();
    return res;
}

// Readies category (LC_ALL, or one category) of this thread for a name to be set afresh: makes
// the CRT forget the name it last parsed there, by setting "en-US", a name every Windows has (see
// clocale_settle), then sets "C". "C" goes past that memory, so forgetting holds; and the CRT
// does not build again a category that already has the name it is given, so from "C" the next
// name builds every category it names, whatever state the thread was in. std::bad_alloc if the
// CRT fails to allocate.
inline void clocale_forget(int category)
{
    if (clocale_crt_set(category, L"en-US") == nullptr || clocale_crt_set(category, L"C") == nullptr)
        throw std::bad_alloc();   // not seen: every Windows has "en-US", and "C"
}

// Puts this thread in per-thread locale mode, where setlocale changes this thread alone,
// and returns what clocale_restore needs to undo it.
inline clocale_saved clocale_enter_thread_mode()
{
    clocale_saved res;
    res.mode = _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
    if (res.mode != _ENABLE_PER_THREAD_LOCALE)
        return res;
    try
    {
        // Even a query allocates inside the CRT (clocale_crt_set).
        res.name = clocale_crt_set(LC_ALL, nullptr);
        res.id   = clocale_identify();
    }
    catch (...)
    {
        _configthreadlocale(res.mode);
        throw;
    }
    return res;
}

// Puts the calling thread, in per-thread mode, in the locale id, which the CRT read back as
// name, and says whether it did. Sets name, and if that does not give the locale, sets it again
// with the CRT made to parse it afresh: the name may have come from the CRT's memory of another
// one, which another thread would not take, or the CRT's memory may give another locale for it
// (see clocale_settle). Then, failing that, sets the BCP-47 spelling of the locale, the name the
// thread reads back then being that one. A thread where the CRT has parsed no name tries the
// same as the second and third step: clocale_can_put_back asks one. Says which step did it.
enum class clocale_put_back_by : unsigned char
{
    none,       // the thread is not in the locale
    name,       // in it, and reads back name
    stand_in,   // in it, and reads back the BCP-47 spelling
};

// std::bad_alloc if the CRT fails to allocate on the way, which can leave the thread on a mixed
// locale: none is an answer about the locale, never about memory, so that clocale_can_put_back
// may keep it.
inline clocale_put_back_by clocale_put_back(const std::wstring& name, const clocale_identity& id)
{
    const auto set = [&](const wchar_t* spelling, bool read_back_too) {
        const wchar_t* now = clocale_crt_set(LC_ALL, spelling);
        return now != nullptr && (!read_back_too || name == now) && clocale_is(id, LC_ALL);
    };
    if (set(name.c_str(), true))
        return clocale_put_back_by::name;
    clocale_forget(LC_ALL);
    if (set(name.c_str(), true))
        return clocale_put_back_by::name;
    const std::wstring stand_in = clocale_bcp47_spelling(id, name, LC_ALL);
    if (stand_in.empty())
        return clocale_put_back_by::none;
    clocale_forget(LC_ALL);
    return set(stand_in.c_str(), false) ? clocale_put_back_by::stand_in : clocale_put_back_by::none;
}

// Puts back the thread locale and mode clocale_use (or clocale_enter_thread_mode) replaced.
// A thread going back to global mode follows the global locale again, so it is back in full.
// A thread that was in per-thread mode is put back by clocale_put_back, which clocale_use has
// made sure can do it: by its name, or at least by a stand-in where exact is false.
// std::bad_alloc if it is not back so; only the CRT failing to allocate keeps it from that, and
// may leave it on a mixed locale.
inline void clocale_put_back_or_throw(const clocale_saved& old, bool exact)
{
    if (old.mode != _ENABLE_PER_THREAD_LOCALE)
    {
        _configthreadlocale(old.mode);
        return;
    }
    const clocale_put_back_by by = clocale_put_back(old.name, old.id);
    if (by == clocale_put_back_by::none || (exact && by != clocale_put_back_by::name))
        throw std::bad_alloc();
}

// clocale_put_back_or_throw, a stand-in allowed, for clocale_user's destructor, which has nobody
// to tell: says whether the thread is back. An allocation failing inside the CRT is tried past
// once more.
inline bool clocale_restore(const clocale_saved& old) noexcept
{
    for (int attempt = 0; attempt < 2; ++attempt)
        try
        {
            clocale_put_back_or_throw(old, false);
            return true;
        }
        catch (...)   // NOLINT(bugprone-empty-catch): std::bad_alloc, tried again
        {
        }
    return false;
}

// Sets every category of the calling thread, in per-thread mode, to loc's, and says whether
// that went through in full: the name read back is the one clocale_settle saw, and the locale
// the one it checked. If the CRT's memory of the last name it parsed in this thread gives
// another locale for the name (see clocale_settle), the name is set again, parsed afresh.
// std::bad_alloc if the CRT fails to allocate, which can leave the thread on a mixed locale.
inline bool clocale_switch_to(const windows_clocale& loc)
{
    const auto set = [&] {
        const wchar_t* now = clocale_crt_set(LC_ALL, loc.all_name.c_str());
        return now != nullptr && loc.all_read_back == now && clocale_is(loc.id, LC_ALL);
    };
    if (set())
        return true;
    clocale_forget(LC_ALL);
    return set();
}

// f() run on a thread of its own, which starts in global locale mode, where the CRT has parsed
// no name; what it returns or throws is handed back. A thread that cannot be started is
// std::bad_alloc, the resources it would take being memory and the like. One that starts but
// cannot have its per-thread CRT data allocated ends the process, by the CRT's doing (vcruntime's
// at its first throw; under Wine also at its very first allocation): nothing here can catch it.
template <class F>
auto clocale_on_own_thread(F f) -> decltype(f())
{
    std::optional<decltype(f())> res;
    std::exception_ptr error;
    try
    {
        std::thread([&] {
            try
            {
                res.emplace(f());
            }
            catch (...)
            {
                error = std::current_exception();
            }
        }).join();
    }
    catch (const std::system_error&)
    {
        throw std::bad_alloc();
    }
    if (!res)   // f threw: its exception is the one to hand back
        std::rethrow_exception(error);
    return std::move(*res);
}

// How clocale_put_back puts a thread back in the locale id, which the CRT reads back as name,
// once it has been switched away, if it does: asked of a thread of its own, where the CRT has
// parsed no name, which tries what a thread whose CRT remembers another name does. The answers
// for the last few locales asked about are kept per thread, so that a thread's own locale, and
// the locales of guards nesting others, cost a thread once.
//
// The main thread's thread_local objects are destroyed before its static ones, whose
// destructors may still switch locales or convert wide characters. So the answers are not
// touched once destroyed: a flag with nothing to destroy says so, and the thread asks anew.
inline clocale_put_back_by clocale_can_put_back(const std::wstring& name, const clocale_identity& id)
{
    struct answer
    {
        std::wstring        name;
        clocale_identity    id;
        clocale_put_back_by yes = clocale_put_back_by::none;
    };
    static thread_local bool answers_gone = false;
    struct answer_list
    {
        std::vector<answer> list;   // the latest last
        answer_list() = default;
        answer_list(const answer_list&) = delete;
        answer_list& operator=(const answer_list&) = delete;
        ~answer_list() { answers_gone = true; }
    };
    const auto ask = [&] {
        return clocale_on_own_thread([&] {
            _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
            return clocale_put_back(name, id);
        });
    };
    if (answers_gone)
        return ask();

    constexpr std::size_t kept = 8;
    static thread_local answer_list answers;
    auto& list = answers.list;
    const auto it = std::ranges::find_if(list, [&](const answer& a) { return a.name == name && a.id == id; });
    if (it != list.end())
    {
        std::rotate(it, it + 1, list.end());
        return list.back().yes;
    }
    const clocale_put_back_by yes = ask();
    if (list.size() == kept)
        list.erase(list.begin());
    list.push_back(answer{.name = name, .id = id, .yes = yes});
    return yes;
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

// The UCRT's __crt_locale_data, which a _locale_t's locinfo points to: undocumented, laid out the
// same in every Windows SDK's UCRT sources from 10.0.10240 (2015) to 10.0.26100
// (corecrt_internal.h), and checked once per process (clocale_check_layout). Only read, by
// copy. Wine's own ucrtbase.dll lays it out otherwise, which the check refuses; a program
// linking the UCRT statically (/MT) runs the UCRT's own code under Wine as well.
struct clocale_ucrt_category
{
    char*    locale;
    wchar_t* wlocale;   // the name the category reads back as
    long*    refcount;
    long*    wrefcount;
};

struct clocale_ucrt_data
{
    __crt_locale_data_public pub;   // _locale_lc_codepage: LC_CTYPE's code page
    long                     refcount;
    unsigned int             lc_collate_cp;
    unsigned int             lc_time_cp;
    int                      lc_clike;
    std::array<clocale_ucrt_category, 6> lc_category;   // indexed by LC_*; LC_ALL's name null
                                                        // unless the categories differ
    long*                    lconv_intl_refcount;
    long*                    lconv_num_refcount;
    long*                    lconv_mon_refcount;
    struct lconv*            lconv_data;
    long*                    ctype1_refcount;
    unsigned short*          ctype1;
    const unsigned char*     pclmap;
    const unsigned char*     pcumap;
    const void*              lc_time_curr;
    std::array<wchar_t*, 6>  locale_name;   // indexed by LC_*: the NLS name, null for "C"
};

// loc's data, copied: memcpy, as the CRT's type is not this one.
inline clocale_ucrt_data clocale_data_of(_locale_t loc) noexcept
{
    clocale_ucrt_data res{};
    std::memcpy(&res, loc->locinfo, sizeof res);
    return res;
}

// Which locale data is (see clocale_identity).
inline clocale_identity clocale_identity_of(const clocale_ucrt_data& data)
{
    clocale_identity res;
    for (std::size_t i = 0; i < clocale_categories.size(); ++i)
        if (const wchar_t* nls = data.locale_name.at(static_cast<std::size_t>(clocale_categories[i].second)))
            res.nls[i] = nls;
    res.ctype_cp   = data.pub._locale_lc_codepage;
    res.collate_cp = data.lc_collate_cp;
    return res;
}

// Whether data is id, in category (see clocale_same).
inline bool clocale_data_is(const clocale_identity& id, int category, const clocale_ucrt_data& data) noexcept
{
    return clocale_same(id, category, data.locale_name.data(), data.pub._locale_lc_codepage, data.lc_collate_cp);
}

// What setlocale(LC_ALL, nullptr) reads back for a thread whose locale data is: the composite
// name when the categories differ, LC_CTYPE's name when not (the UCRT's _wsetlocale_get_all).
inline std::wstring clocale_read_back_of(const clocale_ucrt_data& data)
{
    const wchar_t* all = data.lc_category[LC_ALL].wlocale;
    const wchar_t* res = all ? all : data.lc_category[LC_CTYPE].wlocale;
    return res ? res : L"";
}

struct clocale_free_locale
{
    void operator()(_locale_t loc) const noexcept
    {
        _free_locale(loc);
    }
};
using clocale_crt_locale = std::unique_ptr<std::remove_pointer_t<_locale_t>, clocale_free_locale>;

// _wcreate_locale, the one way this backend reaches it: null is the CRT refusing name, and an
// allocation failing inside the CRT (errno ENOMEM, as for clocale_crt_set) std::bad_alloc,
// whatever it returned. It changes no thread's locale. It does go through the calling thread's
// memory of the last name parsed, as setlocale does (see clocale_settle).
inline clocale_crt_locale clocale_crt_create(int category, const wchar_t* name)
{
    const int saved = errno;
    errno = 0;
    clocale_crt_locale res(_wcreate_locale(category, name));
    const bool failed_to_allocate = errno == ENOMEM;
    errno = saved;
    if (failed_to_allocate)
        throw std::bad_alloc();
    return res;
}

// Makes the CRT forget, in the calling thread, the name it last parsed (see clocale_settle), so
// that the next name is parsed afresh: parses "en-US", a name every Windows has, for one
// category, which is cheaper than all. No thread's locale changes. std::bad_alloc if the CRT
// fails to allocate.
inline void clocale_forget_parsed()
{
    if (!clocale_crt_create(LC_COLLATE, L"en-US"))
        throw std::bad_alloc();   // not seen: every Windows has "en-US"
}

// Whether the UCRT lays out its locale data as clocale_ucrt_data has it, checked on "en-US" and
// "C": every field read here holds what the UCRT's own functions, or the locale, say it must.
// Asked once per process; std::bad_alloc, asked again next time, if the CRT fails to allocate.
inline bool clocale_layout_ok()
{
    static const bool ok = [] {
        const clocale_crt_locale c = clocale_crt_create(LC_ALL, L"C");
        const clocale_crt_locale en = clocale_crt_create(LC_ALL, L"en-US");
        if (!c || !en)
            throw std::bad_alloc();   // not seen: every Windows has both
        const clocale_ucrt_data dc = clocale_data_of(c.get());
        const clocale_ucrt_data de = clocale_data_of(en.get());
        const auto is = [](const wchar_t* s, const wchar_t* expected) {
            return s != nullptr && std::wstring_view(s) == expected;
        };
        bool res = de.pub._locale_lc_codepage == 1252 && de.lc_collate_cp == 1252 && de.lc_time_cp == 1252
                   && de.pub._locale_lc_codepage == __acrt_get_locale_data_prefix(en.get())->_locale_lc_codepage
                   && dc.pub._locale_lc_codepage == 0 && dc.lc_collate_cp == 0
                   && de.lc_category[LC_ALL].wlocale == nullptr && dc.lc_category[LC_ALL].wlocale == nullptr;
        for (const auto& [name, category] : clocale_categories)
        {
            const auto cat = static_cast<std::size_t>(category);
            res = res && is(de.lc_category.at(cat).wlocale, L"en-US") && is(de.locale_name.at(cat), L"en-US")
                  && is(dc.lc_category.at(cat).wlocale, L"C") && dc.locale_name.at(cat) == nullptr;
        }
        // The lconv localeconv() returns for a thread in each (the UCRT's localeconv is
        // locale_info->lconv): numeric and monetary read it, narrow and wide.
        const auto narrow_is = [](const char* s, std::string_view expected) {
            return s != nullptr && std::string_view(s) == expected;
        };
        const lconv* le = de.lconv_data;
        const lconv* lc = dc.lconv_data;
        return res && le != nullptr && lc != nullptr
               && narrow_is(le->decimal_point, ".") && narrow_is(le->thousands_sep, ",")
               && narrow_is(le->currency_symbol, "$")
               && is(le->_W_decimal_point, L".") && is(le->_W_currency_symbol, L"$")
               && le->frac_digits == 2 && le->p_cs_precedes == 1
               // Not "C"'s frac_digits: CHAR_MAX, or 255 where any object in the program was
               // built with char unsigned (the UCRT's lconv_unsigned_char_initialization).
               && narrow_is(lc->decimal_point, ".") && narrow_is(lc->currency_symbol, "");
    }();
    return ok;
}

// The lconv a thread whose locale is loc's reads from localeconv(): loc's own, which lives and
// stays the same as long as loc does.
inline const lconv& clocale_lconv(clocale_handle loc) noexcept
{
    return *clocale_data_of(loc->loc).lconv_data;
}

// clocale_layout_ok, or io_error: what this backend reads of a locale would be wrong.
inline void clocale_check_layout()
{
    if (!clocale_layout_ok())
        throw io_error("clocale_wrapper: the UCRT's locale data is not laid out as IOv2 reads it "
                       "(Wine's ucrtbase.dll, or a UCRT newer than IOv2 knows)");
}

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

// The composite name ("LC_COLLATE=...;LC_CTYPE=...") the CRT is handed for name: each category's
// name its clocale_simple_name_core, the five in the order of clocale_categories. Nothing if
// name does not give each of the five categories once, if a category's name has no core, or if
// a core is 131 characters or more, which the CRT's parser of composite names ends the process
// on (its buffer is 131 characters; a Windows name has no part longer than 38). Whether the
// CRT knows each name shows only once it is handed them (clocale_create_wide): setlocale takes
// a composite name as soon as one category is known, and leaves the others as they were.
inline std::optional<std::wstring> clocale_composite_core(std::wstring_view name)
{
    constexpr const auto& categories = clocale_categories;
    constexpr std::size_t crt_max = 130;   // MAX_LC_LEN less its null
    std::array<std::wstring_view, categories.size()> cores;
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
            return std::nullopt;
        const std::optional<std::wstring_view> core = clocale_simple_name_core(part.substr(eq + 1));
        if (!core || core->size() > crt_max)
            return std::nullopt;
        cores[i] = *core;
        seen[i] = true;
        if (end == std::wstring_view::npos)
            break;
        name.remove_prefix(end + 1);
        if (name.empty())   // one ';' at the end, as the CRT allows
            break;
    }
    if (!std::ranges::all_of(seen, [](bool s) { return s; }))
        return std::nullopt;
    std::wstring res;
    for (std::size_t i = 0; i < categories.size(); ++i)
    {
        if (i != 0)
            res += L';';
        res += categories[i].first;
        res += L'=';
        res += cores[i];
    }
    // An empty name (the user's default) last needs the ';' after it: without one the CRT takes
    // the empty value at the end for a syntax error.
    if (cores.back().empty())
        res += L';';
    return res;
}

// name widened as the CRT widens a narrow locale name in the calling thread: with the thread's
// LC_CTYPE code page, byte for byte under "C" (code page 0). A byte sequence that code page does
// not allow gives nullopt, where the CRT would take it for an invalid parameter and end the
// process. An ASCII name is read as ASCII, byte for byte, whatever the code page: the same as
// the CRT in every ASCII-compatible code page, unlike it in an EBCDIC one, where the CRT would
// read the bytes as EBCDIC; clocale_pick_ctype_name picks only ASCII names. Call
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

// The ANSI code page NLS gives the locale named nls (an NLS name such as "en-US"); 0 if NLS
// knows none.
inline unsigned int clocale_ansi_code_page(const wchar_t* nls) noexcept
{
    constexpr unsigned long locale_idefaultansicodepage = 0x00001004;   // LOCALE_IDEFAULTANSICODEPAGE
    std::array<wchar_t, 8> digits{};
    if (GetLocaleInfoEx(nls, locale_idefaultansicodepage, digits.data(), static_cast<int>(digits.size())) <= 1)
        return 0;
    unsigned int cp = 0;
    for (const wchar_t* p = digits.data(); *p != L'\0'; ++p)
    {
        if (*p < L'0' || *p > L'9')
            return 0;
        cp = cp * 10 + static_cast<unsigned int>(*p - L'0');
    }
    return cp;
}

// The name of the category at index i of clocale_categories in all_read_back, the CRT's reading
// of LC_ALL: all of it when that is a simple name, the category's part of a composite one.
inline std::wstring_view clocale_category_name(std::wstring_view all_read_back, std::size_t i) noexcept
{
    if (!clocale_is_composite(all_read_back))
        return all_read_back;
    const std::wstring_view key = clocale_categories[i].first;
    for (std::wstring_view rest = all_read_back; !rest.empty();)
    {
        const std::size_t end = rest.find(L';');
        const std::wstring_view part = rest.substr(0, end);
        if (part.size() > key.size() && part.starts_with(key) && part[key.size()] == L'=')
            return part.substr(key.size() + 1);
        if (end == std::wstring_view::npos)
            break;
        rest.remove_prefix(end + 1);
    }
    return {};
}

// The category at index i of clocale_categories of the locale id, which the CRT reads back as
// all_read_back, spelled with its NLS name, a BCP-47 one, as the CRT takes it: "C" for "C"; the
// NLS name alone when the category's code page is the locale's ANSI one; with ".utf8" when it
// is UTF-8; empty for any other code page, which no such spelling carries (the CRT takes no
// other suffix after a BCP-47 name), and for a locale NLS does not know. LC_CTYPE's and
// LC_COLLATE's code pages are the CRT's; the other categories' are the ones their names end in,
// the ANSI one for a name ending in none.
inline std::wstring clocale_bcp47_name(const clocale_identity& id, std::wstring_view all_read_back, std::size_t i)
{
    const std::wstring_view name = clocale_category_name(all_read_back, i);
    if (name == L"C")
        return L"C";
    const std::wstring& nls = id.nls[i];
    if (nls.empty())
        return {};
    const int category = clocale_categories[i].second;
    const std::optional<unsigned int> cp = category == LC_CTYPE     ? std::optional(id.ctype_cp)
                                           : category == LC_COLLATE ? std::optional(id.collate_cp)
                                                                    : clocale_code_page_of(name);
    if (cp == 65001U)
        return nls + L".utf8";
    const unsigned int ansi = clocale_ansi_code_page(nls.c_str());
    if (ansi != 0 && cp.value_or(ansi) == ansi)
        return nls;
    return {};
}

// The locale id, which the CRT reads back as all_read_back, spelled with BCP-47 names (see
// clocale_bcp47_name): category's alone, or for LC_ALL all five, one name if they agree and a
// composite one otherwise; empty if a category has no such spelling. The stand-in where the
// CRT's own name does not give the locale back (clocale_settle, clocale_restore): on Windows
// Server 2022 and 2025 it gives the very locale for every one of those found ("en-SH" for
// "English_St Helena, Ascension, Tristan da Cunha.1252", "bin" for "Edo_Nigeria.1252"). Its
// names are short and in ASCII.
inline std::wstring clocale_bcp47_spelling(const clocale_identity& id, std::wstring_view all_read_back, int category)
{
    if (category != LC_ALL)
        return clocale_bcp47_name(id, all_read_back, clocale_category_index(category));
    std::array<std::wstring, clocale_categories.size()> names;
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        names[i] = clocale_bcp47_name(id, all_read_back, i);
        if (names[i].empty())
            return {};
    }
    if (std::ranges::all_of(names, [&](const std::wstring& name) { return name == names[0]; }))
        return names[0];
    std::wstring res;
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        if (i != 0)
            res += L';';
        res += clocale_categories[i].first;
        res += L'=';
        res += names[i];
    }
    return res;
}

// A name that, set as category (LC_ALL or LC_CTYPE) from any thread, gives a locale, and the
// name the CRT reads back for it then.
struct clocale_settled
{
    std::wstring name;
    std::wstring read_back;
};

// The first of candidates that, set as category (LC_ALL or LC_CTYPE), gives the locale id, as
// it would in any thread; nothing if none does. An empty candidate is skipped.
//
// The UCRT remembers, per thread, the last name it parsed and the name it read back for it, and
// takes either again without parsing; "C" does not go through this, any other name does. So a
// name the CRT reads back may be taken back only in the thread that has just parsed it. On
// Windows Server 2022 and 2025 "English_SHN" reads back as "English_St Helena, Ascension,
// Tristan da Cunha.1252", "Dutch_BES" as "Dutch_Bonaire, Sint Eustatius and Saba.1252" (the
// ',' starts a modifier), "ZZZ_NGA" as "Edo_Nigeria.1252" and "ZZZ_TZA" as "Asu_Tanzania.utf8",
// all four refused by any other thread; and "ZZZ_TGO" (Ewe, Togo) reads back as "Ewe_Togo.utf8",
// which another thread parses into another locale, with English data. So each candidate is
// parsed after clocale_forget_parsed, afresh, by _wcreate_locale, which parses as setlocale
// does and changes no thread's locale. std::bad_alloc if the CRT fails to allocate.
inline std::optional<clocale_settled> clocale_settle(int category, std::initializer_list<std::wstring_view> candidates,
                                                     const clocale_identity& id)
{
    for (const std::wstring_view candidate : candidates)
    {
        if (candidate.empty())
            continue;
        clocale_forget_parsed();
        const std::wstring name(candidate);
        const clocale_crt_locale loc = clocale_crt_create(category, name.c_str());
        if (!loc)
            continue;
        const clocale_ucrt_data data = clocale_data_of(loc.get());
        if (!clocale_data_is(id, category, data))
            continue;
        if (category == LC_ALL)
            return clocale_settled{.name = name, .read_back = clocale_read_back_of(data)};
        const wchar_t* read_back = data.lc_category.at(static_cast<std::size_t>(category)).wlocale;
        return clocale_settled{.name = name, .read_back = read_back ? read_back : L""};
    }
    return std::nullopt;
}

// The string NLS gives for item of the locale named nls (an NLS name such as "nb-NO"); empty if
// NLS gives none or it is longer than the few characters the items asked for here have.
inline std::wstring clocale_nls_item(const wchar_t* nls, unsigned long item)
{
    std::array<wchar_t, 16> text{};
    if (GetLocaleInfoEx(nls, item, text.data(), static_cast<int>(text.size())) <= 1)
        return {};
    return text.data();
}

// The CRT's abbreviated spelling of LC_CTYPE of the locale id, with its code page: the three
// letters NLS abbreviates the language and the country to ("NOR_NOR.850", "HIN_IND.57002"),
// ASCII whatever the locale's English name, and able to carry any code page, as BCP-47
// spellings cannot. Empty if NLS gives no abbreviation or the locale is "C".
inline std::wstring clocale_abbreviated_spelling(const clocale_identity& id)
{
    constexpr unsigned long locale_sabbrevlangname = 0x00000003;   // LOCALE_SABBREVLANGNAME
    constexpr unsigned long locale_sabbrevctryname = 0x00000007;   // LOCALE_SABBREVCTRYNAME
    const std::wstring& nls = id.nls[clocale_category_index(LC_CTYPE)];
    if (nls.empty())
        return {};
    const std::wstring language = clocale_nls_item(nls.c_str(), locale_sabbrevlangname);
    const std::wstring country = clocale_nls_item(nls.c_str(), locale_sabbrevctryname);
    if (language.empty() || country.empty())
        return {};
    return language + L'_' + country + (id.ctype_cp == 65001 ? L".utf8" : L'.' + std::to_wstring(id.ctype_cp));
}

// What clocale_pick_ctype_name picks from: LC_CTYPE's name as the CRT reads it back, its BCP-47
// spelling and its abbreviated one. Names are taken wide: the narrow setlocale converts with the
// thread's LC_CTYPE code page, and an EBCDIC one (037, 500, ...) turns an ASCII name into other
// bytes, an ISCII one (57002, ...) gives null for a name that is not ASCII, and an OEM one
// (850, ...) loses its characters.
struct clocale_ctype_spellings
{
    std::wstring read_back;
    std::wstring bcp47;
    std::wstring abbreviated;
};

// For the locale id, which the CRT reads back as all_read_back.
inline clocale_ctype_spellings clocale_ctype_spellings_of(const clocale_identity& id, std::wstring_view all_read_back)
{
    return clocale_ctype_spellings{
        .read_back   = std::wstring(clocale_category_name(all_read_back, clocale_category_index(LC_CTYPE))),
        .bcp47       = clocale_bcp47_spelling(id, all_read_back, LC_CTYPE),
        .abbreviated = clocale_abbreviated_spelling(id),
    };
}

// LC_CTYPE's name for ctype_name(), which can be handed back to clocale_create: the first of
// the CRT's name, the simple name the caller gave without its modifier (given_core; newer
// Windows reports quc as "K'iche'_Guatemala.1252", which it does not take back), the BCP-47
// spelling ("en-SH", "nb-NO.utf8") and the abbreviated one ("NOR_NOR.850") that clocale_settle
// finds giving the locale's LC_CTYPE, of those in ASCII and shaped as clocale_simple_name_core
// lets through: clocale_create refuses any other, and the CRT reads a narrow name with the
// calling thread's code page, so "Norwegian Bokmål_Norway" spelled in one code page names no
// locale, or is an invalid parameter, in a thread of another. Empty if none does: no name
// ctype_name() could report gives the locale back, and clocale_create refuses it.
// std::bad_alloc if the CRT fails to allocate.
inline std::string clocale_pick_ctype_name(const clocale_ctype_spellings& spellings, std::wstring_view given_core,
                                           const clocale_identity& id)
{
    const auto usable = [](std::wstring_view name) {
        if (name.empty() || !std::ranges::all_of(name, [](wchar_t c) { return c < 0x80; }))
            return std::wstring_view();
        const std::optional<std::wstring_view> core = clocale_simple_name_core(name);
        return core && *core == name ? name : std::wstring_view();
    };
    const std::optional<clocale_settled> settled = clocale_settle(
        LC_CTYPE,
        {usable(spellings.read_back), usable(given_core), usable(spellings.bcp47), usable(spellings.abbreviated)}, id);
    if (!settled)
        return {};
    std::string res;
    for (const wchar_t c : settled->name)
        res += static_cast<char>(c);   // ASCII
    return res;
}

// A locale with all categories from name; null if the CRT rejects it, if name is a composite
// name leaving a category out or giving one the CRT does not know, if the CRT sets a simple
// name for some categories only (LC_CTYPE refuses code pages such as 10001 or 50220 that the
// other categories take), if the calling thread's code page does not allow its bytes, if a
// simple name, or a category's name in a composite one, has a shape the CRT's own names do not
// (see clocale_simple_name_core), or if no name for the locale gives it back in every thread
// (see clocale_settle). The name is widened once, as the CRT would widen it in the calling
// thread, and used wide from then on. Built by _wcreate_locale on the calling thread, whose
// locale is left alone, and no thread is started: it can be built under the loader lock,
// whatever mode the calling thread is in. Throws io_error if the UCRT's locale data is not laid
// out as this backend reads it (clocale_check_layout), std::bad_alloc if the CRT fails to
// allocate.
inline clocale_handle clocale_create_wide(const std::wstring& wide);

// The "C" locale, built without the CRT's parser: the one locale _wcreate_locale gives the same
// in every thread, with the fields clocale_create_wide gives it (no NLS name, code page 0, every
// name "C"). std::bad_alloc if the CRT fails to allocate.
inline clocale_handle clocale_create_c()
{
    windows_clocale_ptr res(std::make_unique<windows_clocale>().release());
    res->all_name      = L"C";
    res->all_read_back = L"C";
    res->ctype_name    = "C";
    res->loc           = clocale_crt_create(LC_ALL, L"C").release();
    if (res->loc == nullptr)
        throw std::bad_alloc();   // "C" is never refused
    return res.release();
}

inline clocale_handle clocale_create(const char* name)
{
    if (std::string_view(name) == "C")
        return clocale_create_c();
    const std::optional<std::wstring> wide = clocale_widen_name(name);
    if (!wide)
        return nullptr;
    return clocale_create_wide(*wide);
}

// Whether the CRT set every category of data from the names it was handed: one it refuses is
// left "C" (it takes a name, simple or composite, as soon as it knows a category). A simple name
// set for some categories only also reads back composite.
inline bool clocale_all_set(const clocale_ucrt_data& data, std::wstring_view core, bool composite)
{
    if (!composite)
        return data.lc_category[LC_ALL].wlocale == nullptr;
    for (std::size_t i = 0; i < clocale_categories.size(); ++i)
    {
        const wchar_t* set = data.lc_category.at(static_cast<std::size_t>(clocale_categories[i].second)).wlocale;
        if (set == nullptr || (std::wstring_view(set) == L"C" && clocale_category_name(core, i) != L"C"))
            return false;
    }
    return true;
}

// Whether the CRT converts characters in loc's LC_CTYPE code page at all: L'A' there and back
// (not byte 0x41, which is no 'A' in EBCDIC). For GB18030 (54936) and the ISCII code pages
// (57002 to 57011) Windows refuses the flags the UCRT always passes to MultiByteToWideChar and
// WideCharToMultiByte, so every conversion fails there, 'A' included. The CRT builds such a
// locale; setlocale sets it, then fails to narrow the name it reports and returns null, which
// is how they were refused before.
inline bool clocale_converts(_locale_t loc) noexcept
{
    const int saved = errno;   // a refusal sets EILSEQ; the caller's errno is left as it was
    std::array<char, MB_LEN_MAX> bytes{};
    int count = 0;
    wchar_t back = 0;
    const bool res = _wctomb_s_l(&count, bytes.data(), bytes.size(), L'A', loc) == 0 && count > 0
                     && _mbtowc_l(&back, bytes.data(), static_cast<std::size_t>(count), loc) == count
                     && back == L'A';
    errno = saved;
    return res;
}

// clocale_create's work, on the name widened.
inline clocale_handle clocale_create_wide(const std::wstring& wide)
{
    clocale_check_layout();
    const bool composite = clocale_is_composite(wide);
    // A simple name reaches the CRT without its modifier, and only in a shape the CRT's own
    // names have; clocale_composite_core does the same for each category's name.
    std::wstring core;
    if (composite)
    {
        std::optional<std::wstring> composite_core = clocale_composite_core(wide);
        if (!composite_core)
            return nullptr;
        core = std::move(*composite_core);
    }
    else
    {
        const std::optional<std::wstring_view> simple_core = clocale_simple_name_core(wide);
        if (!simple_core)
            return nullptr;
        core = *simple_core;
    }

    // Parsed afresh, whatever the calling thread last parsed (see clocale_settle), so that a name
    // gives the same locale in every thread.
    clocale_forget_parsed();
    clocale_crt_locale loc = clocale_crt_create(LC_ALL, core.c_str());
    if (!loc)
        return nullptr;
    const clocale_ucrt_data data = clocale_data_of(loc.get());
    if (!clocale_all_set(data, core, composite) || !clocale_converts(loc.get()))
        return nullptr;

    windows_clocale_ptr res(std::make_unique<windows_clocale>().release());
    const std::wstring read_back = clocale_read_back_of(data);
    res->id            = clocale_identity_of(data);
    res->collate_bcp47 = res->id.nls[clocale_category_index(LC_COLLATE)];
    res->ctype_bcp47   = res->id.nls[clocale_category_index(LC_CTYPE)];
    res->time_bcp47    = res->id.nls[clocale_category_index(LC_TIME)];
    res->ctype_cp      = res->id.ctype_cp;
    res->collate_cp    = res->id.collate_cp;
    // The code page strftime narrows with, which LC_CTYPE may refuse (10001, 50220, 52936,
    // 55000, 57006, ...); 0 for a category with no NLS name.
    res->time_cp       = res->time_bcp47.empty() ? 0 : data.lc_time_cp;

    // The name to switch threads by: one that gives this very locale in any thread. None is a
    // locale the wrapper could not switch to elsewhere: refused. So is one whose LC_CTYPE has no
    // name ctype_name() could report and hand back.
    const std::wstring_view given_core = composite ? std::wstring_view() : std::wstring_view(core);
    const std::optional<clocale_settled> settled =
        clocale_settle(LC_ALL, {read_back, given_core, clocale_bcp47_spelling(res->id, read_back, LC_ALL)}, res->id);
    if (!settled)
        return nullptr;
    res->ctype_name = clocale_pick_ctype_name(clocale_ctype_spellings_of(res->id, read_back), given_core, res->id);
    if (res->ctype_name.empty())
        return nullptr;
    res->all_name      = settled->name;
    res->all_read_back = settled->read_back;
    res->loc           = loc.release();
    return res.release();
}

// A copy of loc: loc itself, counted once more. A windows_clocale never changes once built, and
// the UCRT reads a _locale_t from any number of threads at once, so the copies share it. Never
// null, never throws.
inline clocale_handle clocale_duplicate(clocale_handle loc) noexcept
{
    loc->refs.fetch_add(1, std::memory_order_relaxed);
    return loc;
}

// Counts loc once less, and frees it with its _locale_t when no copy is left.
inline void clocale_release(clocale_handle loc) noexcept
{
    if (loc->refs.fetch_sub(1, std::memory_order_acq_rel) == 1)
        windows_clocale_delete{}(loc);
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

// Makes loc the calling thread's locale. Throws io_error, with nothing changed, if setlocale
// refuses the switch; std::bad_alloc if the CRT fails to allocate (clocale_crt_set), the thread
// put back first, which failing too leaves a thread that was in per-thread mode on a mixed
// locale. A thread in per-thread mode is switched only once clocale_can_put_back says it can be
// put back; io_error, with nothing changed, if not (a locale whose name gives it back only where
// the CRT has just parsed it, and of a code page no BCP-47 spelling carries).
inline clocale_saved clocale_use(clocale_handle loc)
{
    clocale_saved old = clocale_enter_thread_mode();
    // Already in per-thread mode, so nothing to undo if this throws.
    if (old.mode == _ENABLE_PER_THREAD_LOCALE
        && clocale_can_put_back(old.name, old.id) == clocale_put_back_by::none)
        throw io_error("clocale_user: the calling thread's locale could not be put back afterwards");
    bool switched = false;
    try
    {
        switched = clocale_switch_to(*loc);
    }
    catch (...)   // std::bad_alloc: the thread goes back first, a stand-in allowed as for a guard
    {
        clocale_put_back_or_throw(old, false);
        throw;
    }
    if (!switched)
    {
        clocale_put_back_or_throw(old, false);
        throw io_error("clocale_user: setlocale rejected " + loc->ctype_name);
    }
    return old;
}

// The locale setlocale(category, "") gives: the user's default locale with the ANSI code
// page, the same for every category since the UCRT reads no environment variable for it.
// Named as ctype_name() names LC_CTYPE, so that the CRT takes the name back; "C" if the CRT
// refuses, or if no name does (not seen: its code page is the ANSI one, which its BCP-47
// spelling carries). Read off _wcreate_locale(LC_ALL, L""), the calling thread's locale left
// alone and no thread started, as clocale_create builds a locale. io_error if the UCRT's locale
// data is not laid out as this backend reads it, std::bad_alloc if the CRT fails to allocate.
inline std::string clocale_native_name(int /*category*/)
{
    clocale_check_layout();
    clocale_forget_parsed();
    const clocale_crt_locale loc = clocale_crt_create(LC_ALL, L"");
    if (!loc)
        return "C";
    const clocale_ucrt_data data = clocale_data_of(loc.get());
    const clocale_identity id = clocale_identity_of(data);
    const std::string res = clocale_pick_ctype_name(clocale_ctype_spellings_of(id, clocale_read_back_of(data)), {}, id);
    return res.empty() ? "C" : res;
}
}
