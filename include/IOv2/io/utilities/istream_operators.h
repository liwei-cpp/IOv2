// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file istream_operators.h
 * @lang{ZH}
 * 定义了输入流的格式化与非格式化提取设施。
 * 包含输入哨兵 `in_sentry`、输入流概念 `istream_type`、承载各类提取操作
 * （`get`/`peek`/`read`/`ignore`/`putback`）的 `istream_operators` 混入基类，
 * 以及提取运算符 `operator>>`：一条泛型的（把类型分派到扩展点
 * `io_traits<TChar, TValue>`），外加一条给 `ios_base` 函数指针操纵符的。
 * @endif
 *
 * @lang{EN}
 * Defines the formatted and unformatted extraction facilities for input streams.
 * Includes the input sentry `in_sentry`, the input-stream concept `istream_type`,
 * the `istream_operators` mix-in base that carries the various extraction operations
 * (`get`/`peek`/`read`/`ignore`/`putback`), and the extraction `operator>>`: one generic
 * (dispatching the type to the `io_traits<TChar, TValue>` extension point) plus one for
 * function-pointer `ios_base` manipulators.
 * @endif
 */
#pragma once

#include <IOv2/common/defs.h>
#include <IOv2/common/metafunctions.h>
#include <IOv2/facet/ctype.h>
#include <IOv2/io/io_base.h>
#include <IOv2/io/iochannel_iterator.h>
#include <IOv2/io/traits/traits_base.h>
#include <IOv2/locale/locale.h>

#include <concepts>
#include <cstddef>
#include <exception>
#include <iterator>
#include <mutex>
#include <optional>
#include <type_traits>
#include <utility>

namespace IOv2
{
/**
 * @lang{ZH}
 * @brief 输入操作的 RAII 哨兵：在每次提取操作的入口统一完成前置准备。
 *
 * 哨兵负责校验流的有效性、刷新关联（tie）流，并在需要时跳过前导空白，
 * 从而让每个提取操作以一致的前置条件开始。哨兵不可拷贝、不可移动。
 * @tparam TStream 关联的输入流类型。
 * @tparam involve_output 若为 `true`，表示该流同时支持输出，构造时会将底层缓冲区
 *                        切换到读取模式（`switch_to_get`）。
 * @endif
 *
 * @lang{EN}
 * @brief RAII sentry for input operations: performs the shared setup at the entry of
 *        every extraction operation.
 *
 * The sentry validates the stream, flushes the tied stream,
 * and optionally skips leading whitespace, so that each extraction begins with a
 * consistent set of preconditions. The sentry is neither copyable nor movable.
 * @tparam TStream The associated input stream type.
 * @tparam involve_output If `true`, the stream also supports output, and construction
 *                        switches the underlying buffer to get mode (`switch_to_get`).
 * @endif
 */
template <typename TStream, bool involve_output>
struct in_sentry
{
    /**
     * @lang{ZH}
     * @brief 构造输入哨兵：校验流、刷新关联流，并按需跳过前导空白。
     *
     * @warning **调用方必须已经持有 `is.io_mutex()`，必须有自己的 `catch`，且锁要持到那个 `catch`
     *          之后。** 哨兵自己不加锁：它在 `try` 块末尾就析构了，而 `catch` 里的
     *          `handle_exception` 需要在锁内更新流状态，才能让成功路径与失败路径对同一把
     *          `io_mutex()` 的可见性保持一致。把异常留给外层的 `catch`（例如运算符那层）**不够**：
     *          栈展开会先析构本地的锁守卫，置位就落到解锁之后了。锁因此必须是调用方的局部变量，而
     *          不是哨兵的成员。
     *
     * 关联流的刷新走 `tie_target::try_flush()`，取不到对方的锁就跳过，绝不阻塞；它还会沿 tie 链
     * 逐级往下刷（见 `out_tie_target::try_flush()`），每一级同样不阻塞。本线程因此可以安全地在
     * 持有本流锁的状态下发起它：tie 这条用户看不见的加锁边永远不会成为等待边，死锁只可能由用户
     * 自己能定序的锁构成。
     * @param is 要操作的输入流。
     * @param noskip 若为 `true`，则不跳过前导空白；若为 `false`，按当前 locale 的
     *               空白定义跳过前导空白。
     * @throw stream_error 若流入口时不处于 `good()` 状态（已带 `eofbit` 也算），或缺少 ctype facet。
     * @throw eof_error 若在跳过空白的过程中到达输入结尾。
     * @note 入口判 `good()` 而非 `operator bool`，与标准的哨兵一致：上一次操作碰到的末尾会让本次
     *       操作直接失败、不再触碰设备，`while (is >> x)` 这类循环因此必然终止，哪怕 `x` 的提取允许
     *       一个字符都不读（如 `ws`）。末尾那次检查仍是 `operator bool`：本次跳空白跳到末尾只置
     *       `eofbit`，不算失败——要不要算失败由调用方定，提取运算符的预检对 `ws` 以外的类型
     *       判失败。
     * @endif
     * @lang{EN}
     * @brief Constructs the input sentry: validates the stream, flushes the tied stream, and
     * skips leading whitespace if requested.
     *
     * @warning **The caller must already hold `is.io_mutex()`, must have a `catch` of its own, and
     *          must keep holding the lock past that `catch`.** The sentry does not lock: it is
     *          destroyed at the end of the enclosing `try`, while `handle_exception` in the
     *          `catch` needs the lock to update the stream state, so that the success and failure
     *          paths stay consistent with respect to the same `io_mutex()`. Leaving the exception
     *          to an outer `catch` -- the operator's, say -- is **not** enough: unwinding destroys
     *          the local lock guard first, so the state bits land after the unlock. The lock
     *          therefore has to be a local of the caller rather than a member of the sentry.
     *
     * The tied stream is flushed through `tie_target::try_flush()`, which skips the flush rather
     * than wait when the target's lock cannot be taken; it also carries the flush down the tie
     * chain link by link (see `out_tie_target::try_flush()`), and no link waits either. This
     * thread can therefore start it safely while holding its own stream's lock: the tie edge --
     * the one lock edge the user cannot see -- never becomes a waiting edge, so any deadlock can
     * only be built from locks the user is able to order.
     * @param is The input stream to operate on.
     * @param noskip If `true`, leading whitespace is not skipped; if `false`, leading
     *               whitespace is skipped according to the current locale's definition.
     * @throw stream_error If the stream is not `good()` on entry (a set `eofbit` counts), or the
     *        ctype facet is missing.
     * @throw eof_error If end of input is reached while skipping whitespace.
     * @note The entry check is `good()` rather than `operator bool`, matching the standard's
     *       sentry: an end of input met by an earlier operation makes this one fail outright
     *       without touching the device, so a loop such as `while (is >> x)` always terminates,
     *       even when extracting `x` may read no character at all (`ws`, say). The check at the end
     *       is still `operator bool`: a skip that reaches the end in this call sets `eofbit` only
     *       and is not a failure -- whether it is one is the caller's call, and the extraction
     *       operator's precheck makes it one for every type but `ws`.
     * @endif
     */
    in_sentry(TStream& is, bool noskip)
        : m_is(is)
    {
        // good(), not operator bool: a sticky eofbit stops the work here, as the standard's sentry
        // does. The check at the end stays !m_is -- a skip that reaches EOF sets eofbit only.
        if (!m_is.good())
            throw stream_error("istream_sentry create fail: Invalid istream");

        if (auto* tied = is.tie())
            tied->try_flush();

        if constexpr (involve_output)
            is.m_channel.switch_to_get();

        if (!noskip)
        {
            try
            {
                auto ct = is.m_locale.template get<IOv2::ctype<typename TStream::char_type>>();
                if (!ct)
                    throw stream_error{"istream ignore_ws fail: no ctype facet"};
                auto c = is.m_channel.getc();
                while (c.has_value() &&
                        ct->is_any(base_ft<ctype>::space, c.value()))
                {
                    c = is.m_channel.nextc();
                }

                if (!c.has_value())
                    throw eof_error{};
            }
            catch(...)
            {
                is.handle_exception(std::current_exception());
            }
        }

        if (!m_is)
            throw stream_error("istream_sentry create fail: Invalid istream");
    }

    ~in_sentry() = default;

    in_sentry(const in_sentry&) = delete;
    in_sentry& operator=(const in_sentry&) = delete;
    in_sentry(in_sentry&&) = delete;
    in_sentry& operator=(in_sentry&&) = delete;

private:
    TStream& m_is;
};

/**
 * @lang{ZH}
 * @brief 类型特征的主模板：默认判定任意类型都不是 `in_sentry`。
 * @tparam T 待检测的类型。
 * @endif
 *
 * @lang{EN}
 * @brief Primary template of the type trait: by default any type is not an `in_sentry`.
 * @tparam T The type under inspection.
 * @endif
 */
template <typename>
struct is_in_sentry_impl
{
    constexpr static bool value = false;
};

/**
 * @lang{ZH}
 * @brief `is_in_sentry_impl` 的偏特化：对 `in_sentry` 实例判定为真。
 * @endif
 *
 * @lang{EN}
 * @brief Partial specialization of `is_in_sentry_impl`: true for instances of `in_sentry`.
 * @endif
 */
template <typename TStream, bool involve_output>
struct is_in_sentry_impl<in_sentry<TStream, involve_output>>
{
    constexpr static bool value = true;
};

/**
 * @lang{ZH}
 * @brief 判定某类型是否为 `in_sentry` 实例的概念。
 * @tparam T 待检测的类型。
 * @endif
 *
 * @lang{EN}
 * @brief Concept that checks whether a type is an instance of `in_sentry`.
 * @tparam T The type under inspection.
 * @endif
 */
template <typename T>
concept is_in_sentry = is_in_sentry_impl<T>::value;

/**
 * @lang{ZH}
 * @brief 分隔符处理策略标签：**消费**分隔符（提取后从流中移除，getline 语义）。
 * @endif
 *
 * @lang{EN}
 * @brief Delimiter-policy tag: **consume** the delimiter (removed from the stream after
 *        extraction, getline semantics).
 * @endif
 */
struct cons_sep;

/**
 * @lang{ZH}
 * @brief 分隔符处理策略标签：**保留**分隔符（留在流中，get 语义）。
 * @endif
 *
 * @lang{EN}
 * @brief Delimiter-policy tag: **keep** the delimiter (left in the stream, get semantics).
 * @endif
 */
struct keep_sep;

/**
 * @lang{ZH}
 * @brief C 字符串处理策略标签：在输出末尾**追加**空字符结尾（`'\0'`）。
 * @endif
 *
 * @lang{EN}
 * @brief C-string-policy tag: **append** a null terminator (`'\0'`) at the end of the output.
 * @endif
 */
struct app_zt;

/**
 * @lang{ZH}
 * @brief C 字符串处理策略标签：**不**追加空字符结尾。
 * @endif
 *
 * @lang{EN}
 * @brief C-string-policy tag: do **not** append a null terminator.
 * @endif
 */
struct no_zt;

/**
 * @lang{ZH}
 * @brief `ws` 操纵符的类型，定义在 `IOv2/io/istream.h`。此处前向声明，供 `operator>>` 豁免它的
 *        末尾预检；`std::is_same_v` 不要求类型完整。
 * @endif
 *
 * @lang{EN}
 * @brief The type of the `ws` manipulator, defined in `IOv2/io/istream.h`. Declared here so that
 *        `operator>>` can exempt it from the end-of-input precheck; `std::is_same_v` does not need
 *        a complete type.
 * @endif
 */
struct ws_t;

template <typename TChar>
struct istream_operators;

/**
 * @lang{ZH}
 * @brief 输入流类型的概念。
 *
 * 一个类型要成为输入流，必须提供 `in_sentry_type`、`in_iter_type` 与 `char_type` 类型、
 * 可返回其 locale，且其 `in_sentry_type` 满足 `is_in_sentry`；同时它必须派生自
 * `ios_state<char_type>` 与 `istream_operators<char_type>`。
 * @note `ios_state` 与 `ios_base` 两条是必需的，不只是描述性的：本概念约束下的代码会直接调用
 *       `handle_exception()` 与 `operator bool`；而带有两个 `ios_base` 子对象的类型在这里就被
 *       拒掉。例外是 MSVC 兼容模式下的 clang（clang-cl）：它把到二义基类的转换当作合法，
 *       `std::derived_from` 因而为真，这样的类型能通过本概念，要到使用处才报二义。
 * @note `in_iter_type` 必须是 `i_iter()` 的返回类型（`i_iter()` 的返回类型就写成它，因此两者
 *       不会漂移）。之所以要把这个**类型**公开出来，理由与插入侧的 `out_iter_type` 相同，
 *       详见 `ostream_operators.h` 中 `ostream_type` 的对应说明。
 * @tparam T 待检测的类型。
 * @endif
 *
 * @lang{EN}
 * @brief Concept for an input stream type.
 *
 * To qualify as an input stream, a type must expose the `in_sentry_type`, `in_iter_type` and
 * `char_type` types, be able to return its locale, and have an `in_sentry_type` that satisfies
 * `is_in_sentry`; it must also derive from `ios_state<char_type>` and
 * `istream_operators<char_type>`.
 * @note The `ios_state` and `ios_base` clauses are requirements, not just descriptions: code
 *       constrained by this concept calls `handle_exception()` and `operator bool` directly, and
 *       a type carrying two `ios_base` subobjects is rejected here rather than later. The
 *       exception is clang in MSVC-compatible mode (clang-cl): it takes a conversion to an
 *       ambiguous base as valid, so `std::derived_from` holds and such a type satisfies the
 *       concept, failing only where it is used.
 * @note `in_iter_type` must be the return type of `i_iter()` -- which is spelled as exactly that
 *       type, so the two cannot drift apart. The type is public for the same reason as
 *       `out_iter_type` on the insertion side; see the matching note on `ostream_type` in
 *       `ostream_operators.h`.
 * @tparam T The type under inspection.
 * @endif
 */
template <typename T>
concept istream_type =
    requires (T a)
    {
        typename T::in_sentry_type;
        typename T::in_iter_type;
        typename T::char_type;
        { a.locale() } -> std::same_as<const locale<typename T::char_type>&>;
    } &&
    is_in_sentry<typename T::in_sentry_type> &&
    std::derived_from<T, ios_base<typename T::char_type>> &&
    std::derived_from<T, ios_state<typename T::char_type>> &&
    std::derived_from<T, istream_operators<typename T::char_type>>;

namespace detail
{
/**
 * @lang{ZH}
 * @brief 提取 `TValue` 时实际解析进的类型，即 `parse_context_type` 的中转结果。
 * @endif
 *
 * @lang{EN}
 * @brief The type actually parsed into when extracting a `TValue`, that is the relay result of
 *        `parse_context_type`.
 * @endif
 */
template <typename TChar, typename TValue>
using in_ctx_t = typename parse_context_type<TChar, std::remove_cvref_t<TValue>>::type;

/**
 * @lang{ZH}
 * @brief 名字探测用的标签，自带一个同名成员供 `maker_probe` 制造歧义。
 * @endif
 *
 * @lang{EN}
 * @brief Tag for the name probe; its own member of that name is what `maker_probe` collides with.
 * @endif
 */
struct maker_probe_tag
{
    void make_parse_context();
};

/**
 * @lang{ZH}
 * @brief 同时继承待测特化与标签，使同名成员在两个基类里各出现一次。
 * @endif
 *
 * @lang{EN}
 * @brief Inherits both the specialization under test and the tag, so a member of that name appears
 *        once in each base.
 * @endif
 */
template <typename TPct>
struct maker_probe : TPct, maker_probe_tag
{
};

/**
 * @lang{ZH}
 * @brief `parse_context_type` 的特化**是否声明了** `make_parse_context`，与其形状无关。
 * @note 主判据是继承歧义：特化没有这个名字时 `&maker_probe<TPct>::make_parse_context` 唯一解析到
 *       标签那个、表达式合法；有这个名字时两个基类各出一个声明、查找歧义、表达式非法——故"非法"
 *       即"存在"。静态成员、非静态成员、重载集、成员模板，以及误写成数据成员或类型别名的情形，
 *       一概查得出。`TPct` 是 `final` 或非类类型时当不了基类，由第二个析取项兜住，它只认得出能
 *       以目标左值调用的那些形状。
 * @warning 主判据**只问名字在不在**，不得混入形状检查：形状一旦进入存在性判据，写坏的特化就会被
 *          判成"没有这个成员"而静默退回默认构造，那正是它要根除的失效模式。形状交给调用点。
 * @endif
 *
 * @lang{EN}
 * @brief Whether a `parse_context_type` specialization **declares** `make_parse_context`, whatever
 *        its shape.
 * @note The main test is inheritance ambiguity: with no such name in the specialization,
 *       `&maker_probe<TPct>::make_parse_context` resolves to the tag's and is well-formed; with
 *       one, each base contributes a declaration, lookup is ambiguous and the expression is
 *       ill-formed -- so "ill-formed" is "present". It sees static members, non-static members,
 *       overload sets, member templates, and a data member or type alias written by that name. A
 *       `final` or non-class `TPct` cannot serve as a base; the second disjunct covers it, and
 *       recognizes only the shapes callable with a target lvalue.
 * @warning The main test asks **only whether the name is there**, and must not fold in the shape:
 *          do that and a mis-written specialization reads as "no such member" and silently falls
 *          back to default construction -- the very failure it exists to remove. Shape is checked
 *          at the call site.
 * @endif
 */
template <typename TPct, typename TTarget>
concept declares_maker = (std::is_class_v<TPct> && !std::is_final_v<TPct>
                          && !requires { &maker_probe<TPct>::make_parse_context; })
                         || requires (TTarget& v) { TPct::make_parse_context(v); };

/**
 * @lang{ZH}
 * @brief `TFn` 是否就是 `make_parse_context` 要求的那个函数指针类型。
 * @note `noexcept` 单列一档：自 C++17 起它是函数类型的一部分，直接比较类型会把一个写法完全正确
 *       的 `noexcept` 成员误判成形状不符。
 * @endif
 *
 * @lang{EN}
 * @brief Whether `TFn` is the function pointer type `make_parse_context` is required to have.
 * @note `noexcept` needs its own case: since C++17 it is part of the function type, so a plain type
 *       comparison would reject a perfectly correct `noexcept` member as the wrong shape.
 * @endif
 */
template <typename TCtx, typename TTarget, typename TFn>
inline constexpr bool maker_signature_v = false;

template <typename TCtx, typename TTarget>
inline constexpr bool maker_signature_v<TCtx, TTarget, TCtx (*)(const TTarget&)> = true;

template <typename TCtx, typename TTarget>
inline constexpr bool maker_signature_v<TCtx, TTarget, TCtx (*)(const TTarget&) noexcept> = true;

/**
 * @lang{ZH}
 * @brief 提取时实际写回的目标类型：左值目标保持原样，右值目标降为 `const`。
 * @note 这一层就是"能不能写进去"的判据。`is >> 5` / `is >> const_obj` 靠它挡下——`int` 的
 *       `sread` 收 `int&`，配不上 `const int&`；而 `setw(5)` 这类工厂产出的操纵符是纯右值，
 *       它们的 `sread` 本就不修改操纵符对象、收 const 引用，因此通得过。
 * @endif
 *
 * @lang{EN}
 * @brief The type actually written back to on extraction: an lvalue target keeps its type, an
 *        rvalue target is demoted to `const`.
 * @note This layer is what decides "can this be written into". It is what rejects `is >> 5` and
 *       `is >> const_obj`: the `sread` for `int` takes an `int&`, which a `const int&` cannot
 *       match. A manipulator produced by a factory such as `setw(5)` is a prvalue, but its
 *       `sread` does not modify the manipulator object and takes a const reference, so it passes.
 * @endif
 */
template <typename TValue>
using in_target_t = std::conditional_t<std::is_lvalue_reference_v<TValue>,
                                       std::remove_reference_t<TValue>,
                                       const std::remove_cvref_t<TValue>>;

/**
 * @lang{ZH}
 * @brief `T` 能否用 `io_traits` 的**流形式** `sread(stream, value)` 提取到 `TValue`。
 * @endif
 *
 * @lang{EN}
 * @brief Whether a `TValue` can be extracted from `T` through the **stream form** of
 *        `io_traits`, `sread(stream, value)`.
 * @endif
 */
template <typename T, typename TValue>
concept extractable_with_stream = istream_type<T> &&
    requires(T& obj, in_target_t<TValue>& value)
    { io_traits<typename T::char_type, std::remove_cvref_t<TValue>>::sread(obj, value); };

/**
 * @lang{ZH}
 * @brief `T` 能否用 `io_traits` 的**迭代器形式**直接提取到 `TValue`（不经解析上下文）。
 * @note 迭代器以 `in_iter_type&` 也就是**左值**参与探测，与运算符里 `auto iter = obj.i_iter(...);`
 *       之后传 `iter` 的形式一致。
 * @endif
 *
 * @lang{EN}
 * @brief Whether a `TValue` can be extracted from `T` through the **iterator form** directly,
 *        with no parse-context relay.
 * @note The iterator is probed as an `in_iter_type&`, that is as an **lvalue**, matching the
 *       operator's `auto iter = obj.i_iter(...);` followed by passing `iter`.
 * @endif
 */
template <typename T, typename TValue>
concept extractable_with_iter = istream_type<T> &&
    std::is_same_v<in_ctx_t<typename T::char_type, TValue>, std::remove_cvref_t<TValue>> &&
    requires(T& obj, typename T::in_iter_type& iter, in_target_t<TValue>& value)
    {
        io_traits<typename T::char_type, std::remove_cvref_t<TValue>>::sread(
            iter, std::default_sentinel, obj, obj.locale(), value);
    };

/**
 * @lang{ZH}
 * @brief `T` 能否用**迭代器形式经解析上下文**提取到 `TValue`：先解析进 `in_ctx_t`，再转回来。
 * @note 第一项 `is_same_v` 是短路闸门：主模板 `parse_context_type` 是恒等映射，没有特化时后面的
 *       各项一概不求，所以 `in_ctx_t` 不完整只可能发生在用户特化上。届时对它求
 *       `std::default_initializable` 是 IFNDR——libstdc++ 静默答假，libc++ 硬报错——且答案在本
 *       TU 内粘住，补全类型也不重求。本库探测不到这一格，只能靠 `traits_base.h`「解析上下文」
 *       一节的要求：成员 `::type` 在特化可见之处就得完整。
 * @endif
 *
 * @lang{EN}
 * @brief Whether a `TValue` can be extracted from `T` through the **iterator form via a parse
 *        context**: parse into `in_ctx_t` first, then convert back.
 * @note The leading `is_same_v` is a short-circuit gate: the primary `parse_context_type` is the
 *       identity, so with no specialization the remaining terms are never evaluated and an
 *       incomplete `in_ctx_t` can only arise from a user specialization. Evaluating
 *       `std::default_initializable` on it then is IFNDR -- libstdc++ silently answers false,
 *       libc++ hard-errors -- and the answer sticks for the TU, never re-evaluated once the type is
 *       completed. This library cannot detect that case and relies on the requirement under "Parse
 *       contexts" in `traits_base.h`: `::type` must be complete wherever the specialization is
 *       visible.
 * @endif
 */
template <typename T, typename TValue>
concept extractable_with_ctx = istream_type<T> &&
    !std::is_same_v<in_ctx_t<typename T::char_type, TValue>, std::remove_cvref_t<TValue>> &&
    (declares_maker<parse_context_type<typename T::char_type, std::remove_cvref_t<TValue>>,
                    in_target_t<TValue>>
     || std::default_initializable<in_ctx_t<typename T::char_type, TValue>>) &&
    requires(T& obj, typename T::in_iter_type& iter, in_target_t<TValue>& value,
             in_ctx_t<typename T::char_type, TValue>& ctx)
    {
        io_traits<typename T::char_type, in_ctx_t<typename T::char_type, TValue>>::sread(
            iter, std::default_sentinel, obj, obj.locale(), ctx);
        ctx.convert_to(value);
    };

/**
 * @lang{ZH}
 * @brief `is >> value` 是否成立。`TValue` 取 `operator>>` **推导出来的**那个类型：目标是左值就
 *        写 `int&`，是右值就写 `int`——值类别参与判定，`is >> 5` 与 `is >> setw(5)` 的区别正在
 *        于此。
 * @note 与插入侧不同，这里**没有衰退档**：提取按引用写回，数组目标衰退成指针就会丢掉长度。
 * @note 本概念就是 `operator>>` 的约束，运算符体内的分派也复用它的三个组成部分，因此
 *       `requires { is >> x; }` 与运算符实际选中的通道永远一致。该判据只对当前 TU 有效，
 *       拿它分支前请先看 `traits_base.h` 上关于可探测性的 `@warning`。
 * @endif
 *
 * @lang{EN}
 * @brief Whether `is >> value` is valid. `TValue` is the type **as deduced by** `operator>>`:
 *        write `int&` for an lvalue target and `int` for an rvalue one -- value category takes
 *        part in the decision, which is exactly what separates `is >> 5` from `is >> setw(5)`.
 * @note Unlike the insertion side there is **no decay rung**: extraction writes back through a
 *       reference, and decaying an array target to a pointer would throw away its length.
 * @note This concept *is* the constraint on `operator>>`, and the dispatch inside the operator
 *       reuses its three components, so `requires { is >> x; }` and the channel the operator
 *       actually picks can never disagree. That test holds for the current TU only; see the
 *       `@warning` on detectability in `traits_base.h` before branching on it.
 * @endif
 */
template <typename T, typename TValue>
concept extractable =
    istream_type<T> &&
    (extractable_with_stream<T, TValue> ||
     extractable_with_iter<T, TValue> ||
     extractable_with_ctx<T, TValue>);
}

/**
 * @lang{ZH}
 * @brief 为输入流提供各类提取操作的混入（mix-in）基类。
 *
 * 本模板集中承载 `get`、`peek`、`read`、`ignore`、`putback` 等成员，供具体输入流类型
 * 派生使用；这些成员通过 deducing-this（`this TSelf& self`）以派生类的具体类型执行操作。
 * 每个操作先取本流的 `io_mutex()`，再在锁内构造输入哨兵以完成前置准备，并将异常统一交由流的
 * `handle_exception` 处理，从而按异常掩码更新流状态。
 * @tparam TChar 字符类型。
 * @endif
 *
 * @lang{EN}
 * @brief Mix-in base that provides the various extraction operations for input streams.
 *
 * This template centralizes members such as `get`, `peek`, `read`, `ignore`, and `putback`
 * for concrete input stream types to derive from; these members use deducing-this
 * (`this TSelf& self`) to operate on the concrete derived type. Each operation takes the
 * stream's `io_mutex()` and then constructs an input sentry under it to handle the setup, and
 * routes exceptions through the stream's `handle_exception`, which updates the stream state
 * according to the exception mask.
 * @tparam TChar The character type.
 * @endif
 */
template <typename TChar>
struct istream_operators
{
    /**
     * @lang{ZH}
     * @brief 从流中提取单个字符并以 `std::optional` 返回。
     *
     * 这是非格式化提取，不跳过前导空白。
     * @tparam TSelf 派生的具体流类型（由 deducing-this 推导）。
     * @return 提取到的字符；若无字符可提取（到达 EOF），则返回空的 `std::optional`。
     * @note 若无字符可提取，会置位 `eofbit`/`failbit`（按流的异常掩码，可能改为抛出）。
     * @endif
     *
     * @lang{EN}
     * @brief Extracts a single character from the stream and returns it as a `std::optional`.
     *
     * This is an unformatted extraction and does not skip leading whitespace.
     * @tparam TSelf The concrete derived stream type (deduced via deducing-this).
     * @return The extracted character; an empty `std::optional` if no character could be
     *         extracted (EOF reached).
     * @note If no character can be extracted, `eofbit`/`failbit` are set (or, subject to the
     *       stream's exception mask, an exception is thrown instead).
     * @endif
     */
    template <typename TSelf>
    std::optional<TChar> get(this TSelf& self)
    {
        std::optional<TChar> c;
        bool at_eof = false;
        std::lock_guard guard(self.io_mutex());
        try
        {
            using sentry_type = typename TSelf::in_sentry_type;
            sentry_type cerb(self, true);
            c = self.m_channel.bumpc();
            if (!c.has_value())
            {
                at_eof = true;
                throw stream_error{"istream get fail: no character extracted"};
            }
        }
        catch(...)
        {
            self.handle_exception(std::current_exception(), at_eof);
        }
        return c;
    }

    /**
     * @lang{ZH}
     * @brief 从流中提取单个字符并存入 `c`。
     *
     * 这是非格式化提取，不跳过前导空白。
     * @tparam TSelf 派生的具体流类型（由 deducing-this 推导）。
     * @param c 用于接收提取字符的引用；仅在成功提取时被写入。
     * @return 流自身的引用。
     * @note 若无字符可提取，会置位 `eofbit`/`failbit`，且 `c` 保持不变。
     * @endif
     *
     * @lang{EN}
     * @brief Extracts a single character from the stream and stores it in `c`.
     *
     * This is an unformatted extraction and does not skip leading whitespace.
     * @tparam TSelf The concrete derived stream type (deduced via deducing-this).
     * @param c Reference receiving the extracted character; written only on success.
     * @return A reference to the stream itself.
     * @note If no character can be extracted, `eofbit`/`failbit` are set and `c` is left
     *       unchanged.
     * @endif
     */
    template <typename TSelf>
    TSelf& get(this TSelf& self, TChar& c)
    {
        bool at_eof = false;
        std::lock_guard guard(self.io_mutex());
        try
        {
            using sentry_type = typename TSelf::in_sentry_type;
            sentry_type cerb(self, true);
            auto tmp = self.m_channel.bumpc();
            if (tmp.has_value()) c = tmp.value();
            else
            {
                at_eof = true;
                throw stream_error{"istream get fail: no character extracted"};
            }
        }
        catch(...)
        {
            self.handle_exception(std::current_exception(), at_eof);
        }

        return self;
    }

    /**
     * @lang{ZH}
     * @brief 将字符提取到输出序列，直到遇到分隔符、缓冲区满或到达 EOF。
     *
     * 这是 `get`/`getline` 系列的策略化底层实现，行为由两个策略标签控制：
     * - `DelimPolicy`：`cons_sep` 表示消费分隔符（getline 语义，分隔符被读走但不写入
     *   输出）；`keep_sep` 表示保留分隔符（get 语义，分隔符留在流中）。
     * - `CStrPolicy`：`app_zt` 表示在末尾追加空字符结尾（此时最多写入 `n-1` 个字符）；
     *   `no_zt` 表示不追加结尾。
     * @tparam DelimPolicy 分隔符处理策略：`cons_sep` 或 `keep_sep`。
     * @tparam CStrPolicy C 字符串处理策略：`app_zt` 或 `no_zt`。
     * @tparam TOut 输出目标类型：可为指针或输出迭代器。
     * @tparam TSelf 派生的具体流类型（由 deducing-this 推导）。
     * @param s 输出目标（指针或输出迭代器）。
     * @param n 缓冲区容量，必须为正；当 `CStrPolicy` 为 `app_zt` 时，最多写入 `n-1` 个字符。
     * @param delim 分隔符。
     * @return 指向最后一个写入位置之后的输出迭代器/指针。`app_zt` 下空字符结尾
     *         也是一个写入位置，因此返回值与 @p s 之差比提取到的字符数多一。
     * @throw stream_error 若 `s` 为空指针、@p n 为负或为 0、未提取到任何字符，或
     *        （`cons_sep` 下）在缓冲区容量内未找到分隔符。
     * @note 到达 EOF 时置位 `eofbit`——指本次提取还需要一个字符而没有；缓冲区填满后循环末尾
     *       的那次预取不算。在异常路径上，若为 `app_zt`，仍会尽力写入空字符结尾。
     * @note 形参取有符号的 ptrdiff_t 而不是 size_t，理由见 `read()` 的同名说明——
     * 本函数同样写的是调用方的缓冲区，无符号形参下负的容量会变成 `SIZE_MAX`，
     * 一路填到遇分隔符或 EOF 为止。
     * @endif
     *
     * @lang{EN}
     * @brief Extracts characters into an output sequence until a delimiter, a full buffer,
     *        or EOF is reached.
     *
     * This is the policy-based low-level implementation behind the `get`/`getline` family;
     * its behavior is controlled by two policy tags:
     * - `DelimPolicy`: `cons_sep` consumes the delimiter (getline semantics; the delimiter is
     *   read but not written to the output); `keep_sep` keeps it (get semantics; the delimiter
     *   stays in the stream).
     * - `CStrPolicy`: `app_zt` appends a null terminator (at most `n-1` characters are then
     *   written); `no_zt` appends no terminator.
     * @tparam DelimPolicy Delimiter policy: `cons_sep` or `keep_sep`.
     * @tparam CStrPolicy C-string policy: `app_zt` or `no_zt`.
     * @tparam TOut The output target type: either a pointer or an output iterator.
     * @tparam TSelf The concrete derived stream type (deduced via deducing-this).
     * @param s The output target (pointer or output iterator).
     * @param n The buffer capacity; must be positive. When `CStrPolicy` is `app_zt`, at most
     *          `n-1` characters are written.
     * @param delim The delimiter.
     * @return An output iterator/pointer past the last written position. Under `app_zt`
     *         the null terminator is a written position too, so the distance from @p s
     *         is one more than the number of characters extracted.
     * @throw stream_error If `s` is a null pointer, if @p n is negative or 0, if no character
     *        was extracted, or (under `cons_sep`) the delimiter was not found within the
     *        buffer capacity.
     * @note Sets `eofbit` on reaching EOF -- meaning this extraction needed one more character
     *       and there was none; the prefetch at the end of the loop once the buffer is full does
     *       not count. On the exception path, a null terminator is still best-effort written when
     *       `app_zt` is in effect.
     * @note The parameter is a signed ptrdiff_t rather than a size_t for the reason given on
     * `read()`: this function likewise writes into the caller's buffer, and with an unsigned
     * parameter a negative capacity becomes `SIZE_MAX` and it fills until the delimiter or EOF.
     * @endif
     */
    template <typename DelimPolicy, typename CStrPolicy, typename TOut, typename TSelf>
        requires ((std::is_same_v<DelimPolicy, cons_sep> || std::is_same_v<DelimPolicy, keep_sep>) &&
                  (std::is_same_v<CStrPolicy, app_zt> || std::is_same_v<CStrPolicy, no_zt>))
    TOut get(this TSelf& self, TOut s, std::ptrdiff_t n, TChar delim)
    {
        constexpr bool is_cstr = std::is_same_v<CStrPolicy, app_zt>;

        std::size_t gcount = 0;
        bool at_eof = false;
        std::lock_guard guard(self.io_mutex());
        try
        {
            using sentry_type = typename TSelf::in_sentry_type;
            sentry_type cerb(self, true);
            if constexpr (std::is_pointer_v<TOut>)
            {
                if (s == nullptr)
                    throw stream_error("istream get fail: null character sequence");
            }
            if (n < 0)
                throw stream_error("istream get fail: negative buffer size");
            if (n == 0)
                throw stream_error("istream get fail: zero buffer size");
            const auto cap = static_cast<std::size_t>(n);
            // Room for no character: fail before asking the device for one. getline still
            // looks, since a delimiter there is an empty line it consumes.
            if constexpr (std::is_same_v<DelimPolicy, keep_sep>)
            {
                if (cap - is_cstr == 0)
                    throw stream_error{"istream get fail: no character extracted"};
            }
            auto c = self.m_channel.getc();
            while ((gcount + is_cstr < cap) &&
                   (c.has_value()) &&
                   (c.value() != delim))
            {
                *s++ = c.value();
                ++gcount;
                // Full: consume this one and stop. A peek at the next would read a byte this
                // call does not need. getline must peek, to tell a delimiter from overflow.
                if constexpr (std::is_same_v<DelimPolicy, keep_sep>)
                {
                    if (gcount + is_cstr == cap)
                    {
                        self.m_channel.bumpc();
                        break;
                    }
                }
                c = self.m_channel.nextc();
            }

            at_eof = (gcount + is_cstr < cap) && (!c.has_value());

            if constexpr (std::is_same_v<DelimPolicy, cons_sep>)
            {
                if (c.has_value())
                {
                    if (c.value() == delim)
                    {
                        self.m_channel.bumpc();
                        ++gcount;
                    }
                    else
                        throw stream_error("istream getline fail: delimiter not found within buffer capacity");
                }
            }

            if (gcount == 0)
                throw stream_error{"istream get fail: no character extracted"};

            if (at_eof)
                self.setstate(ios_defs::eofbit);
        }
        catch(...)
        {
            if constexpr (is_cstr)
            {
                if constexpr (std::is_pointer_v<TOut>)
                {
                    if (s != nullptr && n > 0)
                        *s++ = TChar{};
                }
                else if (n > 0)
                    *s++ = TChar{};
            }
            self.handle_exception(std::current_exception(), at_eof);
            return s;
        }

        if constexpr (is_cstr)
            *s++ = TChar{};
        return s;
    }

    /**
     * @lang{ZH}
     * @brief 将字符提取到输出序列，直到遇到换行符、缓冲区满或到达 EOF。
     *
     * 等价于以当前 locale 下 `'\n'` 的宽化结果作为分隔符调用三参数版本
     * `get<DelimPolicy, CStrPolicy>(s, n, delim)`。
     * @tparam DelimPolicy 分隔符处理策略：`cons_sep` 或 `keep_sep`。
     * @tparam CStrPolicy C 字符串处理策略：`app_zt` 或 `no_zt`。
     * @tparam TOut 输出目标类型：可为指针或输出迭代器。
     * @param s 输出目标（指针或输出迭代器）。
     * @param n 缓冲区容量，必须为正；当 `CStrPolicy` 为 `app_zt` 时，最多写入 `n-1` 个字符。
     * @return 指向最后一个写入位置之后的输出迭代器/指针。`app_zt` 下空字符结尾
     *         也是一个写入位置，因此返回值与 @p s 之差比提取到的字符数多一。
     * @throw stream_error 若缺少 ctype facet（用于宽化 `'\n'`）；其余异常与三参数版本一致。
     * @endif
     *
     * @lang{EN}
     * @brief Extracts characters into an output sequence until a newline, a full buffer,
     *        or EOF is reached.
     *
     * Equivalent to calling the three-argument overload
     * `get<DelimPolicy, CStrPolicy>(s, n, delim)` with the delimiter set to the widened
     * `'\n'` under the current locale.
     * @tparam DelimPolicy Delimiter policy: `cons_sep` or `keep_sep`.
     * @tparam CStrPolicy C-string policy: `app_zt` or `no_zt`.
     * @tparam TOut The output target type: either a pointer or an output iterator.
     * @param s The output target (pointer or output iterator).
     * @param n The buffer capacity; must be positive. When `CStrPolicy` is `app_zt`, at most
     *          `n-1` characters are written.
     * @return An output iterator/pointer past the last written position. Under `app_zt`
     *         the null terminator is a written position too, so the distance from @p s
     *         is one more than the number of characters extracted.
     * @throw stream_error If the ctype facet (used to widen `'\n'`) is missing; other
     *        exceptions match the three-argument overload.
     * @endif
     */
    template <typename DelimPolicy, typename CStrPolicy, typename TOut>
        requires ((std::is_same_v<DelimPolicy, cons_sep> || std::is_same_v<DelimPolicy, keep_sep>) &&
                  (std::is_same_v<CStrPolicy, app_zt> || std::is_same_v<CStrPolicy, no_zt>))
    TOut get(this auto& self, TOut s, std::ptrdiff_t n)
    {
        TChar delim;
        {
            std::lock_guard guard(self.io_mutex());
            try
            {
                auto ct = self.m_locale.template get<IOv2::ctype<TChar>>();
                if (!ct)
                    throw stream_error{"istream get fail: no ctype facet"};
                delim = ct->widen('\n');
            }
            catch(...)
            {
                if constexpr (std::is_same_v<CStrPolicy, app_zt>)
                {
                    if constexpr (std::is_pointer_v<TOut>)
                    {
                        if (s != nullptr && n > 0)
                            *s++ = TChar{};
                    }
                    else if (n > 0)
                        *s++ = TChar{};
                }
                self.handle_exception(std::current_exception());
                return s;
            }
        }

        return self.template get<DelimPolicy, CStrPolicy, TOut>(s, n, delim);
    }

    /**
     * @lang{ZH}
     * @brief 查看流中的下一个字符但不提取它。
     * @tparam TSelf 派生的具体流类型（由 deducing-this 推导）。
     * @return 下一个字符；若已到达 EOF，则返回空的 `std::optional`。
     * @throw eof_error 若已到达 EOF（按流的异常掩码，可能改为置位状态位）。
     * @endif
     *
     * @lang{EN}
     * @brief Reads the next character in the stream without extracting it.
     * @tparam TSelf The concrete derived stream type (deduced via deducing-this).
     * @return The next character; an empty `std::optional` if EOF has been reached.
     * @throw eof_error If EOF has been reached (or, subject to the stream's exception mask,
     *        a status bit is set instead).
     * @endif
     */
    template <typename TSelf>
    std::optional<TChar> peek(this TSelf& self)
    {
        std::optional<TChar> c;
        std::lock_guard guard(self.io_mutex());
        try
        {
            using sentry_type = typename TSelf::in_sentry_type;
            sentry_type cerb(self, true);
            c = self.m_channel.getc();
            if (!c.has_value()) throw eof_error{};
        }
        catch(...)
        {
            self.handle_exception(std::current_exception());
        }
        return c;
    }

    /**
     * @lang{ZH}
     * @brief 从流中读取恰好 `n` 个字符到 `s`。
     *
     * 这是非格式化提取。若在读满 `n` 个字符前到达 EOF，则视为失败。
     * @tparam TSelf 派生的具体流类型（由 deducing-this 推导）。
     * @param s 目标缓冲区。当 `n != 0` 时不得为空指针。
     * @param n 要读取的字符数，必须非负。
     * @return 指向最后一个写入位置之后的指针（即 `s + 实际读取数`）。
     * @throw stream_error 若 @p n 为负、`s` 为空指针而 `n != 0`，或无法读满 `n` 个字符。
     * @note 未能读满时置位 `eofbit`。
     * @note 形参取有符号的 ptrdiff_t（与标准的 std::streamsize 一致）而不是 size_t：读取长度
     *       常由含 size_t 的算式得出（`end - cur`、`cap - used`），越界时会回绕成巨值，有符号
     *       形参可让传参时的窄化把回绕抵消回来、还原成负数并在此拒掉。无符号形参下
     *       `read(s, -1)` 会一路读到输入耗尽，写入量与缓冲区大小完全无关。
     * @endif
     *
     * @lang{EN}
     * @brief Reads exactly `n` characters from the stream into `s`.
     *
     * This is an unformatted extraction. Reaching EOF before `n` characters are read is
     * treated as a failure.
     * @tparam TSelf The concrete derived stream type (deduced via deducing-this).
     * @param s The destination buffer. Must not be a null pointer when `n != 0`.
     * @param n The number of characters to read; must be non-negative.
     * @return A pointer past the last written position (i.e. `s + characters actually read`).
     * @throw stream_error If @p n is negative, if `s` is a null pointer while `n != 0`, or if
     *        `n` characters could not be read.
     * @note Sets `eofbit` when fewer than `n` characters could be read.
     * @note The parameter is a signed ptrdiff_t (as the standard's std::streamsize is) rather
     *       than a size_t: a read length is often computed from size_t arithmetic (`end - cur`,
     *       `cap - used`) that wraps to a huge value when it goes below zero, and a signed
     *       parameter lets the narrowing at the call restore the negative value to be rejected
     *       here. With a size_t parameter `read(s, -1)` would read until the input is exhausted,
     *       writing an amount unrelated to the buffer size.
     * @endif
     */
    template <typename TSelf>
    TChar* read(this TSelf& self, TChar* s, std::ptrdiff_t n)
    {
        std::size_t gcount = 0;
        bool at_eof = false;
        std::lock_guard guard(self.io_mutex());
        try
        {
            using sentry_type = typename TSelf::in_sentry_type;
            sentry_type cerb(self, true);
            if (n < 0)
                throw stream_error{"istream read fail: negative character count"};
            if (s == nullptr && n != 0)
                throw stream_error{"istream read fail: null character sequence"};
            const auto count = static_cast<std::size_t>(n);
            self.m_channel.getn(s, count, &gcount);
            if (gcount != count)
            {
                at_eof = true;
                throw stream_error{"istream read fail: cannot read enough characters"};
            }
        }
        catch(...)
        {
            self.handle_exception(std::current_exception(), at_eof);
        }
        return s + gcount;
    }

    /**
     * @lang{ZH}
     * @brief 丢弃流中最多 `n` 个字符。
     * @tparam TSelf 派生的具体流类型（由 deducing-this 推导）。
     * @param n 要丢弃的字符数，默认为 1，必须非负。
     * @return 流自身的引用。
     * @throw stream_error 若 @p n 为负。
     * @note 若在丢弃 `n` 个字符前到达 EOF，则置位 `eofbit`。
     * @note 形参取有符号的 ptrdiff_t，与 `read()` 同一条理由（见那里的说明）：`ignore(count - 1)`
     *       在 `count == 0` 时无符号形参会把流静默抽干，有符号形参在此拒掉。
     * @endif
     *
     * @lang{EN}
     * @brief Discards up to `n` characters from the stream.
     * @tparam TSelf The concrete derived stream type (deduced via deducing-this).
     * @param n The number of characters to discard; defaults to 1; must be non-negative.
     * @return A reference to the stream itself.
     * @throw stream_error If @p n is negative.
     * @note Sets `eofbit` if EOF is reached before `n` characters are discarded.
     * @note The parameter is a signed ptrdiff_t for the same reason as `read()` (see the note
     *       there): with an unsigned parameter `ignore(count - 1)` at `count == 0` silently
     *       drains the stream; with a signed one it is rejected here.
     * @endif
     */
    template <typename TSelf>
    TSelf& ignore(this TSelf& self, std::ptrdiff_t n = 1)
    {
        bool at_eof = false;
        std::lock_guard guard(self.io_mutex());
        try
        {
            using sentry_type = typename TSelf::in_sentry_type;
            sentry_type cerb(self, true);
            if (n < 0)
                throw stream_error{"istream ignore fail: negative character count"};

            for (std::ptrdiff_t gcount = 0; gcount < n; ++gcount)
            {
                // is_eof() may be false with no character left to come.
                if (self.m_channel.is_eof() || !self.m_channel.bumpc().has_value())
                {
                    at_eof = true;
                    break;
                }
            }

            if (at_eof)
                self.setstate(ios_defs::eofbit);
        }
        catch(...)
        {
            self.handle_exception(std::current_exception(), at_eof);
        }

        return self;
    }

    /**
     * @lang{ZH}
     * @brief 丢弃流中最多 `n` 个字符，直到遇到并丢弃分隔符为止。
     *
     * 若在丢弃 `n` 个字符之内遇到 `delim`，则该分隔符也会被丢弃（计入丢弃计数）。
     * @tparam TSelf 派生的具体流类型（由 deducing-this 推导）。
     * @param n 最多丢弃的字符数，必须非负。为 0 时直接返回。
     * @param delim 分隔符。
     * @return 流自身的引用。
     * @throw stream_error 若 @p n 为负。
     * @note 若在遇到分隔符或丢弃满 `n` 个字符前到达 EOF，则置位 `eofbit`。
     * @note 形参取有符号的 ptrdiff_t，理由见单参数重载。
     * @endif
     *
     * @lang{EN}
     * @brief Discards up to `n` characters from the stream, up to and including a delimiter.
     *
     * If `delim` is encountered within `n` characters, that delimiter is discarded as well
     * (counted toward the discard count).
     * @tparam TSelf The concrete derived stream type (deduced via deducing-this).
     * @param n The maximum number of characters to discard; must be non-negative. Returns
     *          immediately if 0.
     * @param delim The delimiter.
     * @return A reference to the stream itself.
     * @throw stream_error If @p n is negative.
     * @note Sets `eofbit` if EOF is reached before the delimiter is found or `n` characters
     *       are discarded.
     * @note The parameter is a signed ptrdiff_t; see the single-argument overload for why.
     * @endif
     */
    template <typename TSelf>
    TSelf& ignore(this TSelf& self, std::ptrdiff_t n, TChar delim)
    {
        std::ptrdiff_t gcount = 0;
        bool at_eof = false;
        std::lock_guard guard(self.io_mutex());
        try
        {
            using sentry_type = typename TSelf::in_sentry_type;
            sentry_type cerb(self, true);
            if (n < 0)
                throw stream_error{"istream ignore fail: negative character count"};
            if (n == 0) return self;

            auto c = self.m_channel.getc();
            while (gcount < n
                    && c.has_value()
                    && (c.value() != delim))
            {
                // The n-th one: consume it and stop, without peeking at one more.
                if (++gcount == n)
                {
                    self.m_channel.bumpc();
                    break;
                }
                c = self.m_channel.nextc();
            }

            at_eof = (gcount < n) && (!c.has_value());

            if (gcount < n)
            {
                if (c.has_value())
                {
                    ++gcount;
                    self.m_channel.bumpc();
                }
            }

            if (at_eof)
                self.setstate(ios_defs::eofbit);
        }
        catch(...)
        {
            self.handle_exception(std::current_exception(), at_eof);
        }

        return self;
    }

    /**
     * @lang{ZH}
     * @brief 将字符 `c` 放回流中，使其成为下一个被读取的字符。
     *
     * 放回前会清除 `eofbit`，因此可在到达 EOF 后重新放回字符继续读取。
     * @tparam TSelf 派生的具体流类型（由 deducing-this 推导）。
     * @param c 要放回的字符。
     * @return 流自身的引用。
     * @note 若底层缓冲区不支持放回该字符，会置位失败状态（按流的异常掩码可能改为抛出）。
     * @endif
     *
     * @lang{EN}
     * @brief Puts the character `c` back into the stream so it becomes the next character read.
     *
     * `eofbit` is cleared before the put-back, so a character can be put back and read again
     * after EOF was reached.
     * @tparam TSelf The concrete derived stream type (deduced via deducing-this).
     * @param c The character to put back.
     * @return A reference to the stream itself.
     * @note If the underlying buffer cannot put the character back, a failure state is set
     *       (or, subject to the stream's exception mask, an exception is thrown).
     * @endif
     */
    template <typename TSelf>
    TSelf& putback(this TSelf& self, TChar c)
    {
        std::lock_guard guard(self.io_mutex());
        try
        {
            // Before the sentry, as the standard orders it: the sentry rejects a set eofbit.
            self.unset_state(IOv2::ios_defs::eofbit);
            using sentry_type = typename TSelf::in_sentry_type;
            sentry_type cerb(self, true);
            self.m_channel.putbackc(c);
        }
        catch(...)
        {
            self.handle_exception(std::current_exception());
        }

        return self;
    }

    /**
     * @lang{ZH}
     * @brief 取输入迭代器；可选地附加一个“已观察到输入结束”的报告位。
     * @tparam TSelf 派生的具体流类型（由 deducing-this 推导）。
     * @param saw_eof 可选的报告位；生存期必须覆盖迭代器及其所有副本，`nullptr` 表示不
     *                上报。详见 ichannel_iterator。
     * @return 绑定到本通道的 `ichannel_iterator`。
     * @note 返回类型写成 `TSelf::in_iter_type` 而不是 `auto`，使探测那一侧
     *       （`detail::extractable_with_iter`）看到的别名与实现不可能漂移。
     * @endif
     * @lang{EN}
     * @brief Gets an input iterator; optionally attaches an "observed end of input" flag.
     * @tparam TSelf The concrete derived stream type (deduced via deducing-this).
     * @param saw_eof Optional report flag; its lifetime must cover the iterator and all
     *                copies, `nullptr` means do not report. See ichannel_iterator.
     * @return An `ichannel_iterator` bound to this stream's buffer.
     * @note The return type is spelled `TSelf::in_iter_type` rather than `auto`, so the alias the
     *       probing side (`detail::extractable_with_iter`) sees and the implementation cannot
     *       drift apart.
     * @endif
     */
private:
    template <typename TSelf>
    typename TSelf::in_iter_type i_iter(this TSelf& self, bool* saw_eof = nullptr)
    {
        return ichannel_iterator(self.m_channel, saw_eof);
    }

    /**
     * @lang{ZH}
     * @brief 声明格式化提取运算符为友元，使其可访问私有的 `i_iter`。
     * @endif
     *
     * @lang{EN}
     * @brief Befriends the formatted extraction operator so it can access the private `i_iter`.
     * @endif
     */
    template <istream_type U, typename TValue>
        requires detail::extractable<U, TValue>
    friend U& operator>>(U& obj, TValue&& value);
};

/**
 * @lang{ZH}
 * @brief 提取运算符：从流中解析出一个 `TValue` 类型的值，或应用一个操纵符。
 *
 * 本运算符是提取侧**唯一**的入口。它在 `if constexpr` 里挑出可用的通道：流形式
 * `sread(stream, value)`（操纵符）与迭代器形式 `sread(iter, end, io, loc, value)`（格式化提取，
 * 目标类型先过一道解析上下文 `TCtx`）。与插入侧不同，这里**不做退化**：提取按引用写回，数组
 * 目标退化成指针就会丢掉长度。
 *
 * @note 同一个 `io_traits` 特化**只能提供其中一种形式**的 `sread`：两种都提供会撞上本函数体
 *       开头的 `static_assert`。
 * @note 形参是转发引用而非 `TValue&`，因为工厂函数产出的操纵符（`setw(5)`、`get_money(x)`）
 *       都是纯右值，绑不上非常量左值引用。「能不能写进去」由 `detail::in_target_t` 判定：
 *       右值目标一律以 `const` 左值探测**并以同一形式传给** `sread`——`get_money(x)` 的 `sread`
 *       收 const 引用，因而通过；而 `int` 的 `sread` 收 `int&`，`is >> 5` 于是连重载都选不中，
 *       不会静默地解析进一个临时量。常量左值目标同理被挡下。因此 `value` **有意不做
 *       `std::forward`**：`sread` 的形参是 `TTarget&`，转发出来的右值根本绑不上去。
 * @note 本运算符由 `detail::extractable` 约束，而**函数体内的分派复用同一组概念**，因此
 *       `requires { is >> x; }` 与运算符实际选中的通道永远一致。该判据只对当前 TU 有效，
 *       拿它分支前请先看 `traits_base.h` 上关于可探测性的 `@warning`。加约束的代价与插入侧
 *       相同：类型不支持时诊断退化为通用的 "no match for `operator>>`"。
 * @note 概念里直接写 `io_traits<TChar, TCtx>::sread(...)` 是安全的：未特化时它是不完整类型，
 *       在 requires 表达式里属于可 SFINAE 的替换失败，结果为 `false` 而非硬错误。
 * @tparam T 输入流类型。
 * @tparam TValue 目标类型（或操纵符类型）。
 * @param obj 输入流。
 * @param value 接收解析结果的对象，或操纵符。
 * @note 末尾分两处把关：流入口时已带 `eofbit` 由哨兵拒掉（它判 `good()`）；本次跳空白跳到末尾
 *       由哨兵之后的预检拒掉，`sread` 不会被调用，目标与 `width()` 都不动——与标准中哨兵失败、
 *       提取体不执行一致。唯一的例外是 `ws_t`：它像 `std::ws` 一样，把跳到末尾报告为单独的
 *       `eofbit` 而非失败，因此不做预检。
 * @note 从 `sread` 逃出的 `eof_error` 表示输入在值读完之前就结束了，按 `stream_error` 报告：
 *       同时置 `strfailbit` 与 `eofbit`。
 * @return 流自身的引用。
 * @throw stream_error 若跳过空白后已到末尾（`ws` 除外）。
 * @endif
 *
 * @lang{EN}
 * @brief Extraction operator: parses a value of type `TValue` from the stream, or applies a
 *        manipulator.
 *
 * This is the **only** entry point on the extraction side. An `if constexpr` chain picks whichever
 * channel is usable: the stream form `sread(stream, value)` (manipulators) or the iterator form
 * `sread(iter, end, io, loc, value)` (formatted extraction, with the target type relayed through
 * the parse-context type `TCtx`). Unlike the insertion side there is **no decay rung**:
 * extraction writes back through a reference, and decaying an array target to a pointer would
 * throw away its length.
 *
 * @note One `io_traits` specialization may provide **only one of the two forms** of `sread`:
 *       providing both hits the `static_assert` at the top of this function body.
 * @note The parameter is a forwarding reference rather than `TValue&`, because manipulators
 *       produced by a factory (`setw(5)`, `get_money(x)`) are prvalues and cannot bind to a
 *       non-const lvalue reference. "Can this be written into" is then decided by
 *       `detail::in_target_t`: an rvalue target is probed as a `const` lvalue **and passed to
 *       `sread` in that same form** -- the `sread` of `get_money(x)` takes a const reference and
 *       passes, while the one for `int` takes `int&`, so `is >> 5` does not select the overload at
 *       all instead of silently parsing into a temporary. A const lvalue target is rejected the
 *       same way. `value` is therefore **deliberately never `std::forward`ed**: `sread` takes a
 *       `TTarget&`, which a forwarded rvalue could not bind to.
 * @note This operator is constrained by `detail::extractable`, and the dispatch **inside the body
 *       reuses the same concepts**, so `requires { is >> x; }` and the channel the operator
 *       actually picks can never disagree. That test holds for the current TU only; see the
 *       `@warning` on detectability in `traits_base.h` before branching on it. The price of the
 *       constraint is that an unsupported type gets the generic "no match for `operator>>`"
 *       diagnostic.
 * @note Naming `io_traits<TChar, TCtx>::sread(...)` directly in the concepts is safe: where it is
 *       not specialized it is an incomplete type, which inside a requires-expression is a
 *       SFINAE-able substitution failure yielding `false` rather than a hard error.
 * @tparam T The input stream type.
 * @tparam TValue The target type (or the manipulator type).
 * @param obj The input stream.
 * @param value The object receiving the parsed result, or the manipulator.
 * @note The end of input is guarded in two places: a stream already carrying `eofbit` on entry is
 *       rejected by the sentry, which tests `good()`; a skip that reaches the end in this call is
 *       rejected by the precheck after the sentry, so `sread` is never called and neither the
 *       target nor `width()` is touched -- as in the standard, where a failed sentry means the
 *       extraction body does not run. The one exception is `ws_t`: like `std::ws` it reports
 *       reaching the end as `eofbit` alone rather than as a failure, so it skips the precheck.
 * @note An `eof_error` that leaves `sread` means the input ended before the value was read, and
 *       is reported as a `stream_error`: `strfailbit` is set along with `eofbit`.
 * @return A reference to the stream itself.
 * @throw stream_error If the stream is at its end after skipping whitespace (except for `ws`).
 * @endif
 */
template <istream_type T, typename TValue>
    requires detail::extractable<T, TValue>
// The forwarding reference below is a binder plus a value-category carrier, never a forwarder;
// see the @note above for why `std::forward` here would be wrong rather than merely redundant.
// NOLINTNEXTLINE(cppcoreguidelines-missing-std-forward)
T& operator>>(T& obj, TValue&& value)
{
    using TChar   = typename T::char_type;
    using TV      = std::remove_cvref_t<TValue>;
    using TCtx    = detail::in_ctx_t<TChar, TValue>;
    using TTarget = detail::in_target_t<TValue>;

    constexpr bool stream_r = detail::extractable_with_stream<T, TValue>;
    constexpr bool iter_v   = detail::extractable_with_iter<T, TValue>;
    constexpr bool iter_c   = detail::extractable_with_ctx<T, TValue>;

    static_assert(!(stream_r && (iter_v || iter_c)),
        "IOv2: this io_traits specialization provides both forms of sread() -- the stream form "
        "sread(stream, value) and the iterator form sread(iter, end, io, loc, value). Provide "
        "exactly one: the iterator form for formatted extraction, the stream form for a "
        "manipulator. See io/traits/traits_base.h.");

    if constexpr (stream_r)
    {
        try
        {
            io_traits<TChar, TV>::sread(obj, static_cast<TTarget&>(value));
        }
        catch (...)
        {
            obj.handle_exception(std::current_exception());
        }
    }
    else if constexpr (iter_v || iter_c)
    {
        using sentry_type = typename T::in_sentry_type;

        bool saw_eof = false;
        bool reading = false;   // sread is running
        std::lock_guard guard(obj.io_mutex());
        try
        {
            auto iter = obj.i_iter(&saw_eof);
            bool skip = bool(obj.flags() & ios_defs::skipws);
            sentry_type cerb(obj, !skip);

            // ws is the one extraction that may read nothing: like std::ws it reports the end
            // with eofbit alone, so a skip that ran off the end is not a failure for it.
            if constexpr (!std::is_same_v<TV, ws_t>)
            {
                if (obj.eof())
                    throw stream_error("istream extraction fail: reached EOF with no value extracted");
            }

            reading = true;
            if constexpr (iter_v)
                io_traits<TChar, TV>::sread(iter, std::default_sentinel, obj, obj.locale(),
                                            static_cast<TTarget&>(value));
            else
            {
                using TPct = parse_context_type<TChar, TV>;
                TCtx tmp = [&value]() -> TCtx {
                    // Detect the member by name only, so a mis-written one reaches a static_assert
                    // instead of being read as absent and silently default constructed.
                    if constexpr (detail::declares_maker<TPct, TTarget>)
                    {
                        if constexpr (requires { &TPct::make_parse_context; })
                        {
                            static_assert(
                                detail::maker_signature_v<TCtx, TV,
                                                          decltype(&TPct::make_parse_context)>,
                                "IOv2: this parse_context_type's make_parse_context() must be "
                                "declared exactly `static type make_parse_context(const T&)` -- it "
                                "seeds the context from the target, so it takes the target by const "
                                "reference and returns parse_context_type<TChar, T>::type by value. "
                                "See io/traits/traits_base.h.");
                            return TPct::make_parse_context(static_cast<const TV&>(value));
                        }
                        else
                            static_assert(dependent_false_v<TCtx>,
                                "IOv2: this parse_context_type's make_parse_context() must be a "
                                "single non-template, non-overloaded static member function, and "
                                "must be public and not deleted. See io/traits/traits_base.h.");
                    }
                    else if constexpr (std::default_initializable<TCtx>)
                        return TCtx{};
                    else
                        static_assert(dependent_false_v<TCtx>,
                            "IOv2: this parse_context_type's context has no make_parse_context() "
                            "and is not default constructible, so there is no way to obtain one. "
                            "Give the context a default constructor, or give parse_context_type a "
                            "static make_parse_context(const T&). See io/traits/traits_base.h.");
                }();
                io_traits<TChar, TCtx>::sread(iter, std::default_sentinel, obj, obj.locale(), tmp);
                tmp.convert_to(static_cast<TTarget&>(value));
            }

            reading = false;

            if (saw_eof) obj.setstate(ios_defs::eofbit);
        }
        catch(eof_error&)
        {
            // Out of sread: the input ended before it had a value, a failure and not just the
            // end. The sentry and setstate() throw one too, where the mask holds eofbit.
            if (reading)
                obj.handle_exception(std::make_exception_ptr(
                    stream_error("istream extraction fail: reached EOF with no value extracted")), true);
            else
                obj.handle_exception(std::current_exception(), saw_eof);
        }
        catch(...)
        {
            obj.handle_exception(std::current_exception(), saw_eof);
        }
    }
    else
        static_assert(dependent_false_v<TValue>,
            "IOv2 internal: detail::extractable admitted this type but the dispatch chain has no "
            "branch for it. The concept and the chain must stay in step -- see "
            "IOv2/io/utilities/istream_operators.h.");

    return obj;
}

/**
 * @lang{ZH}
 * @brief 提取运算符：应用一个作用于 `ios_base<char_type>&` 的函数指针操纵符。
 *
 * 与插入侧同形状的那条对称，理由与行为都相同；详见
 * `operator<<(T&, void (*)(ios_base<typename T::char_type>&))`。
 * @note 只有一处不对称：紧随其后那条已删除的 `operator>>(T&, std::nullptr_t)`。提取侧需要它，
 *       因为提取到空指针常量永远没有意义；插入侧的 `os << nullptr` 则是有意义的。
 * @param obj 输入流。
 * @param pf 操纵符；为空指针时置 `strfailbit`。此处指的是**空的函数指针变量**：字面量
 *       `is >> 0` / `is >> nullptr` 已被随后那条已删除的重载挡在编译期。
 * @return 流自身的引用。
 * @endif
 *
 * @lang{EN}
 * @brief Extraction operator: applies a function-pointer manipulator acting on
 *        `ios_base<char_type>&`.
 *
 * Symmetric to the insertion-side overload of the same shape, with the same reasons and the same
 * behaviour; see `operator<<(T&, void (*)(ios_base<typename T::char_type>&))`.
 * @note There is one asymmetry: the deleted `operator>>(T&, std::nullptr_t)` that follows. The
 *       extraction side needs it because extracting into a null pointer constant is never
 *       meaningful, whereas `os << nullptr` on the insertion side is.
 * @param obj The input stream.
 * @param pf The manipulator; a null pointer sets `strfailbit`. That means a **null
 *       function-pointer variable**: the literal spellings `is >> 0` / `is >> nullptr` are
 *       rejected at compile time by the deleted overload that follows.
 * @return A reference to the stream itself.
 * @endif
 */
template <istream_type T>
T& operator>>(T& obj, void (*pf)(ios_base<typename T::char_type>&))
{
    apply_ios_manip<typename T::char_type>(obj, pf);
    return obj;
}

/**
 * @lang{ZH}
 * @brief 已删除：提取到空指针常量。把 `is >> 0` / `is >> nullptr` 挡在编译期。
 *
 * 上一条操纵符重载的形参必须是非推导语境，因此**没有任何约束能排除空指针常量**：`0` 与
 * `nullptr` 都会经指针转换悄悄选中它，把一个纯粹的书写错误推迟到运行期（置 `strfailbit`）。
 * 本声明补上这个缺口——`nullptr` 精确匹配到此处即报删除；`0` 到 `std::nullptr_t` 与到函数指针
 * 同为指针转换、等级相同，于是报歧义。`std::cin >> 0` 在标准库里同样是歧义。
 * @note 能让本重载可行的只有两种实参：空指针常量，以及 `std::nullptr_t` 类型的对象——除此之外
 *       没有任何类型能转换到 `std::nullptr_t`，因此对其他类型的可探测性都不受影响。
 * @note **空的函数指针变量不受影响**：它精确匹配上一条重载，仍按文档所述在运行期置
 *       `strfailbit`。能在编译期判定的只有字面量写法。
 * @note 插入侧没有对应声明：`os << nullptr` 是有意义的，由 `io_traits<TChar, std::nullptr_t>`
 *       打印 `nullptr`，泛型运算符以精确匹配直接胜出——前提是包含了
 *       `<IOv2/io/traits/nullptr.h>`。
 * @endif
 *
 * @lang{EN}
 * @brief Deleted: extraction into a null pointer constant. Rejects `is >> 0` / `is >> nullptr`
 *        at compile time.
 *
 * The manipulator overload above must take a non-deduced parameter, so **no constraint on it can
 * exclude a null pointer constant**: both `0` and `nullptr` convert to it silently and turn a
 * plain typo into a run-time report (`strfailbit`). This declaration closes that hole --
 * `nullptr` is an exact match here and is diagnosed as deleted, while `0` converts to
 * `std::nullptr_t` and to the function pointer as pointer conversions of equal rank and so is
 * diagnosed as ambiguous. `std::cin >> 0` is ambiguous in the standard library for the same
 * reason.
 * @note Exactly two kinds of argument make this overload viable: a null pointer constant, and an
 *       object of type `std::nullptr_t` -- nothing else converts to `std::nullptr_t`, so
 *       detectability for every other type is unaffected.
 * @note **A null function-pointer variable is unaffected**: it is an exact match for the
 *       overload above and still reports `strfailbit` at run time, as documented there. Only the
 *       literal spellings can be decided at compile time.
 * @note The insertion side carries no counterpart: `os << nullptr` is meaningful --
 *       `io_traits<TChar, std::nullptr_t>` prints `nullptr` -- and the generic operator wins there
 *       outright as an exact match, provided `<IOv2/io/traits/nullptr.h>` is included.
 * @endif
 */
template <istream_type T>
T& operator>>(T& obj, std::nullptr_t) = delete;

}
