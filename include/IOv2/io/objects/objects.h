// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file objects.h
 * @lang{ZH}
 * 本库标准流的入口：带来八个全局流对象——`cin` / `cout` / `cerr` / `clog` 与四个宽字符对应物
 * `wcin` / `wcout` / `wcerr` / `wclog`（定义在 `in_impl.h` 与 `out_impl.h`）——以及一次切换全部
 * 八个流的自由函数 `sync_with_stdio()` 与它的失败报告类型 `sync_error`。调用时机见
 * `stdin_api::sync_with_stdio`。
 *
 * 本头文件还包含 `IOv2/io/istream.h` 与 `IOv2/io/ostream.h`，因此四个不带参数的操纵符 `ws` /
 * `endl` / `ends` / `flush` 随之可用。这是入口有意做的 re-export：两个实现头只带流对象本身。
 *
 * @note **本头文件只带来流对象，不带来「往流里写一个数或一个字符串」的能力。** 与
 *       `IOv2/io/ostream.h` 一样，它不包含 `IOv2/io/traits/arithmetic.h` 与
 *       `IOv2/io/traits/char_and_str.h`，因此只 `#include <IOv2/io/objects/objects.h>` 时
 *       `cout << 42`、`cout << "abc"` 都编译不过，而 `cout << endl` 可以。这是按值类型选配的
 *       一贯做法（见 `IOv2/io/traits/traits_base.h`）：要读写哪类值就包哪个 traits 头，本文件
 *       不替你决定。
 * @note 八个流对象是进程级单例，但「一份」的范围随构建模式而变：`IOV2_SHARED` 下它们是
 *       `libiov2.so` 里唯一的一份，头文件模式下是本程序内的 `inline` 变量。`IOV2_SHARED`
 *       必须在同一次链接的所有翻译单元里口径一致，见 `IOv2/common/iov2_export.h` 的 `@warning`。
 *       以 `dlopen(RTLD_LOCAL)` 载入的头文件模式插件：gcc 把 `inline` 变量发成 STB_GNU_UNIQUE，
 *       动态链接器跨模块合并成一份；clang 发成普通弱对象，**每个插件各有一套**八个流与
 *       `tie_graph_mutex()`，跨插件互相 `tie` 的流各持各的锁（实测）。
 *       **多模块（含插件）必须使用 `IOV2_SHARED`**，header-only 只适用于单一模块，见 README「使用方式」。
 * @note **哪些静态对象的构造 / 析构里可以用这八个流**：口径与 `std::cout`
 *       （[iostream.objects.overview]/3）相同——**同一个翻译单元里、定义在本头文件之后**的
 *       静态对象可以。它们的析构也一样安全：八个流退出时不析构（见 `out_impl.h` 的 `@note`）。
 *       其它两种形态取决于实现的初始化顺序，标准只保证 [basic.start.dynamic]/3.3 的
 *       indeterminately sequenced：不包含本头文件的翻译单元里的静态对象（实测取决于 `.o` 的
 *       链接顺序），以及**定义在本头文件包含之前**的静态对象（gcc 15 上是空引用，clang 21 上
 *       正常——两家都合规）。这两种形态请改用函数内静态量（首次使用时才构造）。
 * @note 各流类型的 `init`（如 `cout_t::init`）按引用计数工作：头文件模式下照
 *       `std::ios_base::Init` 的习惯另外构造一个是无害的，它不重建、也不提前收尾正在使用的流
 *       （见 `IOv2/common/sing_temp.h` 的 `init`）。`IOV2_SHARED` 下不要构造：消费者模块里
 *       它会另造一份流，`get()` 拿到的不是 `libiov2.so` 里的那一个。
 * @note **Windows 上的换行与控制台**：八个流站在 CRT 的 fd 0/1/2 上，沿用它们的翻译模式，本库
 *       不调 `_setmode`（那会改变进程全局状态，影响程序自己的 C stdio）。缺省的文本模式下，读时
 *       `\r\n` 变成 `\n`，0x1A（Ctrl+Z）当作文件结束——管道与重定向的文件上也是；写时 `\n`
 *       变成 `\r\n`。这与 C stdio、MSVC STL 的 `std::cout` 一致。要经标准流传二进制数据，程序须
 *       自己把相应 fd `_setmode` 成 `_O_BINARY`，这同时影响它的 C stdio。
 *       宽字符流按初始 `LC_CTYPE` 编码（见 `initial_locale_name`；没有设置 locale 环境变量时是
 *       系统的 ANSI 代码页，不论用户缺省 locale 是哪个），窄字符流原样写字节；控制台则按自己的代码页
 *       （`GetConsoleOutputCP`，缺省为 OEM 代码页）解释收到的字节。两者不同时（如西文系统上
 *       1252 对 437），非 ASCII 字符在控制台上显示错，重定向到文件或管道时不受影响。这与 C
 *       stdio、MSVC STL 一样；可用 `chcp 65001` 配合 UTF-8 的 locale，或由程序调用
 *       `SetConsoleOutputCP`。
 * @endif
 *
 * @lang{EN}
 * The entry point for this library's standard streams: brings in the eight global stream
 * objects -- `cin` / `cout` / `cerr` / `clog` and the four wide-character counterparts
 * `wcin` / `wcout` / `wcerr` / `wclog` (defined in `in_impl.h` and `out_impl.h`) -- along
 * with the free function `sync_with_stdio()` that switches all eight at once and its failure
 * report `sync_error`. See `stdin_api::sync_with_stdio` for when to call it.
 *
 * This header also includes `IOv2/io/istream.h` and `IOv2/io/ostream.h`, so the four
 * parameterless manipulators `ws` / `endl` / `ends` / `flush` come with it. That re-export is
 * deliberate and belongs to the entry point: the two implementation headers bring in the
 * stream objects alone.
 *
 * @note **This header brings in the stream objects, not the ability to write a number or a
 *       string to one.** Like `IOv2/io/ostream.h`, it does not include
 *       `IOv2/io/traits/arithmetic.h` or `IOv2/io/traits/char_and_str.h`, so with
 *       `#include <IOv2/io/objects/objects.h>` alone `cout << 42` and `cout << "abc"` do not
 *       compile while `cout << endl` does. That is the library's usual
 *       opt-in-per-value-type arrangement (see `IOv2/io/traits/traits_base.h`): include the
 *       traits header for the kind of value you mean to read or write; this file does not
 *       choose for you.
 * @note The eight stream objects are process-wide singletons, but what "one" spans depends on
 *       the build mode: under `IOV2_SHARED` they are the single copy inside `libiov2.so`,
 *       and in header-only mode they are `inline` variables of the program itself.
 *       `IOV2_SHARED` must be defined consistently across every translation unit of a single
 *       link; see the `@warning` in `IOv2/common/iov2_export.h`.
 *       Header-only plugins loaded with `dlopen(RTLD_LOCAL)`: gcc emits `inline` variables as
 *       STB_GNU_UNIQUE, which the dynamic linker merges into one copy across modules; clang
 *       emits plain weak objects, so **each plugin has its own** eight streams and
 *       `tie_graph_mutex()`, and streams tied across plugins each hold a different lock
 *       (measured). **With more than one module (plugins included), `IOV2_SHARED` is
 *       required**; header-only is for a single module only (see the README's usage modes).
 * @note **Which static objects may use the eight streams from their constructors and
 *       destructors**: the same scope `std::cout` gives ([iostream.objects.overview]/3) --
 *       a static object **defined after this header is included, in the same translation
 *       unit**. Its destructor is as safe, since the eight are not destroyed at exit (see
 *       the `@note` in `out_impl.h`). The other two shapes depend on the implementation's
 *       initialization order, the standard guaranteeing only [basic.start.dynamic]/3.3,
 *       indeterminately sequenced: a static object in a translation unit that does not
 *       include this header (measured to depend on the link order of the `.o` files), and
 *       one **defined before this header is included** (a null reference on gcc 15, fine on
 *       clang 21 -- both conforming). Use a function-local static, constructed on first use,
 *       for those two.
 * @note Each stream type's `init` (such as `cout_t::init`) is reference-counted: in
 *       header-only mode constructing another one, as is customary with
 *       `std::ios_base::Init`, is harmless -- it neither rebuilds nor winds up the stream in
 *       use (see `init` in `IOv2/common/sing_temp.h`). Do not construct one under
 *       `IOV2_SHARED`: in a consumer module it builds a separate stream, and `get()` returns
 *       that one, not the one in `libiov2.so`.
 * @note **Newlines and the console on Windows**: the eight streams sit on the CRT's fds
 *       0/1/2 and keep their translation mode; this library does not call `_setmode`, which
 *       would change process-wide state the program's own C stdio relies on. In the default
 *       text mode a read turns `\r\n` into `\n` and takes 0x1A (Ctrl+Z) as end of file --
 *       on pipes and redirected files too -- and a write turns `\n` into `\r\n`, as C stdio
 *       and the MSVC STL's `std::cout` do. To pass binary data through a standard stream, a
 *       program has to `_setmode` that fd to `_O_BINARY` itself, which affects its C stdio
 *       as well.
 *       The wide streams encode by the initial `LC_CTYPE` (see `initial_locale_name`; with no
 *       locale variable set, the system's ANSI code page, whatever the user's default locale
 *       is), the narrow ones write their bytes as they are, and a console reads what it
 *       receives in its own code page (`GetConsoleOutputCP`, the OEM code page by default).
 *       Where the two differ (1252 against 437 on a Western system, say), characters beyond
 *       ASCII show wrongly on the console; output redirected to a file or a pipe is
 *       unaffected. C stdio and the MSVC STL behave the same; `chcp 65001` with a UTF-8
 *       locale, or the program calling `SetConsoleOutputCP`, are the remedies.
 * @endif
 */
#pragma once

#include <IOv2/common/defs.h>
#include <IOv2/io/istream.h>
#include <IOv2/io/objects/in_impl.h>
#include <IOv2/io/objects/out_impl.h>
#include <IOv2/io/ostream.h>

#include <exception>
#include <string>
#include <utility>

namespace IOv2
{
/**
 * @lang{ZH}
 * @brief `sync_with_stdio()` 的失败报告：哪些标准流没能切换，以及各自的原因。
 *
 * 自由函数 `sync_with_stdio()` 对八个流逐个操作，它们彼此独立、没有先后关系，因此任何
 * 「只保留第一个异常」的做法都是在做任意选择。本类型把八个结果一并带出来：每个流一个
 * 具名成员，非空即该流失败、其中是它抛出的那个异常，空即该流已按要求切换。
 * `what()` 把失败的流名与各自的原因依次拼出，只 `log(e.what())` 的调用方也能看到全貌。
 *
 * 哪个流失败也记在**该流自己的状态位**上，那是权威来源；本异常只是当调用方武装了某个流的
 * `exceptions()` 掩码时，用来大声通知的通道。
 * @endif
 *
 * @lang{EN}
 * @brief How `sync_with_stdio()` reports failure: which standard streams did not switch, and why.
 *
 * The free `sync_with_stdio()` operates on the eight streams one by one. They are independent
 * of each other and have no order among them, so keeping "the first" exception would be an
 * arbitrary choice. This type carries all eight results instead: one named member per stream,
 * non-null meaning that stream failed and holding the exception it threw, null meaning it
 * switched as asked. `what()` spells out the failing streams and their reasons in turn, so a
 * caller that only does `log(e.what())` still sees the whole picture.
 *
 * Which stream failed is also recorded in **that stream's own state bits**, which are the
 * authoritative source; this exception is only the channel that speaks up when the caller has
 * armed a stream's `exceptions()` mask.
 * @endif
 */
class sync_error : public io_error
{
public:
    /**
     * @lang{ZH}
     * @brief 八个标准流各自的切换结果。
     *
     * 每个标准流一个成员（`cout_err` … `wcin_err`，以流名加 `_err` 命名）：非空为该流失败时
     * 抛出的异常，空为该流切换成功。
     * @endif
     *
     * @lang{EN}
     * @brief The switch outcome of each of the eight standard streams.
     *
     * One member per standard stream (`cout_err` ... `wcin_err`, named after the stream plus
     * `_err`): non-null is the exception that stream threw, null means it switched
     * successfully.
     * @endif
     */
    struct failures
    {
        std::exception_ptr cout_err;
        std::exception_ptr cerr_err;
        std::exception_ptr clog_err;
        std::exception_ptr wcout_err;
        std::exception_ptr wcerr_err;
        std::exception_ptr wclog_err;
        std::exception_ptr cin_err;
        std::exception_ptr wcin_err;

        /**
         * @lang{ZH}
         * @brief 检查是否有任何一个流失败。
         * @return 至少一个成员非空时为 `true`。
         * @endif
         *
         * @lang{EN}
         * @brief Checks whether any stream failed.
         * @return `true` if at least one member is non-null.
         * @endif
         */
        [[nodiscard]] bool any() const noexcept
        {
            return cout_err || cerr_err || clog_err || wcout_err
                || wcerr_err || wclog_err || cin_err || wcin_err;
        }
    };

    /**
     * @lang{ZH}
     * @brief 由八个流的结果构造异常。
     *
     * `what()` 的文本在这里一次拼好：依次列出失败的流名与各自异常的 `what()`。
     *
     * @param failed 八个流各自的结果，至少应有一个非空。
     * @endif
     *
     * @lang{EN}
     * @brief Constructs the exception from the outcome of the eight streams.
     *
     * The `what()` text is composed here once: the failing streams in turn, each with the
     * `what()` of its exception.
     *
     * @param failed The outcome of each of the eight streams; at least one should be non-null.
     * @endif
     */
    explicit sync_error(failures failed)
        : io_error(describe(failed))
        , m_failed(std::move(failed))
    {}

    /**
     * @lang{ZH}
     * @brief 获取八个流各自的结果。
     * @return 对 `failures` 的常引用。
     * @endif
     *
     * @lang{EN}
     * @brief Gets the outcome for each of the eight streams.
     * @return A const reference to the `failures`.
     * @endif
     */
    [[nodiscard]] const failures& failed() const noexcept { return m_failed; }

private:
    // Each reason is recovered by rethrowing the pointer and catching it -- which leaves the
    // pointer intact, so `failed()` still hands out every exception afterwards.
    static std::string describe(const failures& f)
    {
        std::string msg = "IOv2::sync_with_stdio failed for";
        bool first = true;

        const auto add = [&](const char* name, const std::exception_ptr& err)
        {
            if (!err) return;
            msg += first ? " " : "; ";
            first = false;
            msg += name;
            msg += ": ";
            try { std::rethrow_exception(err); }
            catch (const std::exception& e) { msg += e.what(); }
            catch (...) { msg += "unknown exception"; }
        };

        add("cout", f.cout_err);   add("cerr", f.cerr_err);   add("clog", f.clog_err);
        add("wcout", f.wcout_err); add("wcerr", f.wcerr_err); add("wclog", f.wclog_err);
        add("cin", f.cin_err);     add("wcin", f.wcin_err);
        return msg;
    }

    failures m_failed;
};

/**
 * @lang{ZH}
 * @brief 对全部八个标准流对象调用 `sync_with_stdio(sync)`。
 *
 * **八个流一律都会被尝试**：某个流失败不会妨碍其余的切换。输出流切到同步时把本流缓冲搬进
 * stdio 缓冲，这一步可能失败：失败先记在该流自己的状态位上，若它的 `exceptions()` 掩码含该位，
 * 它会抛出——本函数把这些异常收齐，最后抛一个 `sync_error`。默认掩码（`goodbit`）下本函数不抛
 * 这类异常，失败只体现在各流的状态位上；六个输出流一定切换，失败的只是交出积压字节那一步。
 * 输入流的切换没有可失败的步骤（见 `stdin_api::sync_with_stdio`）。
 *
 * 随时可调，与并发的读写安全竞争：输入流只翻根转换器上的一个标志，已缓冲的输入不丢
 * （见 `stdin_api::sync_with_stdio`）；输出流切到同步时把本流缓冲搬进 stdio 缓冲
 * （见 `stdout_api::sync_with_stdio`）。但切换可能要取某个流的锁：输出流切到同步时总是取
 * （已同步再调也一样），输入流在模式与当前不同时取；输出流切到不同步、输入流模式相同时都
 * 不取。取锁要等另一线程里正在进行的那次读写结束，若它阻塞在设备上（读在等输入，写遇到
 * 写满的管道或被暂停的终端），本函数就一直等到它返回——此时排在前面的流已经切换，排在
 * 后面的还没有。
 *
 * @param sync `true` 为同步（默认），`false` 为各流自行缓冲。
 * @throws sync_error 至少一个流失败，且该流的 `exceptions()` 掩码含相应的位。异常里带着八个流
 *         各自的结果（见 `sync_error::failed()`），`what()` 列出失败的流名与原因。
 * @endif
 *
 * @lang{EN}
 * @brief Calls `sync_with_stdio(sync)` on all eight standard stream objects.
 *
 * **All eight streams are attempted**: one that fails cannot keep the others from switching.
 * An output stream switching to synchronized hands its buffer over to stdio, and that can
 * fail: the failure is first recorded in that stream's own state bits, and if its
 * `exceptions()` mask includes the bit it throws -- this function collects those exceptions
 * and finally throws one `sync_error`. Under the default mask (`goodbit`) it throws no such
 * exception and the failures show up only as each stream's state bits; the six output streams
 * always switch, what can fail being only the hand-over of their pending bytes. Switching an
 * input stream has no step that can fail (see `stdin_api::sync_with_stdio`).
 *
 * It may be called at any time, safe against concurrent reads and writes: an input stream
 * only flips a flag on its root converter and loses none of its buffered input (see
 * `stdin_api::sync_with_stdio`); an output stream switching to synchronized moves its
 * buffer into stdio's (see `stdout_api::sync_with_stdio`). A switch may have to take a
 * stream's lock, though: an output stream switching to synchronized always takes it -- even
 * when it already is -- and an input stream takes it when the mode differs from the current
 * one; neither an output stream switching to unsynchronized nor an input stream already in
 * that mode takes it. Taking the lock waits for the read or write under way in another
 * thread, and if that one is blocked on the device (a read waiting for input, a write on a
 * full pipe or a paused terminal), this function waits until it returns -- with the streams
 * before that one already switched and the ones after it not yet.
 *
 * @param sync `true` for synchronized (the default), `false` for per-stream buffering.
 * @throws sync_error At least one stream failed and its `exceptions()` mask included the
 *         matching bit. The exception carries the outcome of all eight streams (see
 *         `sync_error::failed()`), and `what()` lists the failing streams and their reasons.
 * @endif
 */
inline void sync_with_stdio(bool sync = true)
{
    sync_error::failures failed;

    // Every stream is attempted, so one that throws cannot keep the others from
    // switching. Collecting costs nothing that can fail: assigning an exception_ptr
    // is noexcept, and the table is a local.
    const auto one = [sync](auto& stream, std::exception_ptr& slot) noexcept
    {
        try { stream.sync_with_stdio(sync); }
        catch (...) { slot = std::current_exception(); }
    };

    one(cout, failed.cout_err);
    one(cerr, failed.cerr_err);
    one(clog, failed.clog_err);

    one(wcout, failed.wcout_err);
    one(wcerr, failed.wcerr_err);
    one(wclog, failed.wclog_err);

    one(cin, failed.cin_err);
    one(wcin, failed.wcin_err);

    if (failed.any()) throw sync_error(std::move(failed));
}
}
