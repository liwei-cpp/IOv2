// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file clocale_wrapper.h
 * @lang{ZH}
 * C 库 locale 对象的 RAII 包装类。
 * @endif
 * @lang{EN}
 * RAII wrapper for C library locale objects.
 * @endif
 */

#pragma once
#include <IOv2/common/defs.h>
#include <IOv2/common/platform/clocale_backend.h>

#include <string>
#include <utility>

namespace IOv2
{
/**
 * @lang{ZH}
 * C 库 locale 对象的 RAII 包装类。
 *
 * @note 支持 glibc、macOS 与 Windows（UCRT），平台相关的部分在 `common/platform/` 下的后端
 *       里：POSIX 上包装 `locale_t`，Windows 上包装 `_locale_t` 及其解析后的名字。
 * @note 此类不是线程安全的。
 * @endif
 *
 * @lang{EN}
 * RAII wrapper for C library locale objects.
 *
 * @note Supports glibc, macOS and Windows (UCRT); the platform-specific part lives in the
 *       backends under `common/platform/`: a `locale_t` on POSIX, a `_locale_t` together
 *       with its resolved names on Windows.
 * @note This class is NOT thread-safe.
 * @endif
 */
struct clocale_wrapper
{
    /**
     * @lang{ZH}
     * @brief 以 `newlocale(LC_ALL_MASK, name)` 构造。
     *
     * `name` 按 `std::string` 的全长解释：含内嵌 NUL 的名字在此拒绝，而不是在 `c_str()` 处
     * 静默截断——否则首字节为 NUL 的名字会变成 `""`、按环境解析，调用方显式给的名字被丢掉
     * 却没有任何报告。这是唯一一处本类自己做的判定；名字是否合法仍由 C 库说了算。
     *
     * @param name locale 名；`""` 按 POSIX 规则查环境，Windows 上取用户缺省 locale，不查环境。
     * @throws io_error `name` 含内嵌 NUL，或 `newlocale` 拒绝该名字。
     * @note macOS 有只含 `LC_CTYPE` 类别的 locale，如 `"UTF-8"`，`newlocale(LC_ALL_MASK, …)` 拒绝
     *       它。这样的名字本类也接受：只设 `LC_CTYPE`，其余类别为 `"C"`，与 `LC_CTYPE=UTF-8` 时以 `""`
     *       构造所得相同。于是 `ctype_name()` 报出的这种名字也能交回本类。缺某个类别文件的 locale
     *       同样如此：macOS 自带的 `la_LN.*`、`sr_RS.ISO8859-2` 缺一个或几个类别，自装的 locale（如在
     *       `PATH_LOCALE` 下）缺了或读不了某个类别的文件时也一样（Apple 的加载器对读不了的文件也报
     *       `ENOENT`），这时其余类别不论有没有都是 `"C"`。别的原因（内存或文件描述符不足等）使
     *       `newlocale` 失败时照样抛 `io_error`，不会只设 `LC_CTYPE`。
     * @note Windows 后端另查复合名字（以 `LC_` 打头的名字，如 `"LC_COLLATE=…;LC_CTYPE=…"`，判法与 CRT
     *       相同，末尾可以有一个 `;`）：须五个类别各给一次、每个都是 CRT 认得的名字。CRT 自己只要有一个
     *       类别认得就接受，缺的和不认得的类别沿用调用线程原来的 locale；glibc 则拒绝这两种名字。反过来，
     *       glibc 接受重复的类别（以后一个为准）与末尾的多个 `;`，Windows 后端两者都拒绝。
     * @note Windows 上简单名字也要五个类别都设上。CRT 只要有一个类别接受就报成功，不接受的类别沿用
     *       调用线程原来的 locale：LC_CTYPE 不接受 10001、50220 等代码页而其余类别接受，`".10001"`
     *       因此抛 `io_error`。CRT 内部分配失败也会只设上一部分，或让名字设对而某个类别的数据缺失；
     *       UCRT 此时把 errno 设成 `ENOMEM`，据此一律抛 `std::bad_alloc`，不会得到不完整的 locale。
     *       分配失败若发生在 Windows NLS 函数内部（不经 UCRT 的堆）则查不出来。
     * @note Windows 上构造要临时切换一个线程的 locale（per-thread 模式，见 `clocale_user`），用完
     *       恢复。调用线程在全局模式时切换的是它自己，恢复后回到全局模式、跟随全局 locale。已在
     *       per-thread 模式时，它的 locale 未必恢复得了（见下一条），先起一个线程确认（每线程记住
     *       最近几个答案）；不能按原来的名字原样恢复时不动它，改在临时起的线程上做。所以已在 per-thread 模式的线程
     *       不要在持有加载器锁时（`DllMain`、DLL 的静态初始化）构造：起线程并等它结束会死锁。CRT
     *       内部分配失败或起不了线程时抛 `std::bad_alloc`。
     * @note Windows 上 CRT 按线程记着上一次解析的名字，再交进同一个名字或它的读回名时不重新解析。
     *       于是有的 locale，CRT 读回的名字只在刚解析过它的线程里收得回（如以 `"English_SHN"` 构造，
     *       读回 `"English_St Helena, Ascension, Tristan da Cunha.1252"`，逗号被当作修饰符的起点），
     *       或者换个线程会解析成另一个 locale（`"ZZZ_TGO"` 读回 `"Ewe_Togo.utf8"`）。本类保存的
     *       名字在构造时验证过，在任何线程里都切到同一个 locale：依次试 CRT 的读回名、构造时给的
     *       名字、BCP-47 写法，都不行时抛 `io_error`。
     * @note Windows 上窄名字按调用线程的代码页解读（`"C"` 下逐字节），与 CRT 相同：同一个含非 ASCII
     *       字符的名字，换一个代码页的线程就是另一个名字。在该代码页下不合法的字节序列（如在 `.utf8`
     *       线程里以 1252 拼写的 `"Norwegian Bokmål_Norway.1252"`）抛 `io_error`；CRT 自己会把它当作
     *       无效参数而终止进程。
     * @note Windows 上只有 CRT 自己的名字那种形状的名字才交给 CRT，其余抛 `io_error`：`""`、`"C"`，
     *       或 `语言[_国家][.代码页]`，也可以只写 `.代码页`；其中代码页为 1–5 位数字（1–65535）或
     *       `ACP`、`OCP`、`utf8`、`utf-8`（ASCII 大小写无关），语言、国家各 1–64 个字符，限 ASCII
     *       字母数字、空格、
     *       `-`、`(`、`)`、`&`、撇号与 U+00A0 起的字符。第一个 `,` 起是修饰符，不交给 CRT
     *       （`"de-DE,x"` 因此按 `"de-DE"` 接受，CRT 自己拒绝它）。复合名字里每个类别的名字同样检查。
     *       CRT 对某些别的形状不是拒绝而是终止进程，如 `"de-DE."` 后跟 16 个字母，且无效参数处理函数
     *       拦不住。
     * @note macOS 的 `newlocale` 不是线程安全的：两个线程同时载入 locale 可使进程崩溃。本类逐个载入，
     *       但管不到程序别处的调用，即直接调用 `newlocale`、`setlocale`，或构造有名字的 `std::locale`：
     *       它们不得与本类的构造同时进行。`"C"` 与 `"POSIX"` 不载入数据，不受影响。
     * @endif
     *
     * @lang{EN}
     * @brief Constructs from `newlocale(LC_ALL_MASK, name)`.
     *
     * `name` is taken at its full `std::string` length: a name with an embedded NUL is
     * rejected here rather than silently cut at `c_str()` -- otherwise a name whose first
     * byte is NUL would turn into `""`, be resolved from the environment, and the name the
     * caller explicitly gave would be dropped without a word. This is the only check the
     * class makes itself; whether a name is valid is still the C library's call.
     *
     * @param name The locale name; `""` looks at the environment per POSIX, but on Windows takes
     *        the user default locale and does not look at the environment.
     * @throws io_error `name` contains an embedded NUL, or `newlocale` rejects it.
     * @note macOS has locales with an `LC_CTYPE` category alone, such as `"UTF-8"`, which
     *       `newlocale(LC_ALL_MASK, …)` rejects. This class takes such a name as well: it sets
     *       `LC_CTYPE` only and leaves the other categories `"C"`, the same locale `""` builds
     *       under `LC_CTYPE=UTF-8`. So such a name, as `ctype_name()` reports it, can be handed
     *       back too. So does a locale with a category's file missing: macOS ships `la_LN.*` and
     *       `sr_RS.ISO8859-2` lacking a category or more, and a locale installed by hand (under
     *       `PATH_LOCALE`, say) missing a category's file, or with one it cannot read (Apple's
     *       loader reports `ENOENT` for that too), is the same; the other categories are then
     *       `"C"` whether they are there or not. When `newlocale` fails for any other reason
     *       (short of memory or of file descriptors, say), it still throws `io_error` rather
     *       than setting `LC_CTYPE` alone.
     * @note The Windows backend checks a composite name (one starting with `LC_`, as the CRT tells
     *       them, such as `"LC_COLLATE=...;LC_CTYPE=..."`, a single `;` allowed at the end) as
     *       well: it has to give each of the five categories once, each a name the CRT knows.
     *       The CRT itself takes one as soon as a single category is known, leaving the missing
     *       and unknown ones as the calling thread had them; glibc rejects both. The other way
     *       round, glibc takes a category given twice (the later one counts) and several `;` at
     *       the end, both of which the Windows backend rejects.
     * @note On Windows a simple name has to set all five categories too. The CRT reports success
     *       as soon as one category takes it, leaving those that do not as the calling thread
     *       had them: LC_CTYPE refuses code pages such as 10001 and 50220 that the other
     *       categories take, so `".10001"` throws `io_error`. An allocation failing inside the
     *       CRT can set a name partly too, or set it right with a category's data missing; the
     *       UCRT then sets errno to `ENOMEM`, by which such a call throws `std::bad_alloc`, never
     *       giving an incomplete locale. One failing inside the Windows NLS functions (not on the
     *       UCRT's heap) goes untold.
     * @note On Windows construction switches a thread's locale for a moment (in per-thread
     *       mode, see `clocale_user`) and puts it back. A calling thread in global mode is the
     *       one switched, and back in global mode it follows the global locale. For one in
     *       per-thread mode already, whose locale might not be put back (see the next note), a
     *       thread is started to make sure (the last few answers kept per thread); if it cannot
     *       be put back as it was, name and all, the calling thread is left alone and the work
     *       done on a thread started for it.
     *       So a thread in per-thread mode should not construct while holding the loader lock
     *       (in `DllMain`, or a DLL's static initialization): starting a thread and waiting for
     *       it deadlocks there. An allocation failing inside the CRT, or a thread that cannot be
     *       started, throws `std::bad_alloc`.
     * @note On Windows the CRT remembers, per thread, the last name it parsed, and takes that name
     *       or the one it read back for it again without parsing. So for some locales the name
     *       the CRT reads back is taken back only in the thread that has just parsed it (built
     *       from `"English_SHN"`, a locale reads back as
     *       `"English_St Helena, Ascension, Tristan da Cunha.1252"`, where the `,` starts a
     *       modifier), or parses into another locale in another thread (`"ZZZ_TGO"` reads back
     *       as `"Ewe_Togo.utf8"`). The name this class keeps is checked at construction to give
     *       the same locale in any thread: the CRT's name, the name given and a BCP-47 spelling
     *       are tried in turn, and if none does, the constructor throws `io_error`.
     * @note On Windows a narrow name is read with the calling thread's code page (byte for byte
     *       under `"C"`), as the CRT reads it: the same name with non-ASCII characters is another
     *       name in a thread of another code page. A byte sequence that code page does not allow
     *       (`"Norwegian Bokmål_Norway.1252"` spelled in code page 1252, on a `.utf8` thread)
     *       throws `io_error`; the CRT itself would take it for an invalid parameter and end the
     *       process.
     * @note On Windows only a name shaped as the CRT's own names are reaches the CRT; any other
     *       throws `io_error`. That is `""`, `"C"`, `language[_country][.code_page]` or
     *       `.code_page`, a code page being 1 to 5 digits (1 to 65535) or `ACP`, `OCP`, `utf8`,
     *       `utf-8` (ASCII case ignored), a language or a country 1 to 64 characters among ASCII
     *       letters and digits, space, `-`, `(`, `)`, `&`, the apostrophe and those from U+00A0
     *       on. A modifier, from the first `,` on, is not handed to the CRT (so `"de-DE,x"` is
     *       taken as `"de-DE"`, which the CRT itself refuses). Each category's name in a composite
     *       name is checked the same way.
     *       Some other shapes the CRT does not refuse but ends the process for, `"de-DE."` and 16
     *       letters say, and an invalid parameter handler does not stop it.
     * @note macOS's `newlocale` is not thread-safe: two threads loading locales at once can crash
     *       the process. This class loads them one at a time, but cannot keep away calls made
     *       elsewhere in the program, to `newlocale` or `setlocale` or through a named
     *       `std::locale`; those must not overlap the construction of a wrapper. `"C"` and
     *       `"POSIX"` load nothing and are not affected.
     * @endif
     */
    explicit clocale_wrapper(const std::string& name)
        : c_locale([&name] {
              if (name.find('\0') != std::string::npos)
                  throw io_error("clocale_wrapper: locale name contains an embedded NUL");
              auto h = detail::clocale_create(name.c_str());
              if (!h)
                  throw io_error("Cannot construct a C locale: " + name);
              return h;
          }())
    {
        // Only std::bad_alloc gets here, and the destructor will not run.
        try
        {
            m_ctype_name = detail::clocale_ctype_name(c_locale, name.c_str());
        }
        catch (...)
        {
            detail::clocale_release(c_locale);
            throw;
        }
    }

    ~clocale_wrapper() noexcept
    {
        if (c_locale)
            detail::clocale_release(c_locale);
    }

    /**
     * @lang{ZH}
     * 复制出一个独立的 locale，名字随之复制。
     * @throws io_error 复制 locale 失败。
     * @throws std::bad_alloc Windows 上 CRT 内部分配失败，或起不了线程。
     * @note Windows 上复制与构造一样临时切换一个线程的 locale，CRT 内部分配失败时抛
     *       `std::bad_alloc`，不会得到缺类别的副本；切换哪个线程、如何恢复与构造函数的注记相同。
     * @endif
     *
     * @lang{EN}
     * Copies into an independent locale, the name copied along.
     * @throws io_error Copying the locale fails.
     * @throws std::bad_alloc On Windows, when an allocation fails inside the CRT or a thread
     *         cannot be started.
     * @note On Windows a copy switches a thread's locale for a moment as construction does; an
     *       allocation failing inside the CRT throws `std::bad_alloc` rather than giving a copy
     *       with a category missing, and which thread is switched and how it is put back are as
     *       in the constructor's note.
     * @endif
     */
    clocale_wrapper(const clocale_wrapper& val)
        : m_ctype_name(val.m_ctype_name)
        , c_locale(val.c_locale ? detail::clocale_duplicate(val.c_locale) : nullptr)
    {
        if (val.c_locale && !c_locale)
            throw io_error("clocale_wrapper: copying the locale failed during copy construction");
    }

    clocale_wrapper& operator=(const clocale_wrapper& val)
    {
        if (this != &val)
        {
            std::string name = val.m_ctype_name;
            auto tmp = val.c_locale ? detail::clocale_duplicate(val.c_locale) : nullptr;
            if (val.c_locale && !tmp)
                throw io_error("clocale_wrapper: copying the locale failed during assignment");

            if (c_locale)
                detail::clocale_release(c_locale);
            c_locale = tmp;
            m_ctype_name = std::move(name);
        }
        return *this;
    }

    clocale_wrapper(clocale_wrapper&& val) noexcept
        : m_ctype_name(std::move(val.m_ctype_name))
        , c_locale(val.c_locale)
    {
        val.c_locale = nullptr;
    }

    clocale_wrapper& operator=(clocale_wrapper&& val) noexcept
    {
        if (this != &val)
        {
            if (c_locale)
                detail::clocale_release(c_locale);
            c_locale = val.c_locale;
            val.c_locale = nullptr;
            m_ctype_name = std::move(val.m_ctype_name);
        }
        return *this;
    }

    /**
     * @lang{ZH}
     * 返回本 locale 的 `LC_CTYPE` 类别**解析后**的名字。
     *
     * 不是构造时的实参，而是 C 库解析后的名字：以 `""` 构造时，返回的是当时查环境（Windows 上
     * 为用户缺省 locale）得到的具体名字（如 `"C.UTF-8"`）；别名按平台规范化（glibc 把 `"POSIX"`
     * 报成 `"C"`）。返回值可原样再交给本类构造或 `newlocale`，得到同一个编码；glibc 上有一种
     * 例外：`LC_CTYPE` 指向的 locale 没有装齐各类别时，交回它会抛 `io_error`。以 `""` 构造
     * （环境里只有 `LC_CTYPE` 指向它）和以复合名字构造都可能得到这样的名字。
     * 宽字符标准流的 `code()` 经 `code_cvt::code()` 报告的就是它。
     *
     * 名字取自 `LC_CTYPE` 类别——编码由它决定；本类以 `LC_ALL_MASK` 构造，各类别通常一致
     * （例外见下面 macOS 的注记）。名字在构造时确定、随对象保存，拷贝带走同一个名字；此后进程里
     * 再建什么 locale 都不影响它。
     *
     * @note 名字由 `common/platform/` 下的后端在构造时取得：glibc 上用扩展
     *       `nl_langinfo_l(_NL_LOCALE_NAME(LC_CTYPE), …)`；macOS 上是 `newlocale` 自己用的名字，即
     *       构造时给的名字，`""` 则取 `LC_ALL`、`LC_CTYPE`、`LANG` 中第一个非空的，都没有时为 `"C"`
     *       （不用 `querylocale`：它对 `"C"` 与 `"POSIX"` 报的是两者共用的一块缓冲区，别处建另一个
     *       时被改写，并发时还会读到写了一半的名字）；Windows 上是 `setlocale(LC_CTYPE, nullptr)`
     *       报出的名字。POSIX 没有等价接口，musl 等其他 libc 不受支持。
     * @note macOS 与 glibc 有两处不同：别名不规范化，`"POSIX"` 仍报 `"POSIX"`；`LC_CTYPE` 可以
     *       来自只有这一个类别的 locale，如 `LC_CTYPE=UTF-8` 时以 `""` 构造得到的 `"UTF-8"`，其余
     *       类别为 `"C"`。这样的名字同样能交回本类（见构造函数的注记）。
     * @note Windows 上名字是 CRT 的写法，如 `"English_United States.1252"`；CRT 不认 `"POSIX"`，
     *       以它构造会抛异常。少数 locale CRT 报回的名字它自己读不回（较新的 Windows 上 `"quc"`
     *       报作 `"K'iche'_Guatemala.1252"`），或只在刚解析过它的线程里读得回（以 `"English_SHN"`
     *       构造的报作 `"English_St Helena, Ascension, Tristan da Cunha.1252"`，见构造函数的注记），
     *       这时报的是构造时给的名字；以 `""` 构造时报 BCP-47 名字（如 `"quc-Latn-GT"`、`"en-SH"`）。
     *       两者同样能交回本类，且是在构造时换了线程状态验证过的。名字只报纯 ASCII 的：CRT 按调用
     *       线程的代码页解读窄名字，含非 ASCII 字符的 CRT 名字（如 `"Norwegian Bokmål_Norway.1252"`）
     *       换一个代码页的线程就不认，这时报 BCP-47 名字（`"nb-NO"`，UTF-8 时为 `"nb-NO.utf8"`）。
     *       BCP-47 名字只表示 locale 默认的 ANSI 代码页与 UTF-8；以别的代码页构造、名字又含非 ASCII
     *       字符的，报 CRT 的三字母缩写写法（`"Norwegian Bokmål_Norway.850"` 报作 `"NOR_NOR.850"`）。
     *       这几种写法都表示不了的 locale，构造时就抛 `io_error`：报出的名字一定能交回本类。
     * @return 已解析的 locale 名字。
     * @throws io_error 若本对象处于 moved-from 状态。
     * @endif
     *
     * @lang{EN}
     * Return the **resolved** name of this locale's `LC_CTYPE` category.
     *
     * Not the argument it was built from, but the name the C library resolved it to: for a
     * locale constructed from `""` it is the concrete name the environment (on Windows, the
     * user default locale) resolved to at that time (e.g. `"C.UTF-8"`), and aliases are
     * normalized the way the platform normalizes them (glibc reports `"POSIX"` as `"C"`). The
     * result can be handed back as-is to this class or to `newlocale` to obtain the same
     * encoding, with one exception on glibc: when `LC_CTYPE` names a locale installed without
     * all its categories, handing the name back throws `io_error`. Both a locale built from
     * `""` (with only `LC_CTYPE` in the environment naming it) and one built from a composite
     * name can give such a name. It is what the wide standard streams' `code()` reports,
     * through `code_cvt::code()`.
     *
     * The name is taken from the `LC_CTYPE` category, the one that decides the encoding;
     * this class constructs with `LC_ALL_MASK`, so the categories normally agree (for the
     * exception see the macOS note below). The name is settled at construction and kept with
     * the object, a copy taking the same name along; no locale built in the process afterwards
     * changes it.
     *
     * @note The name comes from the backend under `common/platform/`, at construction: the
     *       glibc extension `nl_langinfo_l(_NL_LOCALE_NAME(LC_CTYPE), …)` on glibc; on macOS the
     *       name `newlocale` itself went by, which is the name given or, for `""`, the first of
     *       `LC_ALL`, `LC_CTYPE` and `LANG` that is set and not empty, `"C"` if none is (not
     *       `querylocale`: for `"C"` and `"POSIX"` it reports one buffer the two share, rewritten
     *       whenever the other one is built elsewhere and read half-written under concurrency);
     *       on Windows the name `setlocale(LC_CTYPE, nullptr)` reports. POSIX has no equivalent,
     *       so other C libraries (musl, say) are not supported.
     * @note macOS differs from glibc in two ways: aliases are not normalized, so `"POSIX"`
     *       comes back as `"POSIX"`; and `LC_CTYPE` may come from a locale that has that
     *       category alone, such as the `"UTF-8"` a wrapper built from `""` gets under
     *       `LC_CTYPE=UTF-8`, the other categories being `"C"`. Such a name can be handed back
     *       to this class just the same (see the constructor's note).
     * @note On Windows the name is spelled the CRT's way, e.g. `"English_United States.1252"`;
     *       the CRT does not know `"POSIX"`, so constructing from it throws. For the few locales
     *       the CRT reports by a name it cannot read back (on newer Windows, `"quc"` as
     *       `"K'iche'_Guatemala.1252"`), or reads back only in the thread that has just parsed it
     *       (a wrapper built from `"English_SHN"` as
     *       `"English_St Helena, Ascension, Tristan da Cunha.1252"`, see the constructor's note),
     *       the name is the one the wrapper was built from, or for a wrapper built from `""` the
     *       BCP-47 name (`"quc-Latn-GT"`, `"en-SH"`, say); either can be handed back just the
     *       same, as construction checks with the CRT made to parse it afresh. Only ASCII
     *       names are reported: the CRT reads a narrow name with the calling thread's code
     *       page, so a CRT name with non-ASCII characters (`"Norwegian Bokmål_Norway.1252"`)
     *       names no locale in a thread of another code page, and the BCP-47 name is reported
     *       instead (`"nb-NO"`, or `"nb-NO.utf8"` for UTF-8). A BCP-47 name gives the locale's
     *       default ANSI code page or UTF-8 only; a locale built with another code page whose
     *       name has non-ASCII characters is reported by the CRT's three-letter abbreviation
     *       (`"Norwegian Bokmål_Norway.850"` as `"NOR_NOR.850"`). A locale none of these
     *       spells is refused at construction with `io_error`, so the name reported can always
     *       be handed back.
     * @return The resolved locale name.
     * @throws io_error If this object is in a moved-from state.
     * @endif
     */
    [[nodiscard]] std::string ctype_name() const
    {
        if (!c_locale)
            throw io_error("clocale_wrapper::ctype_name: wrapper is in moved-from state");

        return m_ctype_name;
    }

    /**
     * @lang{ZH}
     * 同 `ctype_name()`。
     *
     * @deprecated 改用 `ctype_name()`：名字取自 `LC_CTYPE` 一个类别，叫 `name` 容易误以为是整个
     *             locale 的名字（复合 locale 时尤其不是）。3.0 删除。
     * @endif
     *
     * @lang{EN}
     * The same as `ctype_name()`.
     *
     * @deprecated Use `ctype_name()`: the name is `LC_CTYPE`'s alone, and `name` reads as the
     *             name of the whole locale, which for a composite locale it is not. To be
     *             removed in 3.0.
     * @endif
     */
    [[deprecated("use ctype_name(): the name is LC_CTYPE's")]] [[nodiscard]] std::string name() const
    {
        return ctype_name();
    }

    /**
     * @lang{ZH}
     * 本 locale 的窄字符编码是否为 UTF-8。
     *
     * 看的是 `LC_CTYPE` 类别——编码由它决定，与 `ctype_name()` 相同。
     *
     * @note glibc 上看 `nl_langinfo_l(CODESET, …)` 是否为 `"UTF-8"`。macOS 的 CODESET 由名字推出
     *       （不带编码后缀的 `"en_US"` 为空串，数据却是 UTF-8），要求名字不声明别的编码、且本
     *       locale 按 UTF-8 解出 2、3、4 字节的样例字符各一个；拿不准时为 `false`。Windows 上看
     *       构造时保存的 `LC_CTYPE` 代码页是否为 65001。`"C"` locale 在各平台上都不是 UTF-8。
     * @return 编码为 UTF-8 时为 `true`。
     * @throws io_error 若本对象处于 moved-from 状态。
     * @endif
     *
     * @lang{EN}
     * Whether this locale's narrow encoding is UTF-8.
     *
     * It is the `LC_CTYPE` category that is asked, the one that decides the encoding, as for
     * `ctype_name()`.
     *
     * @note On glibc this is whether `nl_langinfo_l(CODESET, …)` is `"UTF-8"`. macOS works
     *       that CODESET out from the name (`""` for `"en_US"`, without an encoding suffix,
     *       whose data is UTF-8), so there the name must claim no other encoding and this
     *       locale must decode a sample character of 2, 3 and 4 bytes as UTF-8 does; when in
     *       doubt the answer is `false`. On Windows it is whether the `LC_CTYPE` code page kept
     *       at construction is 65001. The `"C"` locale is not UTF-8 on any platform.
     * @return `true` if the encoding is UTF-8.
     * @throws io_error If this object is in a moved-from state.
     * @endif
     */
    [[nodiscard]] bool is_utf8() const
    {
        if (!c_locale)
            throw io_error("clocale_wrapper::is_utf8: wrapper is in moved-from state");

        return detail::clocale_ctype_is_utf8(c_locale);
    }

    /**
     * @lang{ZH}
     * 返回底层 C 库 locale 的句柄，供 IOv2 的平台后端调用接受 locale 参数的函数。
     *
     * POSIX 上是 `locale_t`；Windows 上是库内部的结构体指针，带有 NLS 接口要用的名字与代码页，
     * 只能交还给 IOv2 的后端。句柄仍归本对象所有：不得释放，本对象析构或被移走之后不得再用。
     * @return 句柄；本对象处于 moved-from 状态时为空。
     * @endif
     *
     * @lang{EN}
     * Returns the handle of the underlying C library locale, for IOv2's platform backends to
     * call the functions that take a locale.
     *
     * On POSIX it is a `locale_t`; on Windows it points to the library's own structure, which
     * carries the names and code pages the NLS functions need, and is of use only to IOv2's
     * backends. The handle stays owned by this object: do not free it, and do not use it once
     * this object is destroyed or moved from.
     * @return The handle; null if this object is in a moved-from state.
     * @endif
     */
    [[nodiscard]] detail::clocale_handle handle() const noexcept { return c_locale; }

private:
    // Declared first, so that a copy has its name before the locale it may have to free.
    std::string            m_ctype_name;   // settled at construction: see ctype_name()
    detail::clocale_handle c_locale;
};

/**
 * @lang{ZH}
 * 用于临时切换当前线程的 C locale 的 RAII 守卫。
 *
 * @note 此类不是线程安全的，因为：
 *       - 对象必须在同一个线程中构造和析构
 *       - 禁用复制和移动操作以防止跨线程使用
 *       - uselocale() 仅影响调用线程的语言环境
 *
 * @warning 守卫不持有 wrapper：POSIX 上守卫存续期间，线程用的就是 wrapper 自己的 locale 对象。
 *          wrapper 必须比守卫活得久，其间也不得被赋值或移走，否则线程用着已释放的 locale，属于
 *          未定义行为。以临时量构造守卫在编译期即被拒绝。Windows 后端按名字切换，不受此影响，
 *          但这条要求在各平台都成立。
 * @warning 同一线程上的守卫须按构造的逆序结束，即嵌套使用。每个守卫恢复的是它构造时线程所处的
 *          locale：外层守卫先结束的话，内层守卫结束时会把线程放回外层 wrapper 的 locale，而那个
 *          wrapper 按上一条只需比外层守卫活得久，此时可能已经销毁——POSIX 上线程便用着已释放的
 *          locale；Windows 上线程则停在外层的 locale 与 per-thread 模式里。用 `std::optional`、
 *          `std::unique_ptr` 等持有守卫、让它们不在作用域末尾结束时尤须注意。
 * @warning 守卫存续期间不要在本线程调 `setlocale`：两个平台的结果相反。POSIX 上它改的是全局
 *          locale，本线程在守卫期间看不到（`uselocale` 的优先），守卫结束后却仍在；查询
 *          `setlocale(LC_ALL, nullptr)` 报的也是全局 locale，不是守卫的。Windows 上线程处于
 *          per-thread 模式，它只改本线程，守卫结束时被丢掉；查询报的是守卫的 locale。
 *
 * @par 示例
 * @code
 *     clocale_wrapper zh_locale("zh_CN.UTF-8");
 *     {
 *         clocale_user guard(zh_locale);  // 切换到中文语言环境
 *         // ... 执行语言环境相关的操作 ...
 *     }  // 自动恢复之前的语言环境
 * @endcode
 * @endif
 *
 * @lang{EN}
 * RAII guard for temporarily switching the current thread's C locale.
 *
 * @note This class is NOT thread-safe in the sense that:
 *       - The object must be constructed and destructed in the SAME thread
 *       - Copy and move operations are disabled to prevent cross-thread usage
 *       - uselocale() only affects the calling thread's locale
 *
 * @warning The guard does not own the wrapper: on POSIX, while the guard lives, the thread runs
 *          on the wrapper's own locale object. The wrapper has to outlive the guard and must not
 *          be assigned to or moved from meanwhile; otherwise the thread uses a freed locale,
 *          which is undefined behavior. Constructing a guard from a temporary is rejected at
 *          compile time. The Windows backend switches by name and is not affected, but the
 *          requirement holds on every platform.
 * @warning Guards on one thread have to end in the reverse order of their construction, that
 *          is, nested. Each guard puts back the locale the thread had when it was constructed:
 *          if an outer guard ends first, the inner one, ending, puts the thread back on the
 *          outer wrapper's locale -- and that wrapper, needing by the warning above only to
 *          outlive the outer guard, may be gone by then. On POSIX the thread then uses a freed
 *          locale; on Windows it is left on the outer locale and in per-thread mode. Take care
 *          when guards are held in a `std::optional`, a `std::unique_ptr` or the like, so that
 *          they do not end at the end of a scope.
 * @warning Do not call `setlocale` on this thread while a guard lives: the two platforms do
 *          opposite things. On POSIX it changes the global locale, which this thread does not
 *          see during the guard (the `uselocale` one comes first) but which stays after it;
 *          a query `setlocale(LC_ALL, nullptr)` reports the global locale too, not the
 *          guard's. On Windows the thread is in per-thread mode, so it changes this thread
 *          alone and is dropped as the guard ends; a query reports the guard's locale.
 *
 * @par Example
 * @code
 *     clocale_wrapper zh_locale("zh_CN.UTF-8");
 *     {
 *         clocale_user guard(zh_locale);  // Switch to Chinese locale
 *         // ... locale-sensitive operations ...
 *     }  // Automatically restore previous locale
 * @endcode
 * @endif
 */
struct clocale_user
{
    /**
     * @lang{ZH}
     * 构造一个语言环境守卫，切换到指定的语言环境。
     * @param wrapper 要切换到的语言环境；本守卫存续期间须保持存活，见类说明
     * @throws io_error 如果 wrapper 处于 moved-from 状态；Windows 上 `setlocale` 拒绝切换也抛；原在
     *         per-thread 模式的线程，其 locale 事后恢复不了时（见析构函数的注记）也抛，线程不动
     * @throws std::bad_alloc Windows 上 CRT 内部分配失败（线程先恢复；恢复时又分配失败的，原在
     *         per-thread 模式的线程可能停在部分切换的 locale 上），或起不了确认恢复用的线程
     * @note 捕获当前线程的语言环境以便稍后恢复。POSIX 上用 `uselocale`；Windows 上让本线程进入
     *       per-thread locale 模式后 `setlocale`，只影响本线程，析构时连同模式一起恢复。
     * @endif
     *
     * @lang{EN}
     * Construct a locale guard that switches to the specified locale.
     * @param wrapper The locale to switch to; it has to stay alive while this guard does, see
     *        the class
     * @throws io_error If wrapper is in moved-from state; on Windows also if `setlocale`
     *         refuses the switch, or if a thread that was in per-thread mode could not be put
     *         back in its locale afterwards (see the destructor's note), the thread left alone
     * @throws std::bad_alloc On Windows, when an allocation fails inside the CRT (the thread is
     *         put back first; one failing there too may leave a thread that was in per-thread
     *         mode on a partly switched locale), or when the thread that checks the putting back
     *         cannot be started
     * @note Captures the current thread's locale for later restoration. On POSIX this is
     *       `uselocale`; on Windows the thread enters per-thread locale mode and calls
     *       `setlocale`, which affects this thread alone, and the destructor restores the
     *       mode along with the locale.
     * @endif
     */
    explicit clocale_user(const clocale_wrapper& wrapper)
        : old([&wrapper] {
              if (!wrapper.handle())
                  throw io_error("clocale_user: wrapper is in moved-from state");
              return detail::clocale_use(wrapper.handle());
          }())
    { }

    // A temporary wrapper would be freed while the thread still runs on its locale.
    clocale_user(const clocale_wrapper&&) = delete;

    // Non-copyable and non-movable to prevent cross-thread usage
    clocale_user(const clocale_user&) = delete;
    clocale_user& operator=(const clocale_user&) = delete;
    clocale_user(clocale_user&&) = delete;
    clocale_user& operator=(clocale_user&&) = delete;

    /**
     * @lang{ZH}
     * 恢复之前的语言环境。
     * @note 必须由构造此对象的同一个线程调用
     * @note Windows 上 CRT 内部分配失败时恢复可能不完整：没恢复到的类别停在本守卫切换到的 locale，
     *       析构无从报告。原在 per-thread 模式的线程，其 locale 名字切不回同一个 locale 时（见
     *       `clocale_wrapper` 构造函数的注记）改用 BCP-47 写法恢复，此后线程报出的名字就是这个写法；
     *       两者都不行的（名字只在本线程收得回，代码页又非默认 ANSI 代码页或 UTF-8），构造时已在
     *       另一个线程上查出，抛 `io_error` 而不切换。查过的答案每线程记住最近几个，同一个
     *       locale 不再重查。
     * @endif
     *
     * @lang{EN}
     * Restore the previous locale.
     * @note Must be called from the same thread that constructed this object
     * @note On Windows the restoration may be incomplete when an allocation fails inside the CRT:
     *       the categories it does not get to stay on the locale this guard switched to, and a
     *       destructor has nobody to tell. A thread that was in per-thread mode, whose locale's
     *       name does not give that locale back (see the `clocale_wrapper` constructor's note),
     *       is put back by a BCP-47 spelling, which it reports as its name from then on. Where
     *       neither does (a name taken back only in the thread, of a code page neither its
     *       default ANSI one nor UTF-8), construction has found it out on another thread and
     *       thrown `io_error` without switching. The last few answers are kept per thread,
     *       so the same locale is not checked again.
     * @endif
     */
    ~clocale_user() noexcept
    {
        detail::clocale_restore(old);
    }
private:
    detail::clocale_saved old;
};

namespace detail
{
/**
 * @lang{ZH}
 * 各线程共用的 `"C"` locale，供库内部以 `clocale_user` 切换过去，不必每次构造一个（Windows 上
 * 构造一个要来回切换线程的 locale）。只读，所以可以共用；首次使用时构造，永不析构：退出期间的
 * 静态析构函数里仍可能用到。每个模块各有一份也无妨。
 *
 * `numeric_conf` 构造时先调用它一次：首次构造若与别的线程的 `fork()` 重叠，子进程里再调用会永久
 * 等待，而标准流的 locale 在程序启动时就构造 `numeric_conf`，那时通常还没有别的线程。
 * @throws 与 `clocale_wrapper` 的构造函数相同；抛出后下次调用重新构造。
 * @endif
 *
 * @lang{EN}
 * The `"C"` locale all threads share, for the library to switch to with a `clocale_user` without
 * building one each time (which on Windows switches the thread's locale back and forth). It is
 * only read, which is what allows sharing it. Built at first use and never destroyed, as static
 * destructors may still need it during exit. One per module does no harm.
 *
 * `numeric_conf` calls it as it is constructed: if building it overlaps a `fork()` by another
 * thread, a call in the child waits forever, and the standard streams' locales construct a
 * `numeric_conf` at program start, when there usually are no other threads yet.
 * @throws What the `clocale_wrapper` constructor throws; the next call then builds it anew.
 * @endif
 */
inline const clocale_wrapper& c_clocale()
{
    // Never deleted on purpose: see above.
    static const auto* const loc = new clocale_wrapper("C"); // NOLINT(cppcoreguidelines-owning-memory)
    return *loc;
}
}
}
