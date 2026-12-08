// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file iochannel.h
 * @lang{ZH}
 * 定义了通道（channel）体系，是设备、转换器与上层流之间的桥梁。
 *
 * 核心是类模板 `base_channel`，它在一条转换器管线（`runtime_cvt`）之上再叠加一个
 * 读缓冲区，向上层提供面向字符的读、写、回退、定位以及读/写方向切换等操作。基于它，
 * 本文件还提供三个便捷别名类：
 * - `iochannel`：同时支持输入与输出。
 * - `ichannel`：仅支持输入。
 * - `ochannel`：仅支持输出。
 *
 * 文件末尾提供了一组类模板实参推导指引（CTAD），使得可以直接由「设备」或「设备 + 转换器
 * 工厂」推导出对应的字符类型（后者借助 io/io_concepts.h 中的 `ext_to_int`）。
 * @endif
 *
 * @lang{EN}
 * Defines the channel hierarchy, the bridge between devices, converters, and the
 * higher-level streams.
 *
 * At its core is the class template `base_channel`, which layers a read buffer on top
 * of a converter pipeline (`runtime_cvt`) and offers the upper layers character-oriented
 * read, write, put-back, positioning, and read/write direction-switching operations.
 * Building on it, this file also provides three convenience alias classes:
 * - `iochannel`: supports both input and output.
 * - `ichannel`: input only.
 * - `ochannel`: output only.
 *
 * At the end of the file, a set of class-template argument deduction guides (CTAD) lets
 * the character type be deduced directly from a "device" or a "device + converter
 * creator" pair (the latter via `ext_to_int` from io/io_concepts.h).
 * @endif
 */
#pragma once
#include <IOv2/common/defs.h>
#include <IOv2/cvt/cvt_concepts.h>
#include <IOv2/cvt/root_cvt.h>
#include <IOv2/cvt/runtime_cvt.h>
#include <IOv2/device/device_concepts.h>
#include <IOv2/io/io_concepts.h>

#include <cassert>
#include <concepts>
#include <cstddef>
#include <exception>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

namespace IOv2
{
/**
 * @lang{ZH}
 * @brief 通道的通用实现基类。
 *
 * `base_channel` 在一条转换器管线（`runtime_cvt<TDevice, TChar>`）之上封装出面向字符
 * 的读写接口。它按需持有一个读缓冲区 `m_read_buf`（仅在 `IsIn` 为真时存在），用于保存被
 * `getc()` 预读（peek）以及被 `putbackc()` 压回的字符。
 *
 * 是否具备输入/输出能力由模板参数 `IsIn`/`IsOut` 在编译期决定，相应的成员函数通过
 * `requires` 约束仅在对应能力开启时可用。当二者同时为真时，对象是双向的。输入与输出
 * 操作会按需自动调用 `switch_to_get()`/`switch_to_put()` 切换底层转换器的方向；单向的
 * 通道也是如此——构造时不切换，转换器在首次读或写时才切到所需方向（见 `init_cvt()`）。
 *
 * @note 关于读缓冲区与逻辑位置的语义细节（尤其是过度回退时位置在起点处饱和为 0），
 *       见 putbackc()、tell() 与 switch_to_put() 的说明。
 *
 * @note 方向约束落在构造函数上：从设备构造、不带工厂的两个查设备的能力，带工厂的两个改查整条管线
 *       （`cvt_fits_direction`），因为管线可以比设备更弱；接收现成转换器的那个查该转换器本身
 *       （`cvt_direction_capable`）。
 *
 * @tparam TDevice 底层设备类型，须满足 `io_device`；构造时 `IsIn` 还要求
 *         `dev_cpt::support_get`、`IsOut` 还要求 `dev_cpt::support_put`。
 * @tparam TChar 字符类型（转换器管线暴露的内部数据类型）。
 * @tparam IsIn 是否支持输入操作。
 * @tparam IsOut 是否支持输出操作。
 * @endif
 *
 * @lang{EN}
 * @brief Common implementation base class for channels.
 *
 * `base_channel` wraps a converter pipeline (`runtime_cvt<TDevice, TChar>`) into a
 * character-oriented read/write interface. It optionally holds a read buffer `m_read_buf`
 * (present only when `IsIn` is true) that stores characters peeked by `getc()` and
 * pushed back by `putbackc()`.
 *
 * Whether input/output is available is decided at compile time by the template
 * parameters `IsIn`/`IsOut`; the corresponding member functions are constrained via
 * `requires` to be available only when the matching capability is enabled. When both are
 * true the object is bidirectional. Input/output operations automatically call
 * `switch_to_get()`/`switch_to_put()` to switch the underlying converter's direction as
 * needed; so does a unidirectional channel, which does not switch on construction -- its
 * converter turns to the direction it needs on the first read or write (see `init_cvt()`).
 *
 * @note For the detailed semantics of the read buffer and the logical position (in
 *       particular, the position saturating at 0 on over-putback), see putbackc(),
 *       tell(), and switch_to_put().
 *
 * @note The direction constraint sits on the constructors: the two that build from a device
 *       without a creator check the device's capabilities, the creator-taking ones check the
 *       whole pipeline (`cvt_fits_direction`), since a pipeline may be weaker than its device,
 *       and the one taking a ready-made converter checks that converter
 *       (`cvt_direction_capable`).
 *
 * @tparam TDevice The underlying device type; must satisfy `io_device`. To construct one, `IsIn`
 *         additionally requires `dev_cpt::support_get` and `IsOut` `dev_cpt::support_put`.
 * @tparam TChar The character type (the internal data type exposed by the converter
 *         pipeline).
 * @tparam IsIn Whether input operations are supported.
 * @tparam IsOut Whether output operations are supported.
 * @endif
 */
template <io_device TDevice, typename TChar, bool IsIn, bool IsOut>
    requires (IsIn || IsOut)
class base_channel
{
public:
    using device_type = TDevice;
    using char_type = TChar;

public:
    /**
     * @lang{ZH}
     * @brief 从设备构造一个仅输出的通道（无转换，直连根转换器）。
     * @param dev 底层设备（按值取走所有权）。
     * @endif
     *
     * @lang{EN}
     * @brief Constructs an output-only channel from a device (no conversion, wired
     * directly to the root converter).
     * @param dev The underlying device (ownership taken by value).
     * @endif
     */
    explicit base_channel(TDevice dev)
        requires (IsOut && dev_cpt::support_put<TDevice>
                  && (!IsIn || dev_cpt::support_get<TDevice>))
        : m_cvt(no_rb_root_cvt{std::move(dev)})
    {
        init_cvt();
    }

    /**
     * @lang{ZH}
     * @brief 用转换器工厂在设备之上构建转换管线，构造一个输出通道。
     * @tparam TCreator 转换器工厂类型，须满足 `cvt_creator`。
     * @param dev 底层设备（按值取走所有权）。
     * @param creator 用于在根转换器之上创建转换管线的工厂。
     * @endif
     *
     * @lang{EN}
     * @brief Constructs an output channel, building a converter pipeline on top of
     * the device via a converter creator.
     * @tparam TCreator The converter creator type; must satisfy `cvt_creator`.
     * @param dev The underlying device (ownership taken by value).
     * @param creator The creator used to build the converter pipeline over the root
     * converter.
     * @endif
     */
    template <cvt_creator TCreator>
    base_channel(TDevice dev, const TCreator& creator)
        requires (IsOut && cvt_fits_direction<no_rb_root_cvt<TDevice>, TCreator, IsIn, IsOut>)
        : m_cvt(creator.create(no_rb_root_cvt{std::move(dev)}))
    {
        init_cvt();
    }

    /**
     * @lang{ZH}
     * @brief 从设备构造一个仅输入的通道（无转换）。
     * @param dev 底层设备（按值取走所有权）。
     * @param buffered_read 是否为根转换器启用回读缓冲（`rb_root_cvt`）；为 false 时使用
     *        不带回读缓冲的根转换器（`no_rb_root_cvt`）。默认 true。
     * @endif
     *
     * @lang{EN}
     * @brief Constructs an input-only channel from a device (no conversion).
     * @param dev The underlying device (ownership taken by value).
     * @param buffered_read Whether to enable the read-back buffer on the root converter
     *        (`rb_root_cvt`); when false, the root converter without a read-back buffer
     *        (`no_rb_root_cvt`) is used. Defaults to true.
     * @endif
     */
    explicit base_channel(TDevice dev, bool buffered_read = true)
        requires (IsIn && !IsOut && dev_cpt::support_get<TDevice>)
        : m_cvt(buffered_read ? runtime_cvt<TDevice, TChar>(rb_root_cvt{std::move(dev)})
                              : runtime_cvt<TDevice, TChar>(no_rb_root_cvt{std::move(dev)}))
    {
        init_cvt();
    }

    /**
     * @lang{ZH}
     * @brief 用转换器工厂在设备之上构建转换管线，构造一个输入通道。
     * @tparam TCreator 转换器工厂类型，须满足 `cvt_creator`。
     * @param dev 底层设备（按值取走所有权）。
     * @param creator 用于在根转换器之上创建转换管线的工厂。
     * @param buffered_read 是否为根转换器启用回读缓冲，语义同上。默认 true。
     * @endif
     *
     * @lang{EN}
     * @brief Constructs an input channel, building a converter pipeline on top of
     * the device via a converter creator.
     * @tparam TCreator The converter creator type; must satisfy `cvt_creator`.
     * @param dev The underlying device (ownership taken by value).
     * @param creator The creator used to build the converter pipeline over the root
     * converter.
     * @param buffered_read Whether to enable the read-back buffer on the root converter,
     *        with the same meaning as above. Defaults to true.
     * @endif
     */
    template <cvt_creator TCreator>
    base_channel(TDevice dev, const TCreator& creator, bool buffered_read = true)
        requires (IsIn && !IsOut
                  && cvt_fits_direction<rb_root_cvt<TDevice>,    TCreator, IsIn, IsOut>
                  && cvt_fits_direction<no_rb_root_cvt<TDevice>, TCreator, IsIn, IsOut>)
        : m_cvt(buffered_read ? runtime_cvt<TDevice, TChar>(creator.create(rb_root_cvt{std::move(dev)}))
                              : runtime_cvt<TDevice, TChar>(creator.create(no_rb_root_cvt{std::move(dev)})))
    {
        init_cvt();
    }

    /**
     * @lang{ZH}
     * @brief 在一个现成的转换器上构造通道，用于上面几种按设备自动搭建的管线之外的情形
     *        （如标准输入流以 `stdin_root_cvt` 为根）。
     * @tparam TCvt 转换器类型，须满足 `io_converter`，设备类型为 `TDevice`、内部类型为 `TChar`，
     *         并具备通道所需的方向。
     * @param cvt 转换器（按值取走所有权）。
     * @endif
     *
     * @lang{EN}
     * @brief Constructs a channel on a ready-made converter, for pipelines other than the
     *        ones the constructors above build from a device (the standard input streams'
     *        pipeline rooted at `stdin_root_cvt`, say).
     * @tparam TCvt The converter type; must satisfy `io_converter`, with `TDevice` as its
     *         device type, `TChar` as its internal type, and the directions the channel needs.
     * @param cvt The converter (ownership taken by value).
     * @endif
     */
    template <io_converter TCvt>
        requires (std::same_as<typename TCvt::device_type, TDevice>
                  && std::same_as<typename TCvt::internal_type, TChar>
                  && cvt_direction_capable<TCvt, IsIn, IsOut>)
    explicit base_channel(TCvt cvt)
        : m_cvt(runtime_cvt<TDevice, TChar>(std::move(cvt)))
    {
        init_cvt();
    }

    base_channel(const base_channel& val) = default;
    base_channel(base_channel&&) = default;
    base_channel& operator=(const base_channel&) = default;

    // Not defaulted: a self-move would drop the characters put back or read ahead. Self-move
    // changes nothing, as for every IOv2 type with state of its own.
    base_channel& operator=(base_channel&& val)
        noexcept(std::is_nothrow_move_assignable_v<decltype(m_cvt)> &&
                 std::is_nothrow_move_assignable_v<decltype(m_read_buf)>)
    {
        if (this != &val)
        {
            m_cvt      = std::move(val.m_cvt);
            m_read_buf = std::move(val.m_read_buf);
        }
        return *this;
    }
    ~base_channel() = default;

public:
    /**
     * @lang{ZH}
     * @name 读取操作（仅 IsIn）
     * @{
     * @endif
     * @lang{EN}
     * @name Read operations (IsIn only)
     * @{
     * @endif
     */

    /**
     * @lang{ZH}
     * @brief 预读（peek）当前字符但不消费它。
     *
     * 若读缓冲区非空，返回其栈顶字符；否则从底层转换器读取一个字符，压入读缓冲区栈顶后
     * 返回。因此该字符**下一次**仍会被 getc()/bumpc() 读到。
     * @return 当前字符；若已到达末尾则为空的 optional。
     * @note 先切换到输入方向（见 `switch_to_get()`）。
     * @endif
     *
     * @lang{EN}
     * @brief Peeks the current character without consuming it.
     *
     * If the read buffer is non-empty, returns its top character; otherwise reads one
     * character from the underlying converter, pushes it onto the read buffer, and returns
     * it. The character therefore remains available to the **next** getc()/bumpc().
     * @return The current character; an empty optional if the end has been reached.
     * @note It first switches to the input direction (see `switch_to_get()`).
     * @endif
     */
    std::optional<char_type> getc() requires (IsIn)
    {
        switch_to_get();

        if (!m_read_buf.empty()) return m_read_buf.back();

        char_type c;
        if (m_cvt.get(&c, 1) == 0) return std::optional<char_type>{};
        m_read_buf.push_back(c);
        return c;
    }

    /**
     * @lang{ZH}
     * @brief 读取并消费当前字符。
     *
     * 若读缓冲区非空，弹出并返回其栈顶字符；否则直接从底层转换器读取一个字符返回。
     * @return 被读取的字符；若已到达末尾则为空的 optional。
     * @note 先切换到输入方向（见 `switch_to_get()`）。
     * @endif
     *
     * @lang{EN}
     * @brief Reads and consumes the current character.
     *
     * If the read buffer is non-empty, pops and returns its top character; otherwise
     * reads one character directly from the underlying converter and returns it.
     * @return The character read; an empty optional if the end has been reached.
     * @note It first switches to the input direction (see `switch_to_get()`).
     * @endif
     */
    std::optional<char_type> bumpc() requires (IsIn)
    {
        switch_to_get();

        if (!m_read_buf.empty())
        {
            char_type c = m_read_buf.back();
            m_read_buf.pop_back();
            return c;
        }

        char_type c;
        if (m_cvt.get(&c, 1) == 0) return std::optional<char_type>{};
        return c;
    }

    /**
     * @lang{ZH}
     * @brief 先消费当前字符，再预读下一个字符。
     *
     * 等价于先调用 bumpc() 前进一个字符，再调用 getc() 预读。
     * @return 下一个字符；若前进或预读遇到末尾则为空的 optional。
     * @endif
     *
     * @lang{EN}
     * @brief Consumes the current character, then peeks the next one.
     *
     * Equivalent to calling bumpc() to advance by one character, then getc() to peek.
     * @return The next character; an empty optional if advancing or peeking hits the end.
     * @endif
     */
    std::optional<char_type> nextc() requires (IsIn)
    {
        if (!bumpc().has_value())
            return std::optional<char_type>{};
        return getc();
    }

    /**
     * @lang{ZH}
     * @brief 批量读取最多 `n` 个字符到缓冲区 `s`。
     *
     * 先耗尽读缓冲区中已有的字符，再从底层转换器继续读取，直到取满 `n` 个或到达末尾。
     * @param s 目标缓冲区。
     * @param n 最多读取的字符数。
     * @param got 可选出参。非空时，始终反映已读入 `s` 的字符数——包括**抛出异常时**：本函数
     *        抛出后，`*got` 仍是已消费并写入 `s` 的准确数量，调用方据此可完整交付这批数据，
     *        不会丢失。返回值只在正常返回时可用，故需要异常路径下的计数时必须使用本参数。
     * @return 实际读取的字符数；`s` 为 nullptr 或 `n` 为 0 时返回 0。
     * @note 先切换到输入方向（见 `switch_to_get()`）。
     * @endif
     *
     * @lang{EN}
     * @brief Reads up to `n` characters in bulk into the buffer `s`.
     *
     * First drains the characters already in the read buffer, then continues reading from
     * the underlying converter until `n` characters are obtained or the end is reached.
     * @param s The destination buffer.
     * @param n The maximum number of characters to read.
     * @param got Optional out-parameter. When non-null it always reflects the number of
     *        characters already read into `s` -- including **when an exception is thrown**:
     *        after this function throws, `*got` is still the exact number consumed and
     *        written into `s`, so the caller can deliver that data instead of losing it.
     *        The return value is only available on a normal return, so this parameter is
     *        required whenever the count is needed on the exception path.
     * @return The number of characters actually read; 0 if `s` is nullptr or `n` is 0.
     * @note It first switches to the input direction (see `switch_to_get()`).
     * @endif
     */
    std::size_t getn(char_type* s, std::size_t n, std::size_t* got = nullptr) requires (IsIn)
    {
        if (got) *got = 0;
        if ((s == nullptr) || (n == 0)) return 0;

        switch_to_get();

        std::size_t res = 0;
        while (!m_read_buf.empty())
        {
            *s++ = m_read_buf.back();
            m_read_buf.pop_back();
            if (++res == n) break;
        }
        if (got) *got = res;

        while (res < n)
        {
            std::size_t c = m_cvt.get(s, n - res);
            assert(c <= n - res);
            if (c == 0) break;
            res += c;
            s += c;
            if (got) *got = res;
        }
        return res;
    }

    /**
     * @lang{ZH}
     * @brief 查询是否已到达输入末尾。
     *
     * 仅当读缓冲区为空**且**底层转换器也报告 EOF 时才返回 true——只要读缓冲区中还残留
     * 字符（例如 peek 或 put-back 的内容），就不算末尾。
     * @return 已到达末尾则为 true。
     * @note 先切换到输入方向（见 `switch_to_get()`）。
     * @endif
     *
     * @lang{EN}
     * @brief Queries whether the end of input has been reached.
     *
     * Returns true only when the read buffer is empty **and** the underlying converter
     * also reports EOF — as long as characters remain in the read buffer (e.g. peeked or
     * put-back content), the end is not considered reached.
     * @return true if the end has been reached.
     * @note It first switches to the input direction (see `switch_to_get()`).
     * @endif
     */
    bool is_eof() requires (IsIn)
    {
        switch_to_get();
        return (this->m_read_buf.empty()) && (m_cvt.is_eof());
    }

    /**
     * @lang{ZH}
     * @brief 将字符压回读缓冲区，使其成为下一次读取操作返回的字符。
     *
     * 将字符压回读缓冲区，使其成为下一次读取操作返回的字符。
     * 回退按调用次数计数，不校验压回的字符是否与原始读取内容一致——调用方可以用任意
     * 字符替换原始内容（例如 `getc()` 读到 'b' 之后压回 '?'，之后仍按回退了 1 个字符计数）。
     * 压回次数没有上限，包括超过实际已读取字符数的情形；此时 tell() 报告的逻辑位置会在
     * 流起点处饱和（钳位为 0），不会产生 size_t 下溢的错误巨大值，见 tell()。
     * @endif
     *
     * @lang{EN}
     * @brief Pushes a character back into the read buffer so it becomes the next
     * character returned by a subsequent read.
     *
     * Pushes a character back into the read buffer so it becomes the next character
     * returned by a subsequent read. Put-back is counted by call count only; the
     * pushed-back character is not required to match what was actually read, so the
     * caller may substitute arbitrary content (e.g. push back '?' after `getc()`
     * returned 'b' — this still counts as one character rewound). There is no upper
     * bound on how many times this may be called, including beyond the number of
     * characters actually read; in that case the logical position reported by tell()
     * saturates at the stream origin (clamped to 0) instead of wrapping around as a
     * huge size_t value — see tell().
     * @endif
     */
    void putbackc(char_type ch) requires (IsIn)
    {
        switch_to_get();
        m_read_buf.push_back(ch);
    }

    /**
     * @lang{ZH}
     * @brief 把读缓冲区里尚未消费的字符交给 @p f，由它决定是否接手。
     *
     * 以 `f(first, last)` 调用 @p f，`[first, last)` 按**流中的顺序**列出读缓冲区里的字符
     * （第一个就是下一次读取会返回的字符），不发生拷贝。@p f 返回 `true` 表示已全部接手，
     * 读缓冲区随即清空；返回 `false` 表示不接手，读缓冲区保持原样。
     *
     * 用途：标准输入把偷看、压回的字符还给底层（C stdio 或共享输入源），使其他读者也能读到。
     * @tparam F 可以 `(const_reverse_iterator, const_reverse_iterator)` 调用、返回值可转为 `bool`。
     * @param f 接手字符的回调。迭代器只在调用期间有效，@p f 不得经本通道读写。
     * @note @p f 抛出异常时读缓冲区保持原样，异常照常传出。
     * @note 读缓冲区为空时不调用 @p f。
     * @endif
     *
     * @lang{EN}
     * @brief Offers the read buffer's not-yet-consumed characters to @p f, which decides
     * whether to take them.
     *
     * Calls `f(first, last)`, where `[first, last)` lists the read buffer's characters **in
     * stream order** (the first one is what the next read would return), without copying. When
     * @p f returns `true` it has taken them all and the read buffer is cleared; when it returns
     * `false` it has declined and the read buffer is left as it is.
     *
     * Purpose: standard input hands its peeked and put-back characters back to the layer below
     * (C stdio or the shared input source), so other readers can see them.
     * @tparam F Callable with `(const_reverse_iterator, const_reverse_iterator)`, returning
     *         something convertible to `bool`.
     * @param f The callback that takes the characters. The iterators are valid only during the
     *          call, and @p f must not read or write through this channel.
     * @note If @p f throws, the read buffer is left as it is and the exception propagates.
     * @note @p f is not called when the read buffer is empty.
     * @endif
     */
    template <typename F>
        requires (IsIn &&
                  std::is_convertible_v<
                      std::invoke_result_t<F,
                                           typename std::basic_string<char_type>::const_reverse_iterator,
                                           typename std::basic_string<char_type>::const_reverse_iterator>,
                      bool>)
    void hand_back(F&& f)
    {
        if (m_read_buf.empty()) return;
        // m_read_buf is a stack whose back() is the next char, so reverse order is stream order.
        if (std::forward<F>(f)(m_read_buf.crbegin(), m_read_buf.crend()))
            m_read_buf.clear();
    }
    /**
     * @lang{ZH} @} @endif
     * @lang{EN} @} @endif
     */

    /**
     * @lang{ZH}
     * @name 写入操作（仅 IsOut）
     * @{
     * @endif
     * @lang{EN}
     * @name Write operations (IsOut only)
     * @{
     * @endif
     */

    /**
     * @lang{ZH}
     * @brief 写入单个字符。
     * @param ch 要写入的字符。
     * @note 先切换到输出方向（见 `switch_to_put()`）。
     * @endif
     *
     * @lang{EN}
     * @brief Writes a single character.
     * @param ch The character to write.
     * @note It first switches to the output direction (see `switch_to_put()`).
     * @endif
     */
    void putc(char_type ch) requires (IsOut)
    {
        switch_to_put();
        m_cvt.put(&ch, 1);
    }

    /**
     * @lang{ZH}
     * @brief 批量写入 `n` 个字符。
     * @param s 源缓冲区。
     * @param n 要写入的字符数。
     * @note `s` 为 nullptr 或 `n` 为 0 时不做任何事。否则先切换到输出方向（见 `switch_to_put()`）。
     * @endif
     *
     * @lang{EN}
     * @brief Writes `n` characters in bulk.
     * @param s The source buffer.
     * @param n The number of characters to write.
     * @note Does nothing if `s` is nullptr or `n` is 0. Otherwise it first switches to the
     * output direction (see `switch_to_put()`).
     * @endif
     */
    void putn(const char_type* s, std::size_t n) requires (IsOut)
    {
        if ((s == nullptr) || (n == 0)) return;

        switch_to_put();
        m_cvt.put(s, n);
    }

    /**
     * @lang{ZH}
     * @brief 刷新输出，将缓冲数据推送到底层设备。
     * @note 不切换方向：转换器处于输入方向时没有待写的数据，其 `flush()` 什么也不做。
     *       双向模式下切换会有副作用——读缓冲被清空、对只能在末尾从读换写的转换器
     *       （变长编码的 `code_cvt`、`newline_cvt`）读到一半时失败——而换来的只是一次空操作。
     * @endif
     *
     * @lang{EN}
     * @brief Flushes output, pushing buffered data to the underlying device.
     * @note It does not switch direction: a converter facing input has nothing to write, and
     *       its `flush()` does nothing. In bidirectional mode a switch would have side effects
     *       -- the read buffer cleared, and a failure midway through reading for converters
     *       that turn from reading to writing only at the end (`code_cvt` with a
     *       variable-length encoding, `newline_cvt`) -- for nothing but a no-op.
     * @endif
     */
    void flush() requires (IsOut)
    {
        m_cvt.flush();
    }
    /**
     * @lang{ZH} @} @endif
     * @lang{EN} @} @endif
     */

    /**
     * @lang{ZH}
     * @name 定位操作
     * @{
     * @endif
     * @lang{EN}
     * @name Positioning operations
     * @{
     * @endif
     */
    /**
     * @lang{ZH}
     * @brief 返回当前逻辑读取位置。
     *
     * 返回当前逻辑读取位置。
     * 若通过 putbackc() 压回的字符数超过了实际从底层转换器读取的字符数（见 putbackc()
     * 的按次数计数、不校验内容的语义），本函数返回的位置在流起点处饱和为 0，而不是让
     * 减法在 size_t 上下溢产生一个巨大的错误值。
     * @endif
     *
     * @lang{EN}
     * @brief Returns the current logical read position.
     *
     * Returns the current logical read position.
     * If more characters have been pushed back via putbackc() than have actually
     * been read from the underlying converter (see putbackc()'s count-based,
     * content-agnostic semantics), the position returned here saturates at the
     * stream origin (0) rather than letting the subtraction wrap around to a huge
     * size_t value.
     * @endif
     */
    [[nodiscard]] std::size_t tell() const
    {
        if constexpr (IsIn)
        {
            const std::size_t res1 = m_cvt.tell();
            const std::size_t res2 = m_read_buf.size();
            if (res1 < res2) return 0;
            return res1 - res2;
        }
        else
            return m_cvt.tell();
    }

    /**
     * @lang{ZH}
     * @brief 定位到绝对位置 `pos`。
     * @param pos 目标绝对位置。
     * @note 若支持输入，定位会清空读缓冲区（丢弃已 peek/put-back 的字符）。
     * @endif
     *
     * @lang{EN}
     * @brief Seeks to the absolute position `pos`.
     * @param pos The target absolute position.
     * @note If input is supported, seeking clears the read buffer (discarding any
     * peeked/put-back characters).
     * @endif
     */
    void seek(std::size_t pos)
    {
        m_cvt.seek(pos);
        if constexpr (IsIn)
            m_read_buf.clear();
    }

    /**
     * @lang{ZH}
     * @brief 从尾定位（相对末尾偏移 `pos`，`0` 表示末尾）。
     * @param pos 相对末尾处的偏移量。
     * @note 若支持输入，定位会清空读缓冲区（丢弃已 peek/put-back 的字符）。
     * @endif
     *
     * @lang{EN}
     * @brief Seeks to the position `pos` measured from the end (`0` is the end).
     * @param pos The offset from the end.
     * @note If input is supported, seeking clears the read buffer (discarding any
     * peeked/put-back characters).
     * @endif
     */
    void rseek(std::size_t pos)
    {
        m_cvt.rseek(pos);
        if constexpr (IsIn)
            m_read_buf.clear();
    }
    /**
     * @lang{ZH} @} @endif
     * @lang{EN} @} @endif
     */

    /**
     * @lang{ZH}
     * @name 读/写方向切换
     * @{
     * @endif
     * @lang{EN}
     * @name Read/write direction switching
     * @{
     * @endif
     */
    /**
     * @lang{ZH}
     * @brief 切换到输入模式。
     * @note 直接委托给底层转换器的 switch_to_get()。读操作（`getc()`、`bumpc()`、`getn()`、
     *       `is_eof()`、`putbackc()`）都先经本函数切换；只读通道的转换器在首次读取前可能仍
     *       处于输出方向（见 `init_cvt()`），也在这里切换。
     * @endif
     *
     * @lang{EN}
     * @brief Switches to input mode.
     * @note Delegates directly to the underlying converter's switch_to_get(). Read operations
     *       (`getc()`, `bumpc()`, `getn()`, `is_eof()`, `putbackc()`) all switch through here
     *       first; a read-only channel's converter may still face output before the first
     *       read (see `init_cvt()`), and switches here too.
     * @endif
     */
    void switch_to_get() requires (IsIn)
    {
        m_cvt.switch_to_get();
    }

    /**
     * @lang{ZH}
     * @brief 切换到输出模式。
     *
     * 若读缓冲区中还留有已被 `getc()`/`putbackc()` 取出但尚未消费的字符，则必须先把底层
     * 转换器的物理位置回退到这些字符对应的逻辑位置，才能保证之后再切回输入模式时仍从**同一
     * 逻辑位置**继续读——这一步依赖底层转换器支持定位（`cvt_cpt::support_positioning`）。
     * 因此，只支持读写与方向切换而不支持定位的转换器，在读缓冲区非空时无法调用本函数；
     * 读缓冲区为空时切换方向则不需要定位支持。
     *
     * 回退恢复的是**位置**而不是**内容**：读缓冲区随即被清空，因此 `putbackc()` 压回的
     * **替换**字符与**过量**压回都会在这里静默丢失，切回输入后读到的是底层的原始数据；
     * 未经替换的 `getc()`/peek 不受影响。需要保留压回内容的调用方应在切向输出之前把它消费掉。
     *
     * 过量回退时，回退目标位置（即 `tell()`）在起点处钳位为 0（见 `tell()`/`putbackc()`），
     * 因此切换后写入将从位置 0 开始。这是既定语义，非错误。
     *
     * 只写通道没有读缓冲区，本函数只切换转换器的方向：其转换器在首次写入前可能仍处于输入
     * 方向（见 `init_cvt()`），由 `putc()` / `putn()` 经本函数切换。
     * @endif
     *
     * @lang{EN}
     * @brief Switches to output mode.
     *
     * If the read buffer still holds characters fetched by `getc()`/`putbackc()` but not yet
     * consumed, the underlying converter's physical position must first be rewound to the logical
     * position those characters represent, so that a later switch back to input resumes from that
     * same logical position -- which requires the converter to support positioning
     * (`cvt_cpt::support_positioning`). A converter that supports get, put and direction
     * switching but not positioning therefore cannot call this function while the read buffer is
     * non-empty; with an empty read buffer, switching needs no positioning support.
     *
     * The rewind restores the position, not the contents: the read buffer is then cleared, so a
     * **substituted** put-back character and any **over-putback** are silently lost here, and
     * switching back to input reads the underlying data instead; an unsubstituted `getc()`/peek
     * is unaffected. A caller that needs the pushed-back content preserved should consume it
     * before switching to output.
     *
     * On over-putback the rewind target (i.e. `tell()`) saturates at the stream origin 0 (see
     * `tell()`/`putbackc()`), so writing after the switch begins at position 0. This is
     * by-design behavior, not a bug.
     *
     * A write-only channel has no read buffer, and this function only switches its
     * converter's direction: that converter may still face input before the first write (see
     * `init_cvt()`), and `putc()` / `putn()` switch it through here.
     * @endif
     *
     * @throws cvt_error
     * @lang{ZH} 有两个抛出源：(1) 读缓冲区非空，而回退这些字符所需的定位被转换器拒绝；
     * (2) 转换器拒绝离开读方向——这一源与读缓冲区是否为空无关。前者抛在清空之前，后者抛在
     * 清空之后。 @endif
     * @lang{EN} Two sources: (1) the read buffer is non-empty and the converter refuses the
     * reposition needed to rewind those characters; (2) the converter refuses to leave the get
     * direction -- this one is independent of the read buffer. The first throws before the clear,
     * the second after it. @endif
     */
    void switch_to_put() requires (IsOut)
    {
        if constexpr (IsIn)
        {
            if (!m_read_buf.empty())
            {
                try
                {
                    const std::size_t pos = tell();
                    m_cvt.seek(pos);
                }
                catch (const cvt_error& e)
                {
                    throw cvt_error("base_channel::switch_to_put fails: cannot reposition "
                                     + std::to_string(m_read_buf.size())
                                     + " buffered/put-back character(s) before switching to output mode: "
                                     + e.what());
                }
                // Must immediately follow a *successful* seek: the seek consumed the buffer, and
                // tell() subtracts m_read_buf.size(), so keeping it would subtract twice. A failed
                // seek skips this and leaves the buffer intact; a throw from the switch below
                // therefore finds it already cleared. Both are by design -- see iostream's @warning.
                m_read_buf.clear();
            }
        }
        m_cvt.switch_to_put();
    }
    /**
     * @lang{ZH} @} @endif
     * @lang{EN} @} @endif
     */

    /**
     * @lang{ZH}
     * @name 其他（设备/转换器接口透传）
     * @{
     * @endif
     * @lang{EN}
     * @name Others (device/converter interface pass-through)
     * @{
     * @endif
     */
    /**
     * @lang{ZH}
     * @brief 返回对底层设备的引用。
     * @return 底层设备的引用。
     * @endif
     *
     * @lang{EN}
     * @brief Returns a reference to the underlying device.
     * @return A reference to the underlying device.
     * @endif
     */
    device_type& device()
    {
        return m_cvt.device();
    }

    /**
     * @lang{ZH}
     * @brief 分离并取回底层设备。
     *
     * 在支持输入且读缓冲区非空时，先尝试把底层转换器定位回逻辑读位置（`tell()`），以便交还
     * 的设备停在正确位置，随后清空读缓冲区。该定位失败会被**有意吞掉**：不支持定位的设备
     * （如管道/终端的 stdin）本就无法满足此重定位，报告它会让此类设备上例行的
     * `detach()`/`attach()` 循环开始抛异常；对这类设备而言，丢失预读数据是不可避免的代价。
     * @warning 在不支持定位的设备上，丢失的不只是本缓冲区里的那个前瞻字符：根转换器自己的读缓冲
     *          （`root_cvt`，最多 `s_buffer_length` 字节的已读未消费数据）也在 `m_cvt.detach()` 里一并
     *          丢弃，见 `root_cvt::detach`。`reset()` 这类分离再附接的操作因此会丢掉已预读的输入，
     *          需要保留时应在读取之前进行。
     * @return 一个 pair：取回的设备，以及转换器在分离过程中捕获的异常指针（可能为空）。
     * @note 本函数为 noexcept。
     * @endif
     *
     * @lang{EN}
     * @brief Detaches and retrieves the underlying device.
     *
     * When input is supported and the read buffer is non-empty, it first tries to reposition the
     * underlying converter back to the logical read position (`tell()`), so that the returned
     * device stops at the correct place, then clears the read buffer. A failure of that
     * reposition is **swallowed on purpose**: a device that does not support positioning (e.g. a
     * pipe/tty-backed stdin) inherently cannot honor it, and reporting it would make routine
     * `detach()`/`attach()` cycles on such devices start throwing; for those devices, losing the
     * lookahead is the unavoidable cost.
     * @warning On a device that does not support positioning, more than this buffer's one
     *          lookahead character is lost: the root converter's own read buffer (`root_cvt`, up
     *          to `s_buffer_length` bytes already read but not yet consumed) is discarded too,
     *          inside `m_cvt.detach()`; see `root_cvt::detach`. Operations that detach and
     *          reattach, such as `reset()`, therefore drop input already read ahead; where it
     *          must be kept, they belong before any read.
     * @return A pair: the retrieved device, and the exception pointer captured by the
     * converter during detach (possibly null).
     * @note This function is noexcept.
     * @endif
     */
    std::pair<device_type, std::exception_ptr> detach() noexcept
    {
        if constexpr (IsIn)
        {
            if (!m_read_buf.empty())
            {
                try
                {
                    // On over-putback (more put-back than actually read), tell()
                    // saturates at 0, so the device is handed back positioned at the
                    // stream origin. That is consistent with the logical read cursor
                    // being at 0; see tell()/putbackc() and switch_to_put().
                    const std::size_t pos = tell();
                    m_cvt.seek(pos);
                }
                catch (...) // NOLINT(bugprone-empty-catch)
                {
                    // Swallowed on purpose: a device that doesn't support positioning
                    // (e.g. a pipe/tty-backed stdin) can never honor this reposition,
                    // and that is an inherent property of the device, not an
                    // actionable failure - the caller could not have repositioned it
                    // either after getting it back. Reporting this error would make
                    // routine detach()/attach() cycles on such devices start throwing
                    // (e.g. reset() right after a formatted read has left
                    // one buffered lookahead character), even though nothing is
                    // actually broken; losing that lookahead (and, below, the root
                    // converter's read buffer) is the
                    // accepted, unavoidable cost for non-positionable devices.
                }
                m_read_buf.clear();
            }
        }
        return m_cvt.detach();
    }

    /**
     * @lang{ZH}
     * @brief 附加一个新设备并重新初始化转换器。
     * @param dev 要附加的设备；默认为一个默认构造的设备。
     * @note 若支持输入，会先清空读缓冲区。
     * @endif
     *
     * @lang{EN}
     * @brief Attaches a new device and re-initializes the converter.
     * @param dev The device to attach; defaults to a default-constructed device.
     * @note If input is supported, the read buffer is cleared first.
     * @endif
     */
    void attach(device_type&& dev = device_type{})
    {
        if constexpr (IsIn)
            m_read_buf.clear();
        m_cvt.attach(std::move(dev));
        init_cvt();
    }

    /**
     * @lang{ZH}
     * @brief 向底层转换器应用一个行为策略。
     * @param acc 行为策略对象。
     * @endif
     *
     * @lang{EN}
     * @brief Applies a behavior policy to the underlying converter.
     * @param acc The behavior policy object.
     * @endif
     */
    void adjust(const cvt_behavior& acc)
    {
        m_cvt.adjust(acc);
    }

    /**
     * @lang{ZH}
     * @brief 从底层转换器提取内部状态。
     * @param acc 用于接收状态的对象。
     * @endif
     *
     * @lang{EN}
     * @brief Extracts internal state from the underlying converter.
     * @param acc The object that receives the state.
     * @endif
     */
    void retrieve(cvt_status& acc) const
    {
        m_cvt.retrieve(acc);
    }

    /**
     * @lang{ZH}
     * @brief 取出底层转换器管线最外层的内核，转发 `runtime_cvt::target()`。
     * @tparam KernelType 期望的内核类型，须与管线最外层的类型精确一致。
     * @return 类型一致时返回指向该内核的指针，否则（包括管线为空）返回空指针。
     * @endif
     *
     * @lang{EN}
     * @brief Hands out the outermost kernel of the underlying converter pipeline; forwards to
     * `runtime_cvt::target()`.
     * @tparam KernelType The expected kernel type; it must match the pipeline's outermost type
     *         exactly.
     * @return A pointer to that kernel when the type matches, otherwise (including an empty
     *         pipeline) a null pointer.
     * @endif
     */
    template <typename KernelType>
    KernelType* cvt_target() noexcept
    {
        return m_cvt.template target<KernelType>();
    }

    /// @lang{ZH} `cvt_target()` 的 const 版本。 @endif @lang{EN} The const overload of `cvt_target()`. @endif
    template <typename KernelType>
    [[nodiscard]] const KernelType* cvt_target() const noexcept
    {
        return m_cvt.template target<KernelType>();
    }
    /**
     * @lang{ZH} @} @endif
     * @lang{EN} @} @endif
     */

private:
    /**
     * @lang{ZH}
     * @brief 初始化转换器：建立初始 I/O 状态并进入主内容阶段。
     *
     * 调用底层转换器的 bos()（建立初始状态并返回初始方向）与 main_cont_beg()，不切换方向：
     * 无论单向还是双向，通道都在首次读（`switch_to_get()`）或写（`switch_to_put()`）时才把
     * 转换器切到所需方向。读 → 写的切换可能要求位于流的末尾（变长编码的 `code_cvt`、
     * `newline_cvt`），而首次写入之前还可能有重定位（如追加模式的 `rseek(0)`），在构造时
     * 就切换会在开头失败。
     * @endif
     *
     * @lang{EN}
     * @brief Initializes the converter: establishes the initial I/O state and enters the
     * main content phase.
     *
     * Calls the underlying converter's bos() (which establishes the initial state and
     * returns the initial direction) and main_cont_beg(), without switching direction:
     * unidirectional or not, a channel switches its converter to the direction it needs on
     * the first read (`switch_to_get()`) or write (`switch_to_put()`). A read → write switch
     * may require standing at the end of the stream (`code_cvt` with a variable-length
     * encoding, `newline_cvt`), and a repositioning may come before the first write
     * (appmode's `rseek(0)`, say), so switching on construction would fail at the start.
     * @endif
     */
    void init_cvt()
    {
        m_cvt.bos();
        m_cvt.main_cont_beg();
    }

private:
    runtime_cvt<TDevice, TChar> m_cvt;      ///< @lang{ZH} 底层转换器管线。 @endif @lang{EN} The underlying converter pipeline. @endif

    /**
     * @lang{ZH}
     * @brief 读缓冲区，保存已 peek/put-back 的字符（仅 IsIn 时存在）。
     *
     * 本缓冲区只在一端进出，是个后进先出栈，栈顶放在**末尾**：末尾即为下一次读取将返回的
     * 字符，压入与弹出都是 `push_back` / `pop_back`。非输入模式下退化为 `std::monostate`，
     * 并借助 `IOV2_NO_UNIQUE_ADDRESS` 不占用对象空间。
     * @endif
     *
     * @lang{EN}
     * @brief Read buffer holding peeked/put-back characters (present only when IsIn).
     *
     * This buffer is pushed and popped at one end only, making it a LIFO stack whose top is
     * kept at the **back**: the back element is the character the next read will return, and
     * both operations are `push_back` / `pop_back`. In non-input mode it degenerates to
     * `std::monostate` and, thanks to `IOV2_NO_UNIQUE_ADDRESS`, takes no object space.
     * @endif
     */
    IOV2_NO_UNIQUE_ADDRESS
    std::conditional_t<IsIn, std::basic_string<char_type>, std::monostate> m_read_buf;
};

/**
 * @lang{ZH}
 * @brief 双向通道：同时支持输入与输出。
 *
 * `base_channel<TDevice, TChar, true, true>` 的便捷别名，并继承其全部构造函数。
 * @tparam TDevice 底层设备类型；构造时须同时支持读取与写入。
 * @tparam TChar 字符类型。
 * @endif
 *
 * @lang{EN}
 * @brief Bidirectional channel: supports both input and output.
 *
 * A convenience alias for `base_channel<TDevice, TChar, true, true>` that inherits all
 * of its constructors.
 * @tparam TDevice The underlying device type; to construct one it must support both reading
 *         and writing.
 * @tparam TChar The character type.
 * @endif
 */
template <io_device TDevice, typename TChar>
struct iochannel : public base_channel<TDevice, TChar, true, true>
{
    using base_channel<TDevice, TChar, true, true>::base_channel;
};

/**
 * @lang{ZH}
 * @brief 只读通道：仅支持输入。
 *
 * `base_channel<TDevice, TChar, true, false>` 的便捷别名，并继承其全部构造函数。
 * @tparam TDevice 底层设备类型；构造时须支持读取。
 * @tparam TChar 字符类型。
 * @endif
 *
 * @lang{EN}
 * @brief Input-only channel: supports input only.
 *
 * A convenience alias for `base_channel<TDevice, TChar, true, false>` that inherits all
 * of its constructors.
 * @tparam TDevice The underlying device type; to construct one it must support reading.
 * @tparam TChar The character type.
 * @endif
 */
template <io_device TDevice, typename TChar>
struct ichannel : public base_channel<TDevice, TChar, true, false>
{
    using base_channel<TDevice, TChar, true, false>::base_channel;
};

/**
 * @lang{ZH}
 * @brief 只写通道：仅支持输出。
 *
 * `base_channel<TDevice, TChar, false, true>` 的便捷别名，并继承其全部构造函数。
 * @tparam TDevice 底层设备类型；构造时须支持写入。
 * @tparam TChar 字符类型。
 * @endif
 *
 * @lang{EN}
 * @brief Output-only channel: supports output only.
 *
 * A convenience alias for `base_channel<TDevice, TChar, false, true>` that inherits all
 * of its constructors.
 * @tparam TDevice The underlying device type; to construct one it must support writing.
 * @tparam TChar The character type.
 * @endif
 */
template <io_device TDevice, typename TChar>
struct ochannel : public base_channel<TDevice, TChar, false, true>
{
    using base_channel<TDevice, TChar, false, true>::base_channel;
};

/**
 * @lang{ZH}
 * @name 类模板实参推导指引（CTAD）
 * @brief 由设备（及可选的转换器工厂）推导 iochannel/ichannel/ochannel 的字符类型。
 *
 * 无转换器工厂时，字符类型直接取设备的 `char_type`；提供转换器工厂时，则通过
 * `ext_to_int`（见 io/io_concepts.h）从转换管线推导出内部字符类型。
 * @{
 * @endif
 *
 * @lang{EN}
 * @name Class-template argument deduction guides (CTAD)
 * @brief Deduce the character type of iochannel/ichannel/ochannel from a device (and
 * an optional converter creator).
 *
 * Without a converter creator, the character type is taken directly from the device's
 * `char_type`; with a converter creator, the internal character type is deduced from the
 * converter pipeline via `ext_to_int` (see io/io_concepts.h).
 * @{
 * @endif
 */
template <io_device TDevice>
iochannel(TDevice) -> iochannel<TDevice, typename TDevice::char_type>;

template <io_device TDevice, cvt_creator TCreator>
iochannel(TDevice, const TCreator&) -> iochannel<TDevice, ext_to_int<no_rb_root_cvt<TDevice>, TCreator>>;

template <io_device TDevice>
ichannel(TDevice) -> ichannel<TDevice, typename TDevice::char_type>;

template <io_device TDevice, cvt_creator TCreator>
ichannel(TDevice, const TCreator&) -> ichannel<TDevice, ext_to_int<rb_root_cvt<TDevice>, TCreator>>;

template <io_device TDevice>
ichannel(TDevice, bool) -> ichannel<TDevice, typename TDevice::char_type>;

template <io_device TDevice, cvt_creator TCreator>
ichannel(TDevice, const TCreator&, bool) -> ichannel<TDevice, ext_to_int<rb_root_cvt<TDevice>, TCreator>>;

template <io_device TDevice>
ochannel(TDevice) -> ochannel<TDevice, typename TDevice::char_type>;

template <io_device TDevice, cvt_creator TCreator>
ochannel(TDevice, const TCreator&) -> ochannel<TDevice, ext_to_int<no_rb_root_cvt<TDevice>, TCreator>>;
/**
 * @lang{ZH} @} @endif
 * @lang{EN} @} @endif
 */
}
