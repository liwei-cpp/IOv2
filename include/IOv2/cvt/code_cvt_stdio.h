// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file code_cvt_stdio.h
 * @lang{ZH}
 * 支持运行时区域设置动态切换的字符编码转换器（code_cvt_stdio）及其配套类型定义文件。
 * 本文件在 `code_cvt` 的基础上增加了以下能力：
 * - `code_cvt_switch`：行为策略，用于在运行时切换字符编码（区域设置）。
 * - `code_cvt_stdio`：继承自 `code_cvt<KernelType, wchar_t>`，通过 `adjust()` 支持编码的
 *   动态切换；查询走 `retrieve()` + `code_cvt_access`（见 `code_cvt.h`）。
 * - `code_cvt_stdio_creator`：`code_cvt_stdio` 的工厂类，满足 `cvt_creator` 概念。
 * @endif
 *
 * @lang{EN}
 * Definition file for the character encoding converter with runtime locale switching
 * support (code_cvt_stdio) and its companion types. This file extends `code_cvt`
 * with the following capabilities:
 * - `code_cvt_switch`: Behavior policy for switching the character encoding (locale)
 *   at runtime.
 * - `code_cvt_stdio`: Inherits from `code_cvt<KernelType, wchar_t>` and supports dynamic
 *   encoding switching via `adjust()`; querying goes through `retrieve()` with
 *   `code_cvt_access` (see `code_cvt.h`).
 * - `code_cvt_stdio_creator`: Factory class for `code_cvt_stdio`, satisfying the
 *   `cvt_creator` concept.
 * @endif
 */
#pragma once
#include <IOv2/cvt/code_cvt.h>
#include <IOv2/device/std_device.h>

#include <concepts>
#include <cstddef>
#include <iterator>
#include <string>
#include <type_traits>
#include <utility>

namespace IOv2
{
/**
 * @lang{ZH}
 * 运行时区域设置切换的行为策略。
 * 将此策略传入 `code_cvt_stdio::adjust()` 可在运行时动态更换字符编码（区域设置）。
 * 切换时要求编码转换状态处于初始状态；切换操作提供强异常安全保证。
 * @endif
 *
 * @lang{EN}
 * Behavior policy for runtime locale switching.
 * Passing this policy to `code_cvt_stdio::adjust()` dynamically replaces the
 * character encoding (locale) at runtime. The encoding conversion state must be
 * in its initial state at the time of switching. The switch operation provides
 * the strong exception safety guarantee.
 * @endif
 */
struct code_cvt_switch : cvt_behavior
{
    /**
     * @lang{ZH}
     * 以指定的区域设置名称构造切换策略。
     *
     * @param p_code 目标区域设置名称（如 "zh_CN.UTF-8"）。
     * @endif
     *
     * @lang{EN}
     * Construct the switching policy with the specified locale name.
     *
     * @param p_code Target locale name (e.g., "zh_CN.UTF-8").
     * @endif
     */
    explicit code_cvt_switch(std::string p_code)
        : code(std::move(p_code)) {}

    std::string code; ///< 目标区域设置名称 / Target locale name.
};

/**
 * @lang{ZH}
 * 支持运行时区域设置动态切换的字符编码转换器（char <-> wchar_t）。
 *
 * 继承自 `code_cvt<KernelType, wchar_t>`，并通过覆写 `adjust()` 支持在任意时刻切换
 * 字符编码（区域设置）：向 `adjust()` 传入 `code_cvt_switch` 策略即可。查询当前编码用
 * `retrieve()` + `code_cvt_access`，报的是内核实际持有的 locale 的名字。
 *
 * 本类专用于标准流：底层设备只能是 `std_input_device` / `std_output_device` /
 * `std_error_device`。这类设备是无状态的 fd 包装，缺省构造的对象与被替换的对象指向同一个
 * fd，于是「转换器 tainted 后缺省构造一个设备重新 `attach()`」等价于就地重新初始化——
 * 本类据此在 `put`/`get`/`flush`/`adjust` 入口自动恢复：发现 `is_tainted()` 即先重新附接
 * 同一 fd（`attach()` + `bos()` + `main_cont_beg()`），再执行本次操作。调用方（标准流对象）
 * 因此只需 `clear()` 状态位即可继续，与 `std::wcout`/`std::wcin` 的用法一致；出错那一批里
 * 尚未提交的数据随 taint 丢失，已提交到根转换器的数据在重新附接时写给设备，随后对设备
 * `dflush()` 一次。对 stdout / stderr 这就是 `fflush` 整个 `FILE`：stdio 里不属于本流的字节
 * （例如 `printf` 的）随之落盘，fd 不可写时一并丢失（它们在下一次冲刷时本也会丢），失败记在
 * 本流的状态位上。同步模式下输出哨兵在每次插入结束时都会 `flush()`，所以这次重新附接就发生在
 * 出错的那次插入内部，而不是 `clear()` 之后的下一次操作。对 `mem_device`
 * 之类有内容的设备，这样的重新附接会换成一个空设备，因此不允许。
 *
 * 本类不接受状态依赖的编码（如 ISO-2022-JP）：构造时遇到则改用 `"C"`，`adjust()` 切换到
 * 则抛出 `cvt_error`、不切换。移位状态只记在各自的内核里，而一个 fd 由多个写端共用
 * （如 stderr 由 `wcerr` 与 `wclog`，以及 `cerr`、`fprintf(stderr, ...)` 共用），写失败后
 * 也无从得知 fd 停在哪个移位状态，
 * 交错输出因此无法可靠地解码。
 *
 * @tparam KernelType 底层 I/O 转换器类型，须满足 `io_converter` 概念；
 *                    其 `internal_type` 须为 `char`，`device_type` 须为上述三种标准设备之一。
 *
 * @note 线程安全性：本类**不是**线程安全的。多线程并发访问同一实例须通过外部同步机制保护。
 * @endif
 *
 * @lang{EN}
 * Character encoding converter with runtime locale switching support (char <-> wchar_t).
 *
 * Inherits from `code_cvt<KernelType, wchar_t>` and overrides `adjust()` so the character
 * encoding (locale) can be switched at any time: pass it a `code_cvt_switch` policy. The
 * current encoding is queried through `retrieve()` with a `code_cvt_access`, which
 * reports the name of the locale the kernel actually holds.
 *
 * This class is for the standard streams only: the underlying device must be
 * `std_input_device` / `std_output_device` / `std_error_device`. Those devices are
 * stateless fd wrappers -- a default-constructed one refers to the same fd as the one it
 * replaces -- so "default-construct a device and `attach()` it once the converter is
 * tainted" amounts to re-initializing in place. The class uses that to recover on its
 * own at the `put`/`get`/`flush`/`adjust` entry points: when `is_tainted()` it first
 * reattaches the same fd (`attach()` + `bos()` + `main_cont_beg()`), then performs the
 * operation. The caller (a standard stream object) therefore only has to `clear()` its
 * state bits to carry on, the same way `std::wcout`/`std::wcin` are used; what the
 * failing batch had not yet committed is lost with the taint, what had reached the root
 * converter is written to the device by the reattach, which then `dflush()`es the device
 * once. On stdout / stderr that is an `fflush` of the whole `FILE`: bytes in stdio that
 * are not this stream's (`printf`'s, say) land with it, or are lost with it when the fd
 * cannot be written -- as they would be at the next flush anyway -- and the failure is
 * recorded in this stream's state bits. In synchronized mode the output sentry calls
 * `flush()` at the end of every insertion, so the reattach happens inside the failing
 * insertion itself rather than at the next operation after `clear()`. A device with
 * content of its own, such as
 * `mem_device`, would be swapped for an empty one by such a reattach, hence the
 * restriction.
 *
 * The class takes no state-dependent encoding (ISO-2022-JP, say): one given at
 * construction is replaced by `"C"`, and `adjust()` switching to one throws `cvt_error`
 * and switches nothing. The shift state lives in each converter's own kernel while one
 * fd is shared by several writers (stderr by `wcerr` and `wclog`, as well as `cerr` and
 * `fprintf(stderr, ...)`),
 * and after a failed write there is no knowing which shift state the fd was left in, so
 * interleaved output cannot be decoded reliably.
 *
 * @tparam KernelType Underlying I/O converter type, must satisfy the `io_converter`
 *                    concept; its `internal_type` must be `char` and its `device_type`
 *                    one of the three standard devices above.
 *
 * @note Thread Safety: This class is NOT thread-safe. Concurrent access to the same
 *       instance from multiple threads requires external synchronization.
 * @endif
 */
template <io_converter KernelType>
    requires (std::is_same_v<typename KernelType::device_type, std_input_device> ||
              std::is_same_v<typename KernelType::device_type, std_output_device> ||
              std::is_same_v<typename KernelType::device_type, std_error_device>)
class code_cvt_stdio : public code_cvt<KernelType, wchar_t>
{
private:
    using BT = code_cvt<KernelType, wchar_t>;

    // recover() reattaches a default-constructed device of the same type.
    static_assert(std::is_default_constructible_v<typename KernelType::device_type>,
                  "code_cvt_stdio: the device must be default-constructible");

public:
    /**
     * @lang{ZH}
     * 以指定的底层内核和初始区域设置名称构造转换器。
     *
     * @param kernel 底层 I/O 转换器实例（移动传入）。
     * @param code   初始区域设置名称（如 "zh_CN.UTF-8"）。编码是状态依赖的则改用 `"C"`。
     * @endif
     *
     * @lang{EN}
     * Construct the converter with the specified underlying kernel and initial locale name.
     *
     * @param kernel Underlying I/O converter instance (moved in).
     * @param code   Initial locale name (e.g., "zh_CN.UTF-8"). A state-dependent encoding
     *               is replaced by `"C"`.
     * @endif
     */
    code_cvt_stdio(KernelType kernel, const std::string& code)
        : BT(std::move(kernel), code)
    {
        if (this->m_cvt_kernel.is_state_dep())
            this->m_cvt_kernel = codecvt_kernel<char, wchar_t>("C");
    }

    code_cvt_stdio(const code_cvt_stdio& val) = default;
    code_cvt_stdio& operator=(const code_cvt_stdio& val) = default;
    code_cvt_stdio(code_cvt_stdio&& val) = default;
    code_cvt_stdio& operator=(code_cvt_stdio&& val) = default;
    ~code_cvt_stdio() = default;

public:
    /**
     * @lang{ZH}
     * @brief 同 `code_cvt::put`，但转换器 tainted 时先重新附接同一 fd 再写（见类文档）。
     * @endif
     * @lang{EN}
     * @brief As `code_cvt::put`, but reattaches the same fd first when the converter is
     * tainted (see the class documentation).
     * @endif
     */
    void put(const typename BT::internal_type* to, std::size_t to_size)
        requires (cvt_cpt::support_put<KernelType>)
    {
        if (this->is_tainted()) recover();
        BT::put(to, to_size);
    }

    /**
     * @lang{ZH}
     * @brief 同 `code_cvt::get`，但转换器 tainted 时先重新附接同一 fd 再读（见类文档）。
     * @endif
     * @lang{EN}
     * @brief As `code_cvt::get`, but reattaches the same fd first when the converter is
     * tainted (see the class documentation).
     * @endif
     */
    std::size_t get(typename BT::internal_type* to, std::size_t to_max)
        requires (cvt_cpt::support_get<KernelType>)
    {
        if (this->is_tainted()) recover();
        return BT::get(to, to_max);
    }

    /**
     * @lang{ZH}
     * @brief 同 `code_cvt::flush`，但转换器 tainted 时先重新附接同一 fd（见类文档）。
     * 不在输出方向时什么也不做，也不重新附接：没有待写的数据，与 `abs_cvt::flush` 的规则一致。
     * @endif
     * @lang{EN}
     * @brief As `code_cvt::flush`, but reattaches the same fd first when the converter is
     * tainted (see the class documentation). Not facing output, it does nothing and does not
     * reattach either: there is nothing to write, the same rule as `abs_cvt::flush`.
     * @endif
     */
    void flush()
        requires (cvt_cpt::support_put<KernelType>)
    {
        if (this->m_io_status != io_status::output) return;
        if (this->is_tainted()) recover();
        BT::flush();
    }

    /**
     * @lang{ZH}
     * @brief 接手上层退回的字符 `[first, last)`：重新编码成字节，经下层的 `cvt_reader::unget()`
     * 交给下层。
     *
     * 下一次读取解码这些字节，先得到这些字符。要么全部退回，要么什么也不做：全部编码成功才
     * 交给下层，失败时抛出，下层与本层的状态都不变。只有 `cvt_reader` 提供 `unget()` 的下层
     * （`stdin_root_cvt`）才可用。
     *
     * @note 退回的是重新编码的结果：同一字符有多种字节表示的编码（CP932、Big5-HKSCS 的重复
     *       码位）可能换成另一种表示。之后若 `adjust()` 切换了编码，这些字节按新编码解码。
     * @throws cvt_error 转换器 tainted、编码转换状态不在初始状态，或有字符无法编码。
     * @throws std::bad_alloc 内存不足。
     * @endif
     * @lang{EN}
     * @brief Takes the characters `[first, last)` handed back from above: encodes them again and
     * passes the bytes to the layer below through its `cvt_reader::unget()`.
     *
     * The next read decodes those bytes and gets these characters first. It is all or nothing:
     * the layer below gets the bytes only once every character is encoded, and a failure throws
     * with that layer and this one unchanged. Available only over a layer whose `cvt_reader`
     * offers `unget()` (`stdin_root_cvt`).
     *
     * @note What goes back is the result of encoding again: an encoding with several byte forms
     *       for one character (the duplicate code points of CP932 and Big5-HKSCS) may come back
     *       in another form. Should `adjust()` switch the encoding afterwards, the bytes decode
     *       by the new one.
     * @throws cvt_error The converter is tainted, the encoding conversion state is not initial,
     *         or a character cannot be encoded.
     * @throws std::bad_alloc Out of memory.
     * @endif
     */
    template <std::bidirectional_iterator It>
        requires (std::same_as<std::iter_value_t<It>, wchar_t> &&
                  requires (cvt_reader<KernelType>& r, char* p) { r.unget(p, p); })
    void unget(It first, It last)
    {
        if (this->is_tainted() || !this->m_cvt_kernel.is_init_state())
            throw cvt_error("code_cvt_stdio::unget fail: invalid state");

        // The kernel takes a contiguous run; epc() bytes per character leave room for all.
        const std::wstring chars(first, last);
        std::string bytes(chars.size() * this->m_cvt_kernel.epc(), '\0');
        const wchar_t* from = chars.data();
        char* to = bytes.data();
        if (!this->m_cvt_kernel.out_helper(from, from + chars.size(), to, to + bytes.size()))
            throw cvt_error("code_cvt_stdio::unget fail: cannot encode");

        BT::kernel_reader().unget(bytes.data(), to);
    }

public:
    /**
     * @lang{ZH}
     * 响应行为策略调用，支持运行时切换字符编码。
     *
     * 若 `acc` 为 `code_cvt_switch` 类型，则执行区域设置切换：
     * 用 `acc.code` 构造新的 `codecvt_kernel` 并原子地替换当前内核。
     * 转换器 tainted 时先重新附接同一 fd（见类文档），之后要求编码转换状态（`m_cvt_kernel`）
     * 处于初始状态，否则抛出异常。缓冲里还没解码的字节（包括停在半个字符前的那几个）
     * 留在原处，此后按新编码解码。新内核在提交前构造完毕，
     * 替换本身是 `noexcept` 的移动赋值，故提供强异常安全保证。
     * 无论 `acc` 类型如何，最终均链式调用基类 `BT::adjust(acc)`。
     *
     * @param acc 行为策略对象。`acc.code` 为 `""` 时按 POSIX 规则查环境，转换器此后持有
     *            的是查到的具体 locale，`retrieve()` 报的也是它，不是 `""`。
     *
     * @throws cvt_error 若当前编码转换状态不处于初始状态，或 `acc.code`
     *         的编码是状态依赖的；此时不切换。
     * @endif
     *
     * @lang{EN}
     * Respond to a behavior policy call, supporting runtime character encoding switching.
     *
     * If `acc` is of type `code_cvt_switch`, performs a locale switch: constructs a
     * new `codecvt_kernel` from `acc.code` and atomically replaces the current kernel.
     * A tainted converter is first reattached to the same fd (see the class
     * documentation); after that the encoding conversion state (`m_cvt_kernel`) must be
     * in its initial state at the time of switching, otherwise an exception is thrown.
     * Bytes in the buffer not yet decoded (those before which a read stopped short of a
     * whole character among them) stay where they are and decode by the new encoding.
     * The new kernel is built before anything is committed and the replacement itself is
     * a `noexcept` move-assign, so the strong exception guarantee holds.
     * In all cases the call is forwarded to the base-class `BT::adjust(acc)`.
     *
     * @param acc Behavior policy object. An `acc.code` of `""` means "look at the
     *            environment" per POSIX; the converter then holds whatever concrete locale
     *            that resolved to, and `retrieve()` reports that name, not `""`.
     *
     * @throws cvt_error If the encoding conversion state is not in its initial state or the
     *         encoding of `acc.code` is state-dependent; nothing is switched then.
     * @endif
     */
    void adjust(const cvt_behavior& acc)
    {
        if (this->is_tainted()) recover();
        if (const auto* ptr = dynamic_cast<const code_cvt_switch*>(&acc); ptr)
        {
            if (!this->m_cvt_kernel.is_init_state())
                throw cvt_error("code_cvt_stdio::adjust fail: invalid state");
            // Build the new kernel before committing: the commit move below MUST be
            // noexcept, otherwise a partial throw would leave the converter without a
            // usable kernel.
            static_assert(
                std::is_nothrow_move_assignable_v<codecvt_kernel<char, wchar_t>>,
                "codecvt_kernel<char, wchar_t> move-assign must be noexcept; "
                "otherwise code_cvt_stdio::adjust loses its strong exception guarantee");
            codecvt_kernel<char, wchar_t> new_kernel(ptr->code);
            if (new_kernel.is_state_dep())
                throw cvt_error("code_cvt_stdio::adjust fail: state-dependent encoding");
            this->m_cvt_kernel = std::move(new_kernel);
        }
        return BT::adjust(acc);
    }

private:
    /**
     * @lang{ZH}
     * @brief 把 tainted 的转换器重新附接到同一 fd 并重新初始化。
     *
     * 等价于 `iochannel::attach()` 对本层做的事：`attach()` 装入缺省构造的同 fd 设备
     * （其内部先 `detach()` 旧设备、刷出根转换器里已提交的数据、清除 taint），再
     * `bos()` + `main_cont_beg()` 回到主内容阶段。旧设备的刷新若再次失败（fd 仍不可写），
     * `attach()` 原样抛出、taint 保持——下一次入口会再试，届时未刷出的数据已被 `detach()`
     * 丢弃，重新附接得以完成。
     * @endif
     *
     * @lang{EN}
     * @brief Reattaches a tainted converter to the same fd and re-initializes it.
     *
     * Equivalent to what `iochannel::attach()` does for this layer: `attach()` installs a
     * default-constructed device on the same fd (internally detaching the old one, which
     * flushes what the root converter had committed and clears the taint), then `bos()` +
     * `main_cont_beg()` return to the main-content phase. If flushing the old device fails
     * again (the fd is still unwritable) `attach()` propagates that and the taint stays;
     * the next entry retries, by which time `detach()` has dropped the unflushed bytes and
     * the reattach goes through.
     * @endif
     */
    void recover()
    {
        this->attach(typename BT::device_type{});
        this->bos();
        this->main_cont_beg();
    }
};

/**
 * @lang{ZH}
 * `code_cvt_stdio` 转换器的工厂类。
 * 持有一个区域设置名称，并通过 `create()` 方法为给定底层内核生成
 * `code_cvt_stdio` 实例。满足 `cvt_creator` 概念。
 * @endif
 *
 * @lang{EN}
 * Factory class for `code_cvt_stdio` converters.
 * Holds a locale name and creates `code_cvt_stdio` instances for a given
 * underlying kernel via the `create()` method. Satisfies the `cvt_creator` concept.
 * @endif
 */
class code_cvt_stdio_creator
{
public:
    using category = CvtCreatorCategory;

    /**
     * @lang{ZH}
     * 以指定的区域设置名称构造工厂实例。
     *
     * @param name 区域设置名称，将在每次调用 `create()` 时传递给所创建的 `code_cvt_stdio`。
     * @endif
     *
     * @lang{EN}
     * Construct the factory with the specified locale name.
     *
     * @param name Locale name to be passed to each `code_cvt_stdio` instance
     *             created by `create()`.
     * @endif
     */
    explicit code_cvt_stdio_creator(std::string name)
        : m_name(std::move(name)) {}

    code_cvt_stdio_creator(const code_cvt_stdio_creator&) = default;
    code_cvt_stdio_creator(code_cvt_stdio_creator&&) = default;
    code_cvt_stdio_creator& operator=(const code_cvt_stdio_creator&) = default;

    // Not defaulted: a self-move would empty the name. Self-move changes nothing.
    code_cvt_stdio_creator& operator=(code_cvt_stdio_creator&& val) noexcept
    {
        if (this != &val)
            m_name = std::move(val.m_name);
        return *this;
    }

    /**
     * @lang{ZH}
     * 为指定的底层内核创建一个 `code_cvt_stdio` 实例。
     * 要求 `TKernel::internal_type` 为 `char`（由 `static_assert` 在编译期强制检查）。
     *
     * @tparam TKernel 底层 I/O 转换器类型，须满足 `io_converter` 概念。
     * @param  kernel  底层转换器实例（完美转发）。
     *
     * @return 已配置区域设置的 `code_cvt_stdio<TKernel>` 实例。
     * @endif
     *
     * @lang{EN}
     * Create a `code_cvt_stdio` instance for the specified underlying kernel.
     * Requires `TKernel::internal_type` to be `char` (enforced by `static_assert`
     * at compile time).
     *
     * @tparam TKernel Underlying I/O converter type, must satisfy the `io_converter` concept.
     * @param  kernel  Underlying converter instance (perfect-forwarded).
     *
     * @return A `code_cvt_stdio<TKernel>` instance configured with the stored locale name.
     * @endif
     */
    template <io_converter TKernel>
    auto create(TKernel&& kernel) const
    {
        static_assert(std::is_same_v<typename TKernel::internal_type, char>);
        return code_cvt_stdio{std::forward<TKernel>(kernel), m_name};
    }
private:
    std::string m_name; ///< 区域设置名称 / Locale name.
};
}
