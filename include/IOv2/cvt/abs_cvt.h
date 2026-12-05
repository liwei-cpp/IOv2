// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file abs_cvt.h
 * @lang{ZH}
 * 抽象转换器基础设施。
 *
 * 本文件提供三个核心组件：
 * - `cvt_reader`：带缓冲的读取辅助类，支持试探性读取与回退。
 * - `cvt_writer`：带缓冲的写入辅助类，支持延迟刷出与回退。
 * - `abs_cvt`：基于显式对象形参（deducing this）的抽象转换器基类，封装 BOS（流起始）处理逻辑
 *   以及可选的 flush、定位、IO 方向切换能力。
 * @endif
 *
 * @lang{EN}
 * Abstract converter infrastructure.
 *
 * This file provides three core components:
 * - `cvt_reader`: A buffered read helper that supports speculative reads and rollback.
 * - `cvt_writer`: A buffered write helper that supports deferred flushing and rollback.
 * - `abs_cvt`: An abstract converter base class built on explicit object parameters
 *   (deducing this) that encapsulates BOS
 *   (Beginning-Of-Stream) handling and optional flush, positioning, and IO-direction
 *   switching capabilities.
 * @endif
 */

#pragma once
#include <IOv2/cvt/cvt_concepts.h>

#include <cassert>
#include <cstddef>
#include <cstring>
#include <exception>
#include <type_traits>
#include <utility>
#include <vector>

namespace IOv2
{
    /**
     * @lang{ZH}
     * 带缓冲的读取辅助类。
     *
     * 封装对底层 kernel 的缓冲读取操作。内部维护两个游标：
     * - `m_cur_pos`：下一次消费数据的起始位置（当前读取位置）。
     * - `m_end_pos`：缓冲区中有效数据的末尾位置。
     *
     * 该类不可复制也不可移动，设计用于在转换过程中作为短生命周期的辅助对象使用。
     * @endif
     *
     * @lang{EN}
     * Buffered read helper class.
     *
     * Wraps buffered read operations against an underlying kernel. Two internal
     * cursors are maintained:
     * - `m_cur_pos`: start of the next data to be consumed (current read position).
     * - `m_end_pos`: end of valid data in the buffer.
     *
     * The class is neither copyable nor movable and is designed as a short-lived
     * helper object used during conversion.
     * @endif
     *
     * @tparam KernelType
     * @lang{ZH}
     * 底层 IO 转换核心类型，须满足 `io_converter` concept。
     * @endif
     * @lang{EN}
     * The underlying IO converter kernel type, which must satisfy the `io_converter` concept.
     * @endif
     */
    template <io_converter KernelType>
    class cvt_reader
    {
        using char_type = typename KernelType::internal_type;
    public:
        /**
         * @lang{ZH}
         * 构造函数。
         *
         * `cvt_reader` 不拥有 kernel、buffer 与两个游标的所有权，调用方须保证它们在
         * `cvt_reader` 生命周期内有效。游标归调用方所有，未消费的数据因此跨 `cvt_reader` 保留。
         * @endif
         *
         * @lang{EN}
         * Constructor.
         *
         * `cvt_reader` does not own the kernel, the buffer or the two cursors; the caller
         * must ensure they remain valid for the lifetime of this object. The cursors belong
         * to the caller, so unconsumed data outlives each `cvt_reader`.
         * @endif
         *
         * @param kernel
         * @lang{ZH} 对底层转换核心的引用。 @endif
         * @lang{EN} Reference to the underlying conversion kernel. @endif
         *
         * @param buffer
         * @lang{ZH} 对外部提供的缓冲区的引用，用于暂存从 kernel 读取的数据。 @endif
         * @lang{EN} Reference to an externally provided buffer used to stage data read from the kernel. @endif
         *
         * @param cur_pos
         * @lang{ZH} 当前读取游标。 @endif
         * @lang{EN} The current read cursor. @endif
         *
         * @param end_pos
         * @lang{ZH} 有效数据的末尾（独占上界）。 @endif
         * @lang{EN} The end of the valid data (exclusive upper bound). @endif
         */
        explicit cvt_reader(KernelType& kernel, std::vector<char_type>& buffer,
                            std::size_t& cur_pos, std::size_t& end_pos) // NOLINT(bugprone-easily-swappable-parameters)
            : m_kernel(kernel)
            , m_buffer(buffer)
            , m_cur_pos(cur_pos)
            , m_end_pos(end_pos) {}

        cvt_reader(const cvt_reader&) = delete;
        cvt_reader& operator=(const cvt_reader&) = delete;
        cvt_reader(cvt_reader&&) = delete;
        cvt_reader& operator=(cvt_reader&&) = delete;
        ~cvt_reader() = default;

        /**
         * @lang{ZH}
         * 保证缓冲区至少容纳 `buf_size` 个元素。
         *
         * 未消费的数据与两个游标保持不变：上一次调用留下（例如回退）的字节由下一次
         * `get_buf` 先交出。
         * @endif
         *
         * @lang{EN}
         * Make sure the buffer holds at least `buf_size` elements.
         *
         * Unconsumed data and both cursors are left alone: bytes a previous call left
         * behind (by a rollback, say) are handed out first by the next `get_buf`.
         * @endif
         *
         * @param buf_size
         * @lang{ZH} 缓冲区至少应有的元素个数。 @endif
         * @lang{EN} The least number of elements the buffer must hold. @endif
         */
        void reset(std::size_t buf_size)
        {
            // resize(buf_size) by another route: GCC 16 at -O3 reports a bogus -Warray-bounds
            // inside resize (GCC PR 128679), and resize(buf_size, char_type{}) a bogus
            // -Wstringop-overflow instead.
            if (m_buffer.size() < buf_size)
                m_buffer.insert(m_buffer.end(), buf_size - m_buffer.size(), char_type{});
        }

        /**
         * @lang{ZH}
         * 从缓冲区（或必要时从 kernel）获取数据。
         *
         * 模板参数 `Saturate` 控制当缓冲区数据不足时的行为：
         * - `Saturate=false`（默认）：尽力而为，返回实际可用的数据量，可能少于
         *   `to_max`。返回类型为 `std::pair<const char_type*, size_t>`，其中
         *   `second` 为实际返回的元素数量。
         * - `Saturate=true`：饱和模式，保证恰好返回 `to_max` 个字符；若在读取到
         *   足够数据前遭遇流末尾，则抛出 `cvt_error`。返回类型为
         *   `const char_type*`。
         *
         * 返回的指针指向内部缓冲区，在下一次调用 `get_buf` 或 `reset` 之前有效。
         * @endif
         *
         * @lang{EN}
         * Retrieve data from the buffer, reading from the kernel if needed.
         *
         * The template parameter `Saturate` controls behavior when insufficient
         * data is available:
         * - `Saturate=false` (default): Best-effort; returns however much data is
         *   available, which may be less than `to_max`.
         *   Return type: `std::pair<const char_type*, size_t>` where `second` is
         *   the actual number of elements returned.
         * - `Saturate=true`: Saturating mode; guarantees exactly `to_max` characters
         *   are returned; throws `cvt_error` if end-of-stream is reached before
         *   `to_max` characters are available.
         *   Return type: `const char_type*`.
         *
         * The returned pointer refers to the internal buffer and is valid until the
         * next call to `get_buf` or `reset`.
         * @endif
         *
         * @tparam Saturate
         * @lang{ZH}
         * `false`（默认）时返回实际可用数据；`true` 时要求恰好返回 `to_max` 个字符，
         * 不足则抛异常。
         * @endif
         * @lang{EN}
         * When `false` (default), returns available data; when `true`, requires
         * exactly `to_max` characters and throws on short read.
         * @endif
         *
         * @param to_max
         * @lang{ZH} 期望获取的字符数量，不得为零，且不得超过缓冲区容量。 @endif
         * @lang{EN} Number of characters to retrieve; must not be zero and must not
         * exceed the buffer capacity. @endif
         *
         * @return
         * @lang{ZH}
         * `Saturate=false` 时返回 `std::pair<const char_type*, size_t>`（指针与实际数量）；
         * `Saturate=true` 时返回 `const char_type*`（恰好指向 `to_max` 个字符）。
         * @endif
         * @lang{EN}
         * When `Saturate=false`: `std::pair<const char_type*, size_t>` (pointer and actual count).
         * When `Saturate=true`: `const char_type*` pointing to exactly `to_max` characters.
         * @endif
         *
         * @throws cvt_error
         * @lang{ZH}
         * 若 `to_max` 为零；若 `to_max` 超过缓冲区容量；或在 `Saturate=true` 时
         * 在读取足够数据之前遭遇流末尾。
         * @endif
         * @lang{EN}
         * If `to_max` is zero; if `to_max` exceeds the buffer capacity; or, when
         * `Saturate=true`, if end-of-stream is reached before `to_max` characters
         * are available.
         * @endif
         */
        template <bool Saturate = false>
        auto get_buf(std::size_t to_max)
        {
            if (to_max == 0)
                throw cvt_error("cvt_reader::get_buf fail, read size cannot be zero");
            if (to_max > m_buffer.size())
                throw cvt_error("cvt_reader::get_buf fail, read size too large");

            const auto rollback_size = m_end_pos - m_cur_pos;
            if (to_max <= rollback_size)
            {
                std::pair<const char_type*, std::size_t> res{m_buffer.data() + m_cur_pos, to_max};
                m_cur_pos += to_max;
                if constexpr (!Saturate)
                    return res;
                else
                    return res.first;
            }

            if (to_max > m_buffer.size() - m_cur_pos)
            {
                std::copy(m_buffer.data() + m_cur_pos, m_buffer.data() + m_end_pos, m_buffer.data());
                m_cur_pos = 0;
                m_end_pos = rollback_size;
            }
            const std::size_t aim_size = to_max - rollback_size;
            auto read_size = m_kernel.get(m_buffer.data() + m_end_pos, aim_size);
            m_end_pos += read_size;

            if constexpr (Saturate)
            {
                while (read_size < aim_size)
                {
                    const std::size_t new_aim_size = aim_size - read_size;
                    const auto new_read_size = m_kernel.get(m_buffer.data() + m_end_pos, new_aim_size);
                    if (new_read_size == 0)
                        throw cvt_error("get_buf<Saturate> fail: meet eos");
                    m_end_pos += new_read_size;
                    read_size += new_read_size;
                }
            }

            if constexpr (!Saturate)
            {
                std::pair<const char_type*, std::size_t> res{m_buffer.data() + m_cur_pos, rollback_size + read_size};
                m_cur_pos = m_end_pos;
                return res;
            }
            else
            {
                const char_type* res = m_buffer.data() + m_cur_pos;
                m_cur_pos = m_end_pos;
                return res;
            }
        }

        /**
         * @lang{ZH}
         * 回退已消耗的字符，将当前读取位置向前移动 `len` 个元素。
         *
         * 用于支持"试探性读取后回退"模式：调用方先通过 `get_buf` 读取数据，
         * 若不满足条件则调用 `rollback` 撤销消耗，使同一段数据可被再次读取。
         * @endif
         *
         * @lang{EN}
         * Roll back consumed characters by advancing the current read position
         * backwards by `len` elements.
         *
         * Supports the speculative-read-then-rollback pattern: the caller reads
         * data via `get_buf`, and if the data does not satisfy a condition, calls
         * `rollback` to undo the consumption so the same data can be read again.
         * @endif
         *
         * @param len
         * @lang{ZH} 要回退的元素数量，不得为零，且不得超过已消耗的字节数。 @endif
         * @lang{EN} Number of elements to roll back; must not be zero and must not
         * exceed the number of already-consumed elements. @endif
         *
         * @throws cvt_error
         * @lang{ZH} 若 `len` 为零，或 `len` 超过已消耗的元素数量。 @endif
         * @lang{EN} If `len` is zero, or if `len` exceeds the number of consumed elements. @endif
         */
        void rollback(std::size_t len)
        {
            if (len == 0)
                throw cvt_error("cvt_reader::rollback fail, length cannot be zero");
            if (len > m_cur_pos)
                throw cvt_error("cvt_reader::rollback fail, rollback length too large");
            m_cur_pos -= len;
        }

    private:
        /** @lang{ZH} 对底层转换核心的引用，用于在缓冲区耗尽时补充数据。 @endif
         *  @lang{EN} Reference to the underlying kernel, used to refill the buffer when exhausted. @endif */
        KernelType& m_kernel;

        /** @lang{ZH} 对外部缓冲区的引用，暂存从 kernel 读取的数据。 @endif
         *  @lang{EN} Reference to the external buffer that stages data read from the kernel. @endif */
        std::vector<char_type>& m_buffer;

        /** @lang{ZH} 下一次消费数据的起始位置（当前读取游标）。 @endif
         *  @lang{EN} Start position of the next data to be consumed (current read cursor). @endif */
        std::size_t& m_cur_pos;

        /** @lang{ZH} 缓冲区中有效数据的末尾位置（独占上界）。 @endif
         *  @lang{EN} End position of valid data in the buffer (exclusive upper bound). @endif */
        std::size_t& m_end_pos;
    };

    /**
     * @lang{ZH}
     * 带缓冲的写入辅助类。
     *
     * 封装对底层 kernel 的缓冲写入操作。数据首先积累在内部缓冲区中，仅在缓冲区
     * 空间不足或显式调用 `commit()` 时才批量写入 kernel，从而减少对 kernel 的
     * 调用次数。
     *
     * 已填充但尚未刷出到 kernel 的数据长度保存在外部（`abs_cvt` 里），本类不存状态。
     *
     * 该类不可复制也不可移动，设计用于在转换过程中作为短生命周期的辅助对象使用。
     * @endif
     *
     * @lang{EN}
     * Buffered write helper class.
     *
     * Wraps buffered write operations against an underlying kernel. Data is first
     * accumulated in an internal buffer and flushed to the kernel in bulk only when
     * the buffer is full or `commit()` is called explicitly, reducing the number of
     * kernel write calls.
     *
     * The amount of data placed in the buffer but not yet flushed to the kernel is kept
     * outside, in `abs_cvt`; this class holds no state.
     *
     * The class is neither copyable nor movable and is designed as a short-lived
     * helper object used during conversion.
     * @endif
     *
     * @tparam KernelType
     * @lang{ZH}
     * 底层 IO 转换核心类型，须满足 `io_converter` concept。
     * @endif
     * @lang{EN}
     * The underlying IO converter kernel type, which must satisfy the `io_converter` concept.
     * @endif
     */
    template <io_converter KernelType>
    class cvt_writer
    {
        using char_type = typename KernelType::internal_type;
    public:
        /**
         * @lang{ZH}
         * 构造函数。
         *
         * `cvt_writer` 不拥有 kernel、buffer 和 `end_pos` 的所有权，调用方须保证三者在
         * `cvt_writer` 生命周期内有效。它自己不存状态，同一组引用构造出的 `cvt_writer` 都等价。
         * @endif
         *
         * @lang{EN}
         * Constructor.
         *
         * `cvt_writer` does not own the kernel, the buffer or `end_pos`; the caller must
         * ensure all three remain valid for the lifetime of this object. It holds no state of
         * its own, so every `cvt_writer` built on the same references is equivalent.
         * @endif
         *
         * @param kernel
         * @lang{ZH} 对底层转换核心的引用。 @endif
         * @lang{EN} Reference to the underlying conversion kernel. @endif
         *
         * @param buffer
         * @lang{ZH} 对外部提供的缓冲区的引用，用于暂存待写入 kernel 的数据。 @endif
         * @lang{EN} Reference to an externally provided buffer used to stage data before writing to the kernel. @endif
         *
         * @param end_pos
         * @lang{ZH} 对暂存长度的引用：`buffer` 的 `[0, end_pos)` 是已填充、尚未写入 kernel 的数据。 @endif
         * @lang{EN} Reference to the staged length: `[0, end_pos)` of `buffer` is filled but not yet written to the kernel. @endif
         */
        explicit cvt_writer(KernelType& kernel, std::vector<char_type>& buffer, std::size_t& end_pos)
            : m_kernel(kernel)
            , m_buffer(buffer)
            , m_end_pos(end_pos) {}

        cvt_writer(const cvt_writer&) = delete;
        cvt_writer& operator=(const cvt_writer&) = delete;
        cvt_writer(cvt_writer&&) = delete;
        cvt_writer& operator=(cvt_writer&&) = delete;
        ~cvt_writer() = default;

        /**
         * @lang{ZH}
         * 保证缓冲区至少能容纳 `buf_size` 个元素，已暂存的数据不受影响。
         * @endif
         *
         * @lang{EN}
         * Ensures the buffer holds at least `buf_size` elements; data already staged stays.
         * @endif
         *
         * @param buf_size
         * @lang{ZH} 缓冲区至少应有的元素个数。 @endif
         * @lang{EN} The least number of elements the buffer must hold. @endif
         */
        void reset(std::size_t buf_size)
        {
            // insert rather than resize: see cvt_reader::reset (GCC PR 128679).
            if (m_buffer.size() < buf_size)
                m_buffer.insert(m_buffer.end(), buf_size - m_buffer.size(), char_type{});
        }

        /**
         * @lang{ZH}
         * 申请写入槽，返回指向缓冲区中可写入位置的指针。
         *
         * 若缓冲区剩余空间不足以容纳 `len` 个元素，则先将已积累的数据刷出到
         * kernel，再返回缓冲区起始位置的指针。调用方应将恰好 `len` 个元素写入
         * 返回的指针位置；写入完成后无需额外操作，下一次 `put_buf` 调用或
         * `commit` 会正确处理这些数据。
         * @endif
         *
         * @lang{EN}
         * Allocate a write slot and return a pointer to the writable position in
         * the buffer.
         *
         * If the remaining buffer space is insufficient to hold `len` elements, the
         * accumulated data is first flushed to the kernel before the pointer is
         * returned. The caller must write exactly `len` elements to the returned
         * pointer; no further action is required after writing — the data will be
         * handled correctly by the next `put_buf` call or by `commit`.
         * @endif
         *
         * @param len
         * @lang{ZH} 期望写入的元素数量，不得为零，且不得超过缓冲区容量。 @endif
         * @lang{EN} Number of elements to write; must not be zero and must not
         * exceed the buffer capacity. @endif
         *
         * @return
         * @lang{ZH} 指向缓冲区中可安全写入 `len` 个元素的起始位置的指针。 @endif
         * @lang{EN} Pointer to the start of a region in the buffer safe to write `len` elements into. @endif
         *
         * @throws cvt_error
         * @lang{ZH} 若 `len` 为零，或 `len` 超过缓冲区容量。 @endif
         * @lang{EN} If `len` is zero, or if `len` exceeds the buffer capacity. @endif
         */
        char_type* put_buf(std::size_t len)
        {
            if (len == 0)
                throw cvt_error("cvt_writer::put_buf fail, write size cannot be zero");
            if (len > m_buffer.size())
                throw cvt_error("cvt_writer::put_buf fail, write size too large");

            if (m_buffer.size() - m_end_pos < len)
                commit();

            auto res = m_buffer.data() + m_end_pos;
            m_end_pos += len;
            return res;
        }

        /**
         * @lang{ZH}
         * 回退已写入缓冲区但尚未 commit 的数据。
         *
         * 将暂存长度向前缩减 `len` 个元素，使这部分槽位可被重新使用。
         * 仅用于回退尚未刷出到 kernel 的数据；已刷出的数据无法回退。
         * @endif
         *
         * @lang{EN}
         * Roll back data that has been written into the buffer but not yet committed.
         *
         * Reduces the staged length by `len` elements, freeing those slots for reuse.
         * Only data that has not yet been flushed to the kernel can be rolled back;
         * data already flushed cannot be undone.
         * @endif
         *
         * @param len
         * @lang{ZH} 要回退的元素数量，不得为零，且不得超过暂存长度。 @endif
         * @lang{EN} Number of elements to roll back; must not be zero and must not
         * exceed the staged length. @endif
         *
         * @throws cvt_error
         * @lang{ZH} 若 `len` 为零，或 `len` 超过暂存长度。 @endif
         * @lang{EN} If `len` is zero, or if `len` exceeds the staged length. @endif
         */
        void rollback(std::size_t len)
        {
            if (len == 0)
                throw cvt_error("cvt_writer::rollback fail, length cannot be zero");
            if (len > m_end_pos)
                throw cvt_error("cvt_writer::rollback fail, rollback length too large");
            m_end_pos -= len;
        }

        /**
         * @lang{ZH}
         * 将缓冲区中所有尚未刷出的数据强制写入 kernel。
         *
         * 无论 kernel 写入成败，暂存长度都归零：失败时这批数据已不知写出了多少，留着重试
         * 只会写重。若缓冲区为空，则不执行任何 kernel 写操作。
         * @endif
         *
         * @lang{EN}
         * Flush all buffered data that has not yet been written to the kernel.
         *
         * The staged length goes to zero whether or not the kernel write succeeds: after a
         * failure there is no telling how much of it went out, and keeping it for a retry would
         * only write it twice. If the buffer is empty no kernel write is performed.
         * @endif
         */
        void commit()
        {
            if (m_end_pos != 0)
                m_kernel.put(m_buffer.data(), std::exchange(m_end_pos, 0));
        }

    private:
        /** @lang{ZH} 对底层转换核心的引用，用于在缓冲区满时将数据刷出。 @endif
         *  @lang{EN} Reference to the underlying kernel, used to flush data when the buffer is full. @endif */
        KernelType& m_kernel;

        /** @lang{ZH} 对外部缓冲区的引用，暂存待写入 kernel 的数据。 @endif
         *  @lang{EN} Reference to the external buffer that stages data to be written to the kernel. @endif */
        std::vector<char_type>& m_buffer;

        /** @lang{ZH} 对暂存长度的引用：缓冲区中已填充但尚未刷出到 kernel 的元素数量。 @endif
         *  @lang{EN} Reference to the staged length: the number of elements placed in the buffer but not yet flushed to the kernel. @endif */
        std::size_t& m_end_pos;
    };

    template <typename TWriter>
    class put_buf_guard
    {
    public:
        put_buf_guard(TWriter& writer, std::size_t len)
            : m_writer(writer)
            , m_len(len) {}

        put_buf_guard(const put_buf_guard&) = delete;
        put_buf_guard& operator=(const put_buf_guard&) = delete;
        put_buf_guard(put_buf_guard&&) = delete;
        put_buf_guard& operator=(put_buf_guard&&) = delete;

        ~put_buf_guard()
        {
            if (m_len == 0) return;
            try
            {
                m_writer.rollback(m_len);
            }
            catch (...) {} // NOLINT(bugprone-empty-catch)
        }

        void used(std::size_t len)
        {
            if (len > m_len)
                throw cvt_error("put_buf_guard::used fail: length exceeds reserved slot");
            m_len -= len;
        }

    private:
        TWriter& m_writer;
        std::size_t m_len;
    };

    /**
     * @lang{ZH}
     * 基于显式对象形参（deducing this）的抽象转换器基类。
     *
     * `abs_cvt` 为所有具体转换器提供公共骨架，负责：
     * - **BOS（Beginning-Of-Stream）处理**：在 `bos()` 调用后、`main_cont_beg()`
     *   调用前的阶段，`get`/`put` 直接以原始字节方式传递数据（不经过派生类的
     *   `get_main`/`put_main`），用于读写文件头、魔数等流起始特殊数据。
     *   BOS 阶段写入时，若输入数据字节数不是 `sizeof(external_type)` 的整数倍，
     *   末尾不足部分将以零填充。
     * - **设备管理**：通过 `device()`、`detach()`、`attach()` 管理底层设备。
     * - **行为与状态**：通过 `adjust()` 和 `retrieve()` 配置和查询转换参数。
     * - **可选能力**：通过模板参数和 `requires` 子句按需暴露 flush、定位
     *   (`tell`/`seek`/`rseek`) 和 IO 方向切换能力。
     *
     * 派生类须实现 `get_main(internal_type*, size_t)`
     * 和/或 `put_main(const internal_type*, size_t)`
     * 来处理主内容阶段的实际转换逻辑，经 `kernel_reader()` / `kernel_writer()` 读写下层。
     *
     * @note 调用顺序：成员函数必须按以下顺序调用：
     *       1. **bos()**：必须首先调用，以建立初始 IO 状态。
     *       2. **BOS 阶段**：可多次调用 `get()` 或多次调用 `put()`，但不可混合调用。
     *          此阶段用于读写流起始数据（如文件头、魔数）。
     *       3. **main_cont_beg()**：标记 BOS 阶段结束，进入主内容阶段。
     *       4. **主内容阶段**：可调用所有其他成员函数（`get`、`put`、`flush`、
     *          `tell`、`seek`、`rseek`、`switch_to_get`、`switch_to_put` 等）。
     *       违反此调用顺序将导致未定义行为。
     *
     * @note 派生类生命周期方法的执行顺序：派生类重写 `bos()`、`main_cont_beg()`、
     *       `attach()`、`detach()`、`close_stream()` 等生命周期方法时，必须按
     *       下列规则编排"修改本层成员"与"调用 `BT::xxx()`"的先后顺序，以保证
     *       异常安全与层间状态一致：
     *       - **起始/初始化操作**（`bos`、`main_cont_beg`）：**先调用 `BT::xxx()`，
     *         再修改本层成员**。语义类比 C++ 构造函数的"基类先于派生类构造"：
     *         若下层抛出异常，本层状态保持不变（强异常安全）；若下层成功，
     *         下层已就绪可供本层读取（例如读取 `BT::m_io_status` 决定本层行为）。
     *       - **结束/清理操作**（`detach`、`close_stream`、用于终结的 `flush`）：
     *         **先冲刷/清理本层状态，再调用 `BT::xxx()`**。语义类比 C++ 析构函数
     *         的"派生类先于基类析构"：本层须在下层关闭前把待写数据冲入下层，
     *         否则冲入将无处可去。
     * @endif
     *
     * @lang{EN}
     * Abstract converter base class built on explicit object parameters (deducing this).
     *
     * `abs_cvt` provides a common skeleton for all concrete converters and is
     * responsible for:
     * - **BOS (Beginning-Of-Stream) handling**: Between the `bos()` call and the
     *   `main_cont_beg()` call, `get`/`put` pass data through as raw bytes without
     *   invoking the derived class's `get_main`/`put_main`. This allows reading and
     *   writing stream-leading data such as file headers and magic numbers. During
     *   BOS writes, if the input byte count is not a multiple of
     *   `sizeof(external_type)`, the final partial unit is zero-padded.
     * - **Device management**: Manages the underlying device via `device()`,
     *   `detach()`, and `attach()`.
     * - **Behavior and status**: Configures and queries conversion parameters via
     *   `adjust()` and `retrieve()`.
     * - **Optional capabilities**: Exposes flush, positioning (`tell`/`seek`/`rseek`),
     *   and IO-direction switching on demand through template parameters and
     *   `requires` clauses.
     *
     * Derived classes must implement `get_main(internal_type*, size_t)` and/or
     * `put_main(const internal_type*, size_t)` to handle the actual conversion logic in the
     * main-content phase, reaching the layer below through `kernel_reader()` / `kernel_writer()`.
     *
     * @note Calling sequence: Member functions must be called in the following order:
     *       1. **bos()**: Must be called first to establish the initial IO status.
     *       2. **BOS phase**: May call `get()` multiple times or `put()` multiple times,
     *          but must not mix get and put calls. This phase is for reading/writing
     *          stream-leading data (e.g., file headers, magic numbers).
     *       3. **main_cont_beg()**: Marks the end of the BOS phase and enters the
     *          main-content phase.
     *       4. **Main-content phase**: All other member functions may be called
     *          (`get`, `put`, `flush`, `tell`, `seek`, `rseek`, `switch_to_get`,
     *          `switch_to_put`, etc.).
     *       Violating this calling sequence results in undefined behavior.
     *
     * @note Ordering rule for derived lifecycle methods: When a derived class
     *       overrides `bos()`, `main_cont_beg()`, `attach()`, `detach()`,
     *       `close_stream()`, or similar lifecycle methods, the order of
     *       "mutate this layer's members" vs. "call `BT::xxx()`" must follow
     *       the rule below to guarantee exception safety and inter-layer
     *       state consistency:
     *       - **Begin / init operations** (`bos`, `main_cont_beg`): **call
     *         `BT::xxx()` first, then mutate this layer's members**. This
     *         mirrors C++ constructor semantics ("base before derived"): if
     *         the lower layer throws, this layer's state is unchanged (strong
     *         exception guarantee); if it succeeds, the lower layer is ready
     *         and this layer may inspect its state (e.g., read
     *         `BT::m_io_status`) to decide what to do.
     *       - **End / teardown operations** (`detach`, `close_stream`,
     *         finalizing `flush`): **mutate/flush this layer first, then call
     *         `BT::xxx()`**. This mirrors C++ destructor semantics ("derived
     *         before base"): this layer must drain pending data into the
     *         lower layer before the lower layer is torn down — otherwise the
     *         drained data has nowhere to go.
     * @endif
     *
     * @par 可选钩子 / Optional Hooks
     * @lang{ZH}
     * 派生类可实现以下零个或多个私有钩子函数。`abs_cvt` 的成员函数以显式对象形参
     * `self` 接收调用对象，通过 `if constexpr (requires { self.xxx_impl(); })` 在编译期
     * 检测各钩子是否存在，并在对应的生命周期节点调用。钩子按 `self` 的静态类型（即调用点
     * 所用的类型）查找：经由中间层（如 `code_cvt`）继承的类，中间层的钩子同样可达；
     * 下层若定义同名钩子，会遮蔽中间层的那个，须自行调用 `BT::xxx_impl()` 链接上去。
     * 所有钩子须声明为 `private`，并向 `abs_cvt` 的那个特化授予 friend：直接派生类
     * 写 `friend BT` 即可；经由中间层继承的类若有自己的钩子，须 friend 的是 `abs_cvt`
     * 特化而不是它自己的 `BT`。
     *
     * - **`get_main(internal_type*, size_t) noexcept -> std::pair<size_t, std::exception_ptr>`**
     *   由 `abs_cvt::get` 在主内容阶段调用，执行解码逻辑，经 `kernel_reader()` 读下层。
     *   `first` 为已写入目标缓冲区、确定交付的 `internal_type` 元素个数；`second` 为本次遇到的错误
     *   （无错误为 `nullptr`）。**必须声明为 `noexcept`、返回类型必须恰为该 `pair`**（由 `abs_cvt`
     *   内的 `static_assert` 强制）：函数体用顶层 `try` 包住，`catch` 里返回已交付的个数与
     *   `std::current_exception()`，因此计数变量要放在 `try` 之外、并在每次可能抛出的调用之前保持准确。
     *   `first` 为 0 时 `abs_cvt::get` 当场抛出 `second`；不为 0 时先返回这些字符，下一次 `get`
     *   再抛出——这样 `iochannel::getn` 在异常路径上报出的已读数量才准确。
     *   已交出字符之后遇到**由数据本身引起**的错误（无效序列、截断等），应当不消费引起错误的
     *   输入、也不经 `second` 报告，让下一次 `get` 重新碰到它：重定位会丢弃待报的错误，
     *   只有这样丢弃才对上层透明。`second` 只用来带回下层抛出、重读未必复现的异常。
     *
     * - **`put_main(const internal_type*, size_t)`**
     *   由 `abs_cvt::put` 在主内容阶段调用，执行编码逻辑，经 `kernel_writer()` 写下层。
     *   不需要调用 `cvt_writer::commit()`：`abs_cvt::put` 在成功路径上统一提交。在 `put` 之外
     *   写下层（`bos_impl()`、`flush_impl()`、关闭流时）经 `kernel_writer()`，要自己 `commit()`。
     *   允许抛出异常；调用方会设置污染标志并传播。
     *
     * - **`flush_impl()`**
     *   由 `abs_cvt::flush` 在调用 `m_kernel.flush()` 之前调用，执行派生层特有的冲刷逻辑
     *   （例如 zlib sync flush）。允许抛出异常；调用方会设置污染标志并传播。
     *
     * - **`detach_impl() noexcept -> std::exception_ptr`**
     *   由 `abs_cvt::detach` 在调用 `m_kernel.detach()` 之前、以及 `abs_cvt::attach`
     *   在安装新设备之前调用，执行派生层清理（如关闭旧流、重置内部状态）。
     *   **必须声明为 `noexcept`**（由 `abs_cvt` 内的 `static_assert` 强制）。
     *   捕获到的异常须以 `std::exception_ptr` 形式返回；调用方按 first-failure-wins
     *   与 kernel 层异常合并后统一透传。无异常时返回 `nullptr`。
     *   **本钩子还会在 `bos()` 与 `main_cont_beg()` 的失败路径上被调用**，且在
     *   `m_io_status` 被复位为 `neutral` **之前**——`bos_impl()` 里按方向分配的资源，
     *   释放时同样要知道方向，复位之后就分不出来了。那两处的返回值被丢弃（调用点正在传播
     *   一个更靠近病因的异常）。因此本钩子**必须幂等**：正常生命周期里它本来就会被调两次
     *   （`detach()` 一次、析构再一次），启动失败时再多一次。
     *
     * - **`attach_impl()`**
     *   由 `abs_cvt::attach` 在新设备安装并重置状态字段之后调用，执行派生层的
     *   初始化（如验证配置、重置加密上下文）。允许抛出异常；调用方会设置污染
     *   标志并传播。`detach_impl()` 捕获到的旧流错误会在 `attach_impl()` 成功
     *   返回后再抛出。
     *
     * - **`bos_impl()`**
     *   由 `abs_cvt::bos` 在 kernel `bos()` 返回后调用。此时 `m_io_status` 已被更新为
     *   kernel 确定的初始方向，派生类可直接读取。可用于依赖初始 IO 方向的派生层初始化
     *   （如按输入/输出方向选择不同的处理路径）。允许抛出异常；调用方会**先调用
     *   `detach_impl()`**、再将 `m_io_status` 重置为 `neutral` 并设置污染标志后透传。
     *   因此在这里按方向分配的资源不必自己保证异常安全到底——只要 `detach_impl()`
     *   释放得了它。
     *
     * - **`main_cont_beg_impl()`**
     *   由 `abs_cvt::main_cont_beg` 在 kernel `main_cont_beg()` 返回后调用，执行派生层
     *   从 BOS 阶段切换到主内容阶段时所需的初始化（如重置编码状态机、清零计数器）。
     *   允许抛出异常；调用方会**先调用 `detach_impl()`**、再将 `m_io_status` 重置为
     *   `neutral` 并设置污染标志后透传。**注意这一步失败时 `bos_impl()` 分配的资源仍然活着**
     *   ——那正是它必须在复位之前被释放的原因。
     *
     * - **`adjust_impl(const cvt_behavior&)`**
     *   由 `abs_cvt::adjust` 在调用 `m_kernel.adjust()` 之前调用，执行派生层特有的
     *   行为配置逻辑（如解析自定义 `cvt_behavior` 子类并更新内部状态）。
     *   允许抛出异常；调用方直接透传，不设置污染标志。
     *
     * - **`retrieve_impl(cvt_status&)`**
     *   由 `abs_cvt::retrieve` 在调用 `m_kernel.retrieve()` 之前调用，用于将派生层
     *   特有的状态信息写入 `s`。允许抛出异常；调用方直接透传，不设置污染标志。
     *
     * - **`switch_to_get_impl()`**
     *   由 `abs_cvt::switch_to_get` 在调用 `m_kernel.switch_to_get()` 及更新
     *   `m_io_status` 之前调用，用于执行派生层的前置条件检查或状态调整。此时切换
     *   尚未发生，`m_io_status` 仍为切换前的值。允许抛出异常；调用方直接透传，
     *   不设置污染标志（状态未变，一致性可保证）。
     *
     * - **`switch_to_put_impl()`**
     *   由 `abs_cvt::switch_to_put` 在调用 `m_kernel.switch_to_put()` 及更新
     *   `m_io_status` 之前调用，用于执行派生层的前置条件检查或状态调整。此时切换
     *   尚未发生，`m_io_status` 仍为切换前的值。允许抛出异常；调用方直接透传，
     *   不设置污染标志（状态未变，一致性可保证）。
     *
     * - **`is_eof_impl() -> bool`**
     *   由 `abs_cvt::is_eof` 调用（仅当 `KernelType` 支持 get），取代默认的 `kernel_is_eof()`；
     *   `abs_cvt` 自己有待报的 get 错误时直接返回 false，不调用它。派生层若还收着要交出的东西
     *   （如待报的错误），应实现它。返回类型须为 `bool`，否则不会被识别。
     * @endif
     *
     * @lang{EN}
     * Derived classes may implement zero or more of the following private hooks.
     * `abs_cvt`'s member functions receive the calling object as the explicit object
     * parameter `self`, detect each hook at compile time via
     * `if constexpr (requires { self.xxx_impl(); })`, and invoke it at the documented
     * lifecycle point. Hooks are looked up on the static type of `self` -- the type the
     * call is made through -- so for a class that inherits through an intermediate layer
     * (e.g. `code_cvt`), the intermediate layer's hooks are reachable too; a same-named
     * hook in the lower class hides the intermediate one and must chain to
     * `BT::xxx_impl()` itself. All hooks must be declared `private` and the `abs_cvt`
     * specialization must be befriended: a direct derived class writes `friend BT`; a class
     * inheriting through an intermediate layer that has hooks of its own must befriend the
     * `abs_cvt` specialization, not its own `BT`.
     *
     * - **`get_main(internal_type*, size_t) noexcept -> std::pair<size_t, std::exception_ptr>`**
     *   Called by `abs_cvt::get` during the main-content phase to perform decoding, reading the
     *   layer below through `kernel_reader()`.
     *   `first` is the number of `internal_type` elements written to the destination and
     *   delivered for good; `second` is the error this call hit (`nullptr` if none). **It must be
     *   declared `noexcept` and return exactly that `pair`** (enforced by a `static_assert` in
     *   `abs_cvt`): the body sits in one top-level `try` whose `catch` returns the count delivered
     *   so far with `std::current_exception()`, so the counter lives outside the `try` and is kept
     *   exact before every call that may throw. With `first` at 0 `abs_cvt::get` throws `second`
     *   at once; otherwise it returns those characters and the next `get` throws it -- which is
     *   what keeps the count `iochannel::getn` reports on the exception path exact.
     *   An error **caused by the data itself** (an invalid or cut-off sequence, say) met after
     *   characters were delivered should leave the input that caused it unconsumed and go
     *   unreported in `second`, so the next `get` runs into it again: a reposition drops a
     *   pending error, and only then is dropping it invisible to the layers above. `second`
     *   is for exceptions from the layer below, which reading again need not reproduce.
     *
     * - **`put_main(const internal_type*, size_t)`**
     *   Called by `abs_cvt::put` during the main-content phase to perform encoding, writing the
     *   layer below through `kernel_writer()`.
     *   Need not call `cvt_writer::commit()`: `abs_cvt::put` commits on the success
     *   path. Writing the layer below outside `put` (in `bos_impl()`, `flush_impl()`, or
     *   when closing the stream) goes through `kernel_writer()` and has to `commit()`
     *   itself. May throw; the caller sets the taint flag and rethrows.
     *
     * - **`flush_impl()`**
     *   Called by `abs_cvt::flush` before `m_kernel.flush()`, to perform any
     *   derived-layer flushing (e.g., a zlib sync flush).
     *   May throw; the caller sets the taint flag and rethrows.
     *
     * - **`detach_impl() noexcept -> std::exception_ptr`**
     *   Called by `abs_cvt::detach` before `m_kernel.detach()`, and by
     *   `abs_cvt::attach` before installing the new device, to perform
     *   derived-layer cleanup (e.g., closing the old stream, resetting internal
     *   state). **Must be declared `noexcept`** (enforced by a `static_assert`
     *   inside `abs_cvt`). Any captured exception must be returned as a
     *   `std::exception_ptr`; the caller merges it with the kernel-layer exception
     *   under first-failure-wins and forwards the combined result. Return `nullptr`
     *   if none.
     *   **This hook is also called on the failure paths of `bos()` and `main_cont_beg()`**,
     *   and there it runs **before** `m_io_status` is reset to `neutral`: a resource
     *   `bos_impl()` allocated per direction needs that direction to be released, and after the
     *   reset it can no longer be told. The return value is discarded at those two sites (the
     *   caller is already propagating an exception closer to the cause). The hook must therefore
     *   be **idempotent** -- normal life already calls it twice (once from `detach()`, once from
     *   the destructor), and a failed start-up adds one more.
     *
     * - **`attach_impl()`**
     *   Called by `abs_cvt::attach` after the new device has been installed and
     *   the state fields reset, to perform derived-layer initialization (e.g.,
     *   validating configuration, resetting a cipher context). May throw; the
     *   caller sets the taint flag and rethrows. Any error captured by
     *   `detach_impl()` for the old stream is rethrown only after `attach_impl()`
     *   returns successfully.
     *
     * - **`bos_impl()`**
     *   Called by `abs_cvt::bos` after the kernel's `bos()` returns. At the point
     *   of invocation `m_io_status` has already been updated to the initial direction
     *   determined by the kernel, so the hook can read it directly. Use it for
     *   derived-layer initialization that depends on the initial IO direction (e.g.,
     *   selecting a decoder vs. encoder path). May throw; the caller **calls
     *   `detach_impl()` first**, then resets `m_io_status` to `neutral` and sets the taint flag
     *   before rethrowing. A resource allocated here per direction therefore does not have to be
     *   exception-safe on its own, as long as `detach_impl()` can release it.
     *
     * - **`main_cont_beg_impl()`**
     *   Called by `abs_cvt::main_cont_beg` after the kernel's `main_cont_beg()`
     *   returns, to perform derived-layer initialization needed when transitioning
     *   from the BOS phase into the main-content phase (e.g., resetting a codec
     *   state machine, clearing counters). May throw; the caller **calls `detach_impl()`
     *   first**, then resets `m_io_status` to `neutral` and sets the taint flag before
     *   rethrowing. **Note that whatever `bos_impl()` allocated is still alive when this step
     *   fails** -- which is exactly why it has to be released before the reset.
     *
     * - **`adjust_impl(const cvt_behavior&)`**
     *   Called by `abs_cvt::adjust` before `m_kernel.adjust()`, to perform any
     *   derived-layer behavior configuration (e.g., inspecting a custom
     *   `cvt_behavior` subclass and updating internal state). May throw; the caller
     *   propagates the exception directly without setting the taint flag.
     *
     * - **`retrieve_impl(cvt_status&)`**
     *   Called by `abs_cvt::retrieve` before `m_kernel.retrieve()`, to write any
     *   derived-layer status information into `s`. May throw; the caller propagates
     *   the exception directly without setting the taint flag.
     *
     * - **`switch_to_get_impl()`**
     *   Called by `abs_cvt::switch_to_get` before `m_kernel.switch_to_get()` and
     *   before `m_io_status` is updated, to perform any derived-layer precondition
     *   checks or state preparation needed before switching to input mode. At the
     *   point of invocation the switch has not yet occurred and `m_io_status` still
     *   reflects the previous mode. May throw; the caller propagates the exception
     *   directly without setting the taint flag (state is still consistent).
     *
     * - **`switch_to_put_impl()`**
     *   Called by `abs_cvt::switch_to_put` before `m_kernel.switch_to_put()` and
     *   before `m_io_status` is updated, to perform any derived-layer precondition
     *   checks or state preparation needed before switching to output mode. At the
     *   point of invocation the switch has not yet occurred and `m_io_status` still
     *   reflects the previous mode. May throw; the caller propagates the exception
     *   directly without setting the taint flag (state is still consistent).
     *
     * - **`is_eof_impl() -> bool`**
     *   Called by `abs_cvt::is_eof` (only when `KernelType` supports get) in place of the
     *   default `kernel_is_eof()`; not called while `abs_cvt` holds a pending get error of
     *   its own. A derived layer that still holds something to hand out (a pending error,
     *   say) provides it. The hook must return `bool`, or it is not detected.
     *
     * @par Exception Safety / Tainted State
     * Output streaming cannot in general offer the strong exception
     * guarantee: a single `put` may auto-flush several chunks to the kernel
     * before encountering a malformed code unit, and those already-flushed
     * bytes cannot be rolled back — the resulting byte sequence on the
     * underlying device is therefore truncated or otherwise inconsistent.
     * To prevent silent corruption from continued use after such a failure,
     * `abs_cvt` maintains a *tainted* flag (`m_is_tainted`). The contract is:
     *   - `put` wraps its entire body in a catch-all and sets
     *     `m_is_tainted = true` on any exception before rethrowing. It also
     *     calls `assert_not_tainted()` on entry, so a tainted converter
     *     refuses further IO.
     *   - `get` does NOT taint on its own failures: read errors only
     *     advance the kernel cursor and may leave a per-call mbstate
     *     undefined, but the underlying byte stream itself is unchanged
     *     and the caller can reseek to recover. `get` does, however,
     *     honour any pre-existing taint via `assert_not_tainted()`.
     *   - `put_main` need not call `cvt_writer::commit()`; `abs_cvt::put`
     *     commits on the success path. Any exception thrown out of `put_main`
     *     taints the converter, and `abs_cvt::put` drops whatever is still
     *     staged. Output already handed to the kernel stays there: the root_cvt and
     *     mem_device writers write at `put_buf` (their `commit()` is empty),
     *     and the generic writer pushes its staged prefix down when its
     *     buffer fills. A failed `put` can therefore leave a truncated
     *     prefix downstream; the taint flag only stops further use.
     *   - Derived classes MAY call `assert_not_tainted()` at the entry of
     *     positioning, IO-direction switching, or any other operation whose
     *     correctness depends on a known-good kernel state.
     *   - The flag is cleared by `attach` and `detach`, and is propagated
     *     by copy/move ctors and assignments (the source of a move is
     *     reset to a clean, empty state).
     * @endif
     *
     * @tparam KernelType
     * @lang{ZH} 底层 IO 转换核心类型，须满足 `io_converter` concept。 @endif
     * @lang{EN} The underlying IO converter kernel type, which must satisfy the `io_converter` concept. @endif
     *
     * @tparam InternalType
     * @lang{ZH} 派生类对外暴露的字符类型（即 `get`/`put` 接口所使用的元素类型）。 @endif
     * @lang{EN} The character type exposed by the derived class (the element type used by the `get`/`put` interface). @endif
     *
     * @tparam enable_positioning
     * @lang{ZH}
     * 若为 `true`（默认），且 kernel 支持定位，则 `tell()`/`seek()`/`rseek()` 方法可用。
     * @endif
     * @lang{EN}
     * When `true` (default) and the kernel supports positioning, the `tell()`/`seek()`/`rseek()` methods are available.
     * @endif
     *
     * @tparam enable_io_switch
     * @lang{ZH}
     * 若为 `true`（默认），且 kernel 支持 IO 方向切换，则 `switch_to_get()`/`switch_to_put()` 方法可用。
     * @endif
     * @lang{EN}
     * When `true` (default) and the kernel supports IO-direction switching, the `switch_to_get()`/`switch_to_put()` methods are available.
     * @endif
     */
    template <io_converter KernelType,
              typename InternalType,
              bool enable_positioning = true,
              bool enable_io_switch = true>
    class abs_cvt
    {
    public:
        /** @lang{ZH} 底层设备类型，由 KernelType 提供。 @endif
         *  @lang{EN} The underlying device type, provided by KernelType. @endif */
        using device_type = typename KernelType::device_type;

        /** @lang{ZH} 外部字符类型（即 kernel 的内部类型），用于 BOS 阶段的原始字节传递。 @endif
         *  @lang{EN} The external character type (the kernel's internal type), used for raw byte passthrough during the BOS phase. @endif */
        using external_type = typename KernelType::internal_type;

        /** @lang{ZH} 派生类对外暴露的字符类型，即 `get`/`put` 接口的元素类型。 @endif
         *  @lang{EN} The character type exposed by the derived class; the element type of the `get`/`put` interface. @endif */
        using internal_type = InternalType;

    private:
        /** @lang{ZH}
         *  BOS 阶段每次向 kernel 写出的 `external_type` 元素数量。
         *  分块处理可避免为大型流起始数据一次性分配大块内存，提升内存使用效率。
         *  @endif
         *  @lang{EN}
         *  Number of `external_type` elements written to the kernel per chunk during the BOS phase.
         *  Chunked processing avoids allocating a large memory block for large stream-leading data,
         *  improving memory efficiency.
         *  @endif */
        constexpr static std::size_t s_bos_chunk = 16;

    public:
        /**
         * @lang{ZH}
         * 从 kernel 构造转换器，获取 kernel 的所有权。
         * @endif
         *
         * @lang{EN}
         * Construct the converter from a kernel, taking ownership of it.
         * @endif
         *
         * @param kernel
         * @lang{ZH} 底层转换核心，以移动方式转交所有权。 @endif
         * @lang{EN} The underlying conversion kernel; ownership is transferred via move. @endif
         */
        abs_cvt(KernelType kernel)
            : m_kernel(std::move(kernel)) {}

        /**
         * @lang{ZH}
         * 拷贝构造函数。复制 kernel、IO 状态、BOS 完成标志，以及取数区中尚未消费的数据。
         * @endif
         *
         * @lang{EN}
         * Copy constructor. Copies the kernel, IO status, BOS-done flag, and the data
         * still unconsumed in the read area.
         * @endif
         */
        abs_cvt(const abs_cvt& val)
            : m_kernel(val.m_kernel)
            , m_io_status(val.m_io_status)
            , m_is_bos_done(val.m_is_bos_done)
            , m_tmp_io_buffer(val.m_tmp_io_buffer.begin(), val.m_tmp_io_buffer.begin() + val.m_buf_end)
            , m_buf_cur(val.m_buf_cur)
            , m_buf_end(val.m_buf_end)
            , m_is_tainted(val.m_is_tainted)
            , m_get_error(val.m_get_error) {}

        /**
         * @lang{ZH}
         * 移动构造函数。转移 kernel 所有权；源对象的 IO 状态被重置为 `neutral`，
         * BOS 完成标志被重置为 `false`。
         * @endif
         *
         * @lang{EN}
         * Move constructor. Transfers ownership of the kernel; the source object's
         * IO status is reset to `neutral` and its BOS-done flag is reset to `false`.
         * @endif
         */
        abs_cvt(abs_cvt&& val) noexcept
            : m_kernel(std::move(val.m_kernel))
            , m_io_status(val.m_io_status)
            , m_is_bos_done(val.m_is_bos_done)
            , m_tmp_io_buffer(std::move(val.m_tmp_io_buffer))
            , m_buf_cur(val.m_buf_cur)
            , m_buf_end(val.m_buf_end)
            , m_is_tainted(val.m_is_tainted)
            , m_get_error(std::move(val.m_get_error)) // NOLINT(performance-move-const-arg): MSVC's exception_ptr has no move constructor
        {
            val.m_io_status = io_status::neutral;
            val.m_is_bos_done = false;
            val.m_buf_cur = val.m_buf_end = 0;
            val.m_is_tainted = false;
            val.m_get_error = nullptr;
        }

        /**
         * @lang{ZH}
         * 拷贝赋值运算符。复制 kernel、IO 状态和 BOS 完成标志。
         * `cvt_reader`/`cvt_writer` 始终引用 `&m_kernel`，赋值后无需额外处理。
         * @endif
         *
         * @lang{EN}
         * Copy assignment operator. Copies the kernel, IO status, and BOS-done flag.
         * `cvt_reader`/`cvt_writer` always reference `&m_kernel`, so no additional
         * fixup is needed after assignment.
         * @endif
         */
        abs_cvt& operator=(const abs_cvt& val)
        {
            if (this != &val)
            {
                std::vector<external_type> buffer(val.m_tmp_io_buffer.begin(), val.m_tmp_io_buffer.begin() + val.m_buf_end);
                m_kernel = val.m_kernel;
                m_io_status = val.m_io_status;
                m_is_bos_done = val.m_is_bos_done;
                m_tmp_io_buffer = std::move(buffer);
                m_buf_cur = val.m_buf_cur;
                m_buf_end = val.m_buf_end;
                m_is_tainted = val.m_is_tainted;
                m_get_error = val.m_get_error;
                // m_reader and m_writer keep pointing to &m_kernel, no change needed
            }
            return *this;
        }

        /**
         * @lang{ZH}
         * 移动赋值运算符。转移 kernel 所有权；源对象的 IO 状态和 BOS 标志均被重置。
         * @endif
         *
         * @lang{EN}
         * Move assignment operator. Transfers ownership of the kernel; the source
         * object's IO status and BOS-done flag are both reset.
         * @endif
         */
        abs_cvt& operator=(abs_cvt&& val) noexcept
        {
            if (this != &val)
            {
                m_kernel = std::move(val.m_kernel);
                m_io_status = val.m_io_status;
                val.m_io_status = io_status::neutral;
                m_is_bos_done = val.m_is_bos_done;
                val.m_is_bos_done = false;
                m_tmp_io_buffer = std::move(val.m_tmp_io_buffer);
                m_buf_cur = val.m_buf_cur;
                m_buf_end = val.m_buf_end;
                val.m_buf_cur = val.m_buf_end = 0;
                m_is_tainted = val.m_is_tainted;
                val.m_is_tainted = false;
                m_get_error = std::move(val.m_get_error); // NOLINT(performance-move-const-arg): MSVC's exception_ptr has no move assignment
                val.m_get_error = nullptr;
            }
            return *this;
        }

        ~abs_cvt() = default;

    // mandatory methods
    public:
        /**
         * @lang{ZH}
         * 返回对底层设备的引用。
         * @endif
         *
         * @lang{EN}
         * Return a reference to the underlying device.
         * @endif
         *
         * @return
         * @lang{ZH} 对底层设备的左值引用。 @endif
         * @lang{EN} An lvalue reference to the underlying device. @endif
         */
        device_type& device() { return m_kernel.device(); }

        /**
         * @lang{ZH}
         * @brief 转换器是否已被标记为 tainted（见类文档的 tainted 契约）。
         *
         * 为 `true` 时，`put`/`get`/`flush`/`adjust` 等依赖内核状态的操作都会拒绝执行，
         * 直到 `attach()`/`detach()` 清除该标志。派生类可据此在入口处自行恢复，而不是
         * 把拒绝抛给调用方。
         * @return `m_is_tainted` 的当前值。
         * @endif
         *
         * @lang{EN}
         * @brief Whether the converter has been marked tainted (see the taint contract in
         * the class documentation).
         *
         * While `true`, operations that depend on the kernel state -- `put`/`get`/`flush`/
         * `adjust` -- refuse to run until `attach()`/`detach()` clears the flag. A derived
         * class may use this to recover at its entry points instead of passing the refusal
         * on to the caller.
         * @return The current value of `m_is_tainted`.
         * @endif
         */
        [[nodiscard]] bool is_tainted() const noexcept { return m_is_tainted; }

        /**
         * @lang{ZH}
         * 分离并返回底层设备，同时将转换器状态重置为初始状态。
         *
         * 调用后 `m_io_status` 恢复为 `neutral`，`m_is_bos_done` 与 `m_is_tainted`
         * 恢复为 `false`。
         *
         * 本函数为 `noexcept`，清理异常通过返回值的 `exception_ptr` 透传（first-failure-wins）：
         * - 若派生类实现了 `detach_impl() noexcept`，则先调用之；其异常优先于 kernel 的异常。
         *   编译器会通过 `static_assert` 强制要求 `detach_impl()` 必须声明为 `noexcept`。
         * - 随后调用 `m_kernel.detach()` 完成 kernel 层的分离与清理。
         *
         * 设备始终通过返回值的 `first` 无条件交还给调用方。
         * @endif
         *
         * @lang{EN}
         * Detach and return the underlying device, resetting the converter state
         * to its initial state.
         *
         * After the call `m_io_status` is reset to `neutral`, and both `m_is_bos_done`
         * and `m_is_tainted` are reset to `false`.
         *
         * This function is `noexcept`; cleanup exceptions are forwarded via the returned
         * `exception_ptr` (first-failure-wins):
         * - If the derived class implements `detach_impl() noexcept`, it is called first;
         *   its exception (if any) takes priority over the kernel's exception.
         *   A `static_assert` enforces that `detach_impl()` must be declared `noexcept`.
         * - `m_kernel.detach()` is then called to complete kernel-level detachment and cleanup.
         *
         * The device is always handed back unconditionally via `first`.
         * @endif
         *
         * @return
         * @lang{ZH} pair：`first` 为已从 kernel 中分离的底层设备对象（右值），`second` 为清理过程中捕获的首个异常（`nullptr` 表示无异常）。 @endif
         * @lang{EN} A pair: `first` is the device detached from the kernel (rvalue); `second` is the first exception captured during cleanup (`nullptr` if none). @endif
         */
        std::pair<device_type, std::exception_ptr> detach(this auto& self) noexcept
        {
            std::exception_ptr local_err = nullptr;
            if constexpr (requires { self.detach_impl(); })
            {
                static_assert(noexcept(self.detach_impl()),
                              "detach_impl() must be noexcept");
                local_err = self.detach_impl();
            }

            auto [dev, inner_err] = self.m_kernel.detach();
            self.m_buf_cur = self.m_buf_end = 0;
            self.m_io_status = io_status::neutral;
            self.m_is_bos_done = false;
            self.m_is_tainted = false;
            self.m_get_error = nullptr;
            return { std::move(dev), local_err ? local_err : inner_err };
        }

        /**
         * @lang{ZH}
         * 将新设备附加到转换器，并重置转换器状态。执行顺序如下：
         *
         * 1. 若派生类实现了 `detach_impl() noexcept`，先调用之，捕获并暂存其异常
         *    （first-failure-wins）。
         * 2. 调用 `m_kernel.attach()` 安装新设备，并将 `m_io_status`、`m_is_bos_done`、
         *    `m_is_tainted` 重置为初始值。若此步抛出，异常直接传播，`m_is_tainted` 被设置。
         * 3. 若派生类实现了 `attach_impl()`，调用之执行派生层初始化。若此步抛出，
         *    `m_is_tainted` 被设置并传播。
         * 4. 若步骤 1 捕获到异常，在步骤 2–3 均成功后重新抛出。
         *
         * 原设备在 `m_kernel.attach()` 内部静默析构，不会归还调用方。若需要保留
         * 原设备，应先单独调用 `detach()` 取得设备，再调用本函数装入新设备。
         * 若 `dev` 为默认构造值（空设备），则等效于清除当前设备。
         * @endif
         *
         * @lang{EN}
         * Attach a new device to the converter and reset the converter state.
         * The call sequence is:
         *
         * 1. If the derived class implements `detach_impl() noexcept`, call it first
         *    and stash any returned exception (first-failure-wins).
         * 2. Call `m_kernel.attach()` to install the new device and reset
         *    `m_io_status`, `m_is_bos_done`, and `m_is_tainted` to their initial
         *    values. If this step throws, the exception propagates and
         *    `m_is_tainted` is set.
         * 3. If the derived class implements `attach_impl()`, call it to perform
         *    derived-layer initialization. If this step throws, `m_is_tainted` is
         *    set and the exception propagates.
         * 4. If step 1 captured an exception, rethrow it after steps 2–3 succeed.
         *
         * The previously held device is silently destroyed inside `m_kernel.attach()`
         * and is not returned to the caller. Callers who need to preserve the old
         * device must call `detach()` first to retrieve it, then call this function
         * to install the new one. Passing a default-constructed (empty) `dev` is
         * equivalent to clearing the current device.
         * @endif
         *
         * @param dev
         * @lang{ZH} 要附加的新设备（以移动方式转交所有权），默认为空设备。 @endif
         * @lang{EN} The new device to attach (ownership transferred via move); defaults to an empty device. @endif
         */
        void attach(this auto& self, device_type&& dev = device_type{})
        {
            std::exception_ptr local_err = nullptr;
            if constexpr (requires { self.detach_impl(); })
            {
                static_assert(noexcept(self.detach_impl()),
                              "detach_impl() must be noexcept");
                local_err = self.detach_impl();
            }

            try
            {
                self.m_kernel.attach(std::move(dev));
                self.m_buf_cur = self.m_buf_end = 0;
                self.m_io_status = io_status::neutral;
                self.m_is_bos_done = false;
                self.m_is_tainted = false;
                self.m_get_error = nullptr;

                if constexpr (requires { self.attach_impl(); })
                    self.attach_impl();
            }
            catch (...)
            {
                self.m_is_tainted = true;
                throw;
            }

            if (local_err) std::rethrow_exception(local_err);
        }

        /**
         * @lang{ZH}
         * 调整转换器的行为参数。
         *
         * 先调用 `assert_not_tainted()` 检查污染标志；若派生类实现了
         * `adjust_impl(const cvt_behavior&)`，则先调用之执行派生层特有的配置逻辑；
         * 最后将 `b` 转发给底层 kernel。
         * @endif
         *
         * @lang{EN}
         * Adjust the converter's behavior parameters.
         *
         * First calls `assert_not_tainted()`; if the derived class implements
         * `adjust_impl(const cvt_behavior&)`, calls it to perform any derived-layer
         * configuration; then forwards `b` to the underlying kernel.
         * @endif
         *
         * @param b
         * @lang{ZH} 描述期望行为的配置对象。 @endif
         * @lang{EN} A configuration object describing the desired behavior. @endif
         */
        void adjust(this auto& self, const cvt_behavior& b)
        {
            self.assert_not_tainted();
            if constexpr (requires { self.adjust_impl(b); })
                self.adjust_impl(b);
            self.m_kernel.adjust(b);
        }

        /**
         * @lang{ZH}
         * 获取当前转换器的状态信息。
         *
         * 若派生类实现了 `retrieve_impl(cvt_status&)`，则先调用之执行派生层特有的
         * 状态收集逻辑；最后从底层 kernel 读取状态写入 `s`。
         * @endif
         *
         * @lang{EN}
         * Retrieve the current converter status information.
         *
         * If the derived class implements `retrieve_impl(cvt_status&)`, calls it to
         * perform any derived-layer status collection; then reads the kernel's status
         * into `s`.
         * @endif
         *
         * @param s
         * @lang{ZH} 用于接收状态信息的输出对象。 @endif
         * @lang{EN} Output object to receive the status information. @endif
         */
        void retrieve(this const auto& self, cvt_status& s)
        {
            if constexpr (requires { self.retrieve_impl(s); })
                self.retrieve_impl(s);
            self.m_kernel.retrieve(s);
        }

        /**
         * @lang{ZH}
         * 启动流，进入 BOS（Beginning-Of-Stream）阶段。
         *
         * 将 IO 状态设置为 kernel 返回的初始状态。此方法只能在 `m_io_status` 为
         * `neutral` 且尚未调用过 `bos()` 时调用，否则抛出异常。
         * 在调用 `main_cont_beg()` 之前，`get`/`put` 将以原始字节模式直接传递数据。
         *
         * @par 设计说明
         * 初始 IO 方向由底层 kernel 基于流是否包含数据来确定，这是为了保护数据完整性：
         * - **流有内容 → 输入模式**：避免意外覆盖现有数据。例如，覆盖 UTF-8 文件的
         *   头部可能导致整个文件无法正确解析。
         * - **流无内容 → 输出模式**：空流没有可读内容，只能写入。
         *
         * 若需覆盖非空文件，应在打开前先清空（truncate）文件，而非强制进入输出模式。
         * @endif
         *
         * @lang{EN}
         * Start the stream and enter the BOS (Beginning-Of-Stream) phase.
         *
         * Sets the IO status to the initial state returned by the kernel. This
         * method may only be called when `m_io_status` is `neutral` and `bos()` has
         * not been called before; otherwise an exception is thrown. Until
         * `main_cont_beg()` is called, `get`/`put` will pass data through in raw
         * byte mode.
         *
         * @par Design Rationale
         * The initial IO direction is determined by the underlying kernel based on
         * whether the stream contains data. This design protects data integrity:
         * - **Stream has content → input mode**: Prevents accidental overwriting of
         *   existing data. For example, overwriting the header of a UTF-8 file could
         *   corrupt the entire file and make it unparseable.
         * - **Stream is empty → output mode**: An empty stream has nothing to read,
         *   so writing is the only meaningful operation.
         *
         * To overwrite a non-empty file, truncate it before opening rather than
         * forcing output mode.
         * @endif
         *
         * @return
         * @lang{ZH} kernel 报告的初始 `io_status` 值。 @endif
         * @lang{EN} The initial `io_status` value reported by the kernel. @endif
         *
         * @throws cvt_error
         * @lang{ZH} 若当前 IO 状态不为 `neutral`，或 `bos()` 已被调用过。 @endif
         * @lang{EN} If the current IO status is not `neutral`, or if `bos()` has already been called. @endif
         */
        io_status bos(this auto& self)
        {
            self.assert_not_tainted();

            try
            {
                if (self.m_io_status != io_status::neutral)
                    throw cvt_error("abs_cvt::bos fail: cannot call bos with un-neutral status");
                if (self.m_is_bos_done)
                    throw cvt_error("abs_cvt::bos fail: cannot call bos multiple times");

                self.m_io_status = self.m_kernel.bos();

                if constexpr (requires { self.bos_impl(); })
                    self.bos_impl();
                return self.m_io_status;
            }
            catch (...)
            {
                self.release_derived_state();
                self.m_io_status = io_status::neutral;
                self.m_is_tainted = true;
                throw;
            }
        }

        /**
         * @lang{ZH}
         * 标记 BOS 阶段结束，进入主内容处理阶段。
         *
         * 调用后 `m_is_bos_done` 被置为 `true`，后续 `get`/`put` 将调用派生类的
         * `get_main`/`put_main` 执行实际的编码转换逻辑。
         * @endif
         *
         * @lang{EN}
         * Mark the end of the BOS phase and enter the main-content processing phase.
         *
         * After the call `m_is_bos_done` is set to `true`, and subsequent `get`/`put`
         * calls will invoke the derived class's `get_main`/`put_main` to perform the
         * actual encoding conversion logic.
         * @endif
         */
        void main_cont_beg(this auto& self)
        {
            self.assert_not_tainted();

            try
            {
                self.m_kernel.main_cont_beg();
                if constexpr (requires { self.main_cont_beg_impl(); })
                    self.main_cont_beg_impl();
                self.m_is_bos_done = true;
            }
            catch (...)
            {
                self.release_derived_state();
                self.m_io_status = io_status::neutral;
                self.m_is_tainted = true;
                throw;
            }
        }

        /**
         * @lang{ZH}
         * 检查是否已到达流末尾（EOF）。
         *
         * 仅在 `KernelType` 支持 get 操作时可用。
         * 若派生类实现了 `is_eof_impl()`，则调用它；否则为 `kernel_is_eof()`：取数区为空且
         * `m_kernel.is_eof()`。派生层若还收着要交出的东西（如待报的错误），应提供 `is_eof_impl()`。
         * @endif
         *
         * @lang{EN}
         * Check whether the end of the stream (EOF) has been reached.
         *
         * Only available when `KernelType` supports the get operation.
         * Dispatches to `is_eof_impl()` if the derived class implements it; otherwise it is
         * `kernel_is_eof()`: the read area is empty and `m_kernel.is_eof()`. A derived layer
         * that still holds something to hand out (a pending error, say) provides `is_eof_impl()`.
         * @endif
         *
         * @return
         * @lang{ZH} 若已到达流末尾则返回 `true`，否则返回 `false`。 @endif
         * @lang{EN} `true` if the end of the stream has been reached; `false` otherwise. @endif
         */
        [[nodiscard]] bool is_eof(this auto& self)
            requires (cvt_cpt::support_get<KernelType>)
        {
            if (self.m_get_error)
                return false;
            if constexpr (requires { { self.is_eof_impl() } -> std::same_as<bool>; })
                return self.is_eof_impl();
            else
                return self.kernel_is_eof();
        }

    // optional methods
    public:
        /**
         * @lang{ZH}
         * 从流中读取最多 `to_max` 个 `internal_type` 元素。
         *
         * 在 BOS 阶段（`m_is_bos_done == false`），数据以原始字节方式直接读取，
         * 不经过派生类的 `get_main`，以支持文件头等特殊起始数据的读取。
         * BOS 阶段要求数据完整：若在读取足够字节之前遭遇流末尾，视为格式错误
         * 并抛出异常（与 `get_main` 可返回不足数据不同，BOS 阶段是全有或全无）。
         * BOS 阶段不换向：`bos()` 定下的方向为 `output` 时抛出异常。
         *
         * 进入主阶段后，若当前 IO 方向不是 `input`，且派生类支持 IO 方向切换，
         * 则自动调用 `switch_to_get()`；否则抛出异常。
         *
         * `get_main` 在交出字符之后才出错时，本次返回这些字符，错误留到下一次 `get` 开头抛出；
         * 重新定位、`attach()`、`detach()` 会把它丢掉。
         *
         * 此方法仅在派生类提供 `get_main` 时通过 requires 子句启用。
         * @endif
         *
         * @lang{EN}
         * Read up to `to_max` elements of `internal_type` from the stream.
         *
         * During the BOS phase (`m_is_bos_done == false`), data is read as raw bytes
         * without going through the derived class's `get_main`, enabling reading of
         * stream-leading data such as file headers. The BOS phase requires complete
         * data: if end-of-stream is reached before enough bytes are available, it is
         * treated as a format error and an exception is thrown (unlike `get_main`,
         * which may return partial data, the BOS phase is all-or-nothing). The BOS
         * phase does not switch direction: it throws if `bos()` settled on `output`.
         *
         * Once in the main phase, if the current IO direction is not `input` and the
         * derived class supports IO-direction switching, `switch_to_get()` is called
         * automatically; otherwise an exception is thrown.
         *
         * When `get_main` fails after it has delivered characters, this call returns them and
         * the error is thrown at the start of the next `get`; a reposition, `attach()` or
         * `detach()` drops it.
         *
         * This method is only enabled via a `requires` clause when the derived class
         * provides a `get_main` member function.
         * @endif
         *
         * @param to
         * @lang{ZH} 指向写入结果的目标缓冲区的指针，至少能容纳 `to_max` 个元素。 @endif
         * @lang{EN} Pointer to the destination buffer to write results into; must have capacity for at least `to_max` elements. @endif
         *
         * @param to_max
         * @lang{ZH} 期望读取的最大元素数量。 @endif
         * @lang{EN} Maximum number of elements to read. @endif
         *
         * @return
         * @lang{ZH} 实际读取的元素数量，可能少于 `to_max`（BOS 阶段除外，其返回值等于 `to_max`）。 @endif
         * @lang{EN} Actual number of elements read; may be less than `to_max` (except during the BOS phase, which always returns `to_max`). @endif
         *
         * @throws cvt_error
         * @lang{ZH}
         * 若 BOS 阶段在读取足够数据之前遭遇流末尾，或 BOS 阶段的方向为 output；
         * 或主阶段无法切换到 input 方向。
         * @endif
         * @lang{EN}
         * If the BOS phase encounters end-of-stream before reading enough data, or its
         * direction is output; or if the main phase cannot switch to input direction.
         * @endif
         */
        template <typename Self>
        std::size_t get(this Self& self, internal_type* to, std::size_t to_max)
            requires requires(Self& t, internal_type* data, std::size_t len) {
                t.get_main(data, len);
            }
        {
            // An error that get_main() hit after delivering characters was held back so that
            // the caller got those characters; it is reported now.
            if (self.m_get_error)
                std::rethrow_exception(std::exchange(self.m_get_error, nullptr));

            // Read failures do not taint: they only advance the kernel cursor
            // and possibly leave a per-call mbstate undefined; the underlying
            // stream content is unchanged, and callers can reseek to recover.
            // We still honour any pre-existing taint so that a writer that
            // corrupted the stream cannot then read back a confused image.
            self.assert_not_tainted();

            if (!self.m_is_bos_done)
            {
                if (self.m_io_status == io_status::output)
                    throw cvt_error("abs_cvt::get fail: cannot switch to input mode in the BOS phase");
                if (to_max == 0) return 0;

                // Not kernel_reader(): the direction may still be neutral here.
                cvt_reader<KernelType> reader(self.m_kernel, self.m_tmp_io_buffer, self.m_buf_cur, self.m_buf_end);

                constexpr std::size_t ext_size = sizeof(external_type);

                reader.reset(s_bos_chunk);
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                char* dest_bytes = reinterpret_cast<char*>(to);
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                const char* dest_bytes_end = reinterpret_cast<const char*>(to + to_max);

                // BOS phase requires complete data: if the stream ends unexpectedly
                // before providing enough bytes, this is a format error and we throw.
                // Unlike get_main() which may return partial data, BOS is all-or-nothing.

                // Read full external_type chunks
                while (dest_bytes + ext_size <= dest_bytes_end)
                {
                    const std::size_t units_to_read_now = (std::min)(static_cast<std::size_t>((dest_bytes_end - dest_bytes) / ext_size), s_bos_chunk);

                    const auto* src_buf = reader.template get_buf<true>(units_to_read_now);
                    std::memcpy(dest_bytes, src_buf, units_to_read_now * ext_size);
                    dest_bytes += units_to_read_now * ext_size;
                }

                // Read the final partial internal_type if needed
                const std::size_t final_remainder_bytes = dest_bytes_end - dest_bytes;
                if (final_remainder_bytes > 0)
                {
                    const auto* src_buf = reader.template get_buf<true>(1);
                    std::memcpy(dest_bytes, src_buf, final_remainder_bytes);
                    dest_bytes += final_remainder_bytes;
                }

                return to_max;
            }
            else
            {
                if (self.m_io_status != io_status::input)
                {
                    if constexpr (cvt_cpt::support_io_switch<Self>)
                        self.switch_to_get();
                    else
                        throw cvt_error("abs_cvt::get fail: cannot switch to input mode");
                }
                static_assert(std::is_same_v<decltype(self.get_main(to, to_max)),
                                             std::pair<std::size_t, std::exception_ptr>>,
                              "get_main() must return std::pair<std::size_t, std::exception_ptr>");
                static_assert(noexcept(self.get_main(to, to_max)),
                              "get_main() must be noexcept");
                auto [count, err] = self.get_main(to, to_max);
                if (err)
                {
                    if (count == 0)
                        std::rethrow_exception(err);
                    self.m_get_error = std::move(err);
                }
                return count;
            }
        }

        /**
         * @lang{ZH}
         * 向流中写入 `to_size` 个 `internal_type` 元素。
         *
         * 在 BOS 阶段（`m_is_bos_done == false`），数据以原始字节方式直接写出，
         * 不经过派生类的 `put_main`，以支持文件头等特殊起始数据的写入。
         * BOS 阶段以 `sizeof(external_type)` 为单位分块写出完整的 `external_type`
         * 元素；若最后一个单元不足 `sizeof(external_type)` 字节，则以零填充。
         * BOS 阶段不换向：`bos()` 定下的方向为 `input` 时抛出异常。
         *
         * 进入主阶段后，若当前 IO 方向不是 `output`，且派生类支持 IO 方向切换，
         * 则自动调用 `switch_to_put()`；否则抛出异常。
         *
         * 此方法仅在派生类提供符合签名的 `put_main` 时通过 requires 子句启用。
         * @endif
         *
         * @lang{EN}
         * Write `to_size` elements of `internal_type` to the stream.
         *
         * During the BOS phase (`m_is_bos_done == false`), data is written as raw
         * bytes without going through the derived class's `put_main`, enabling
         * writing of stream-leading data such as file headers. The BOS phase writes
         * complete `external_type` units (`sizeof(external_type)` bytes each); if
         * the final unit is smaller than `sizeof(external_type)` bytes, it is
         * zero-padded. The BOS phase does not switch direction: it throws if
         * `bos()` settled on `input`.
         *
         * Once in the main phase, if the current IO direction is not `output` and the
         * derived class supports IO-direction switching, `switch_to_put()` is called
         * automatically; otherwise an exception is thrown.
         *
         * This method is only enabled via a `requires` clause when the derived class
         * provides a conforming `put_main` member function.
         * @endif
         *
         * @param to
         * @lang{ZH} 指向要写入数据的源缓冲区的指针，至少包含 `to_size` 个元素。 @endif
         * @lang{EN} Pointer to the source data buffer; must contain at least `to_size` elements. @endif
         *
         * @param to_size
         * @lang{ZH} 要写入的元素数量。 @endif
         * @lang{EN} Number of elements to write. @endif
         *
         * @throws cvt_error
         * @lang{ZH} 若 BOS 阶段的方向为 input，或主阶段无法切换到 output 方向。 @endif
         * @lang{EN} If the BOS phase direction is input, or the main phase cannot switch to output direction. @endif
         */
        template <typename Self>
        void put(this Self& self, const internal_type* to, std::size_t to_size)
            requires requires(Self& t, const internal_type* data, std::size_t len) {
                { t.put_main(data, len) } -> std::same_as<void>;
            }
        {
            self.assert_not_tainted();

            // IO-direction switching does not write bytes to the output stream:
            // a failed switch_to_put() leaves the stream unchanged, so the
            // converter is not corrupted and must not be tainted.  Perform the
            // switch BEFORE entering the taint-on-exception region so that only
            // actual kernel writes can cause tainting.
            if (self.m_is_bos_done && self.m_io_status != io_status::output)
            {
                if constexpr (cvt_cpt::support_io_switch<Self>)
                    self.switch_to_put();
                else
                    throw cvt_error("abs_cvt::put fail: cannot switch to output mode");
            }
            if (!self.m_is_bos_done && self.m_io_status == io_status::input)
                throw cvt_error("abs_cvt::put fail: cannot switch to output mode in the BOS phase");

            try
            {
                cvt_writer<KernelType> writer(self.m_kernel, self.m_tmp_io_buffer, self.m_buf_end);
                if (!self.m_is_bos_done)
                {
                    if (to_size == 0) return;

                    constexpr std::size_t ext_size = sizeof(external_type);

                    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                    auto to_bytes = reinterpret_cast<const char*>(to);
                    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                    auto to_bytes_end = reinterpret_cast<const char*>(to + to_size);

                    // BOS phase writes complete external_type units. If the input data
                    // is not a multiple of ext_size, pad the final unit with zeros.

                    writer.reset(s_bos_chunk);
                    while (to_bytes + ext_size <= to_bytes_end)
                    {
                        auto dest_count = std::min<std::size_t>((to_bytes_end - to_bytes) / ext_size, s_bos_chunk);
                        auto ptr = writer.put_buf(dest_count);
                        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                        std::memcpy(reinterpret_cast<char*>(ptr), to_bytes, dest_count * ext_size);
                        to_bytes += dest_count * ext_size;
                    }

                    if (to_bytes < to_bytes_end)
                    {
                        // The while loop above guarantees remaining < ext_size.
                        // The modulo is logically redundant but helps the compiler's
                        // static analyzer prove the bound for memset size calculation.
                        std::size_t remaining = static_cast<std::size_t>(to_bytes_end - to_bytes) % ext_size;
                        auto ptr = writer.put_buf(1);
                        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                        std::memcpy(reinterpret_cast<char*>(ptr), to_bytes, remaining);
                        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                        std::memset(reinterpret_cast<char*>(ptr) + remaining, 0, ext_size - remaining);
                    }

                    writer.commit();
                }
                else
                {
                    // switch_to_put() was already called above if needed;
                    // m_io_status is guaranteed to be output at this point.
                    self.put_main(to, to_size);
                    // If put_main throws, this commit is skipped; the catch below drops what
                    // is still staged (output already handed to the kernel stays) and taints
                    // the converter.
                    writer.commit();
                }
            }
            catch (...)
            {
                // Left in place, it would go out with whatever is written next, such as what
                // closing the stream writes.
                self.m_buf_end = 0;
                self.m_is_tainted = true;
                throw;
            }
        }

        /**
         * @lang{ZH}
         * 将所有缓冲数据强制刷出到底层设备。
         *
         * 仅在派生类实现了 `put_main` 时可用。若当前不处于输出模式，则为空操作直接返回。
         *
         * 若派生类实现了 `flush_impl()`，则先调用 `flush_impl()` 执行派生类特定的刷出逻辑
         * （例如 zlib 的 sync flush），再调用 `m_kernel.flush()` 将数据推送至底层设备。
         * 若派生类未实现 `flush_impl()`，则直接调用 `m_kernel.flush()`。
         *
         * 若刷出过程中抛出异常，转换器将进入污染状态，后续操作均不可用。
         * @endif
         *
         * @lang{EN}
         * Force all buffered data to be flushed to the underlying device.
         *
         * Only available when the derived class implements `put_main`. If the converter
         * is not currently in output mode, this is a no-op and returns immediately.
         *
         * If the derived class implements `flush_impl()`, it is called first to perform
         * any derived-class-specific flushing (e.g., a zlib sync flush), after which
         * `m_kernel.flush()` is called to push data through to the underlying device.
         * If no `flush_impl()` is provided, `m_kernel.flush()` is called directly.
         *
         * If an exception is thrown during flushing, the converter enters a tainted
         * state and further operations are unavailable.
         * @endif
         */
        template <typename Self>
        void flush(this Self& self)
            requires requires(Self& t, const internal_type* data, std::size_t len) {
                { t.put_main(data, len) } -> std::same_as<void>;
            }
        {
            if (self.m_io_status != io_status::output)
                return;

            self.assert_not_tainted();
            try
            {
                if constexpr (requires { self.flush_impl(); })
                    self.flush_impl();
                self.m_kernel.flush();
            }
            catch (...)
            {
                self.m_is_tainted = true;
                throw;
            }
        }

        /**
         * @lang{ZH}
         * 返回当前流位置（以 `external_type` 元素为单位）。
         *
         * 仅在 `enable_positioning` 为 `true` 且 kernel 支持定位时可用。
         * 若派生类实现了 `tell_impl()`，则调用它；否则直接调用 `m_kernel.tell()`。
         * @endif
         *
         * @lang{EN}
         * Return the current stream position in units of `external_type` elements.
         *
         * Only available when `enable_positioning` is `true` and the kernel
         * supports positioning.
         * Dispatches to `tell_impl()` if the derived class implements it;
         * otherwise calls `m_kernel.tell()` directly.
         * @endif
         *
         * @return
         * @lang{ZH} 当前流位置（从流起始处的 `external_type` 元素偏移量）。 @endif
         * @lang{EN} The current stream position as an offset in `external_type` elements from the start of the stream. @endif
         */
        [[nodiscard]] std::size_t tell(this const auto& self)
            requires (enable_positioning && cvt_cpt::support_positioning<KernelType>)
        {
            if constexpr (requires { { self.tell_impl() } -> std::same_as<std::size_t>; })
                return self.tell_impl();
            else
                return self.kernel_tell();
        }

        /**
         * @lang{ZH}
         * 将流位置移动到绝对位置 `pos`（从流起始处计算，以 `external_type` 元素为单位）。
         *
         * 仅在 `enable_positioning` 为 `true` 且 kernel 支持定位时可用。
         * 若 `pos` 已等于当前位置则立即返回（快速路径）；否则调用 `assert_not_tainted()`，
         * 再分发到 `seek_impl()`（若派生类实现了该 hook），或直接调用 `m_kernel.seek()`。
         * @endif
         *
         * @lang{EN}
         * Seek to absolute position `pos` measured from the start of the stream in
         * units of `external_type` elements.
         *
         * Only available when `enable_positioning` is `true` and the kernel
         * supports positioning.
         * Returns immediately if `pos` already equals the current position (fast path).
         * Otherwise calls `assert_not_tainted()`, then dispatches to `seek_impl()` if
         * the derived class implements it, or calls `m_kernel.seek()` directly.
         * @endif
         *
         * @param pos
         * @lang{ZH} 目标绝对位置（从流起始处的 `external_type` 元素偏移量）。 @endif
         * @lang{EN} Target absolute position as an offset in `external_type` elements from the start of the stream. @endif
         */
        void seek(this auto& self, std::size_t pos)
            requires (enable_positioning && cvt_cpt::support_positioning<KernelType>)
        {
            // Fast path for no-op self-seek: skip validation and kernel work when
            // pos already equals the current position. Intentional even in modes
            // where the validation below would otherwise reject — callers using
            // seek(saved_pos) for position-restore must not be rejected when
            // saved_pos happens to equal tell().
            if (self.tell() == pos) return;

            self.assert_not_tainted();

            if constexpr (requires { self.seek_impl(pos); })
                self.seek_impl(pos);
            else self.kernel_seek(pos);
        }

        /**
         * @lang{ZH}
         * 将流位置移动到反向绝对位置 `pos`（从流末尾处向前计算，以 `external_type` 元素为单位）。
         *
         * 仅在 `enable_positioning` 为 `true` 且 kernel 支持定位时可用。
         * 调用 `assert_not_tainted()`，再分发到 `rseek_impl()`（若派生类实现了该 hook），
         * 或直接调用 `m_kernel.rseek()`。
         * @endif
         *
         * @lang{EN}
         * Seek to reverse absolute position `pos` measured backwards from the end
         * of the stream in units of `external_type` elements.
         *
         * Only available when `enable_positioning` is `true` and the kernel
         * supports positioning.
         * Calls `assert_not_tainted()`, then dispatches to `rseek_impl()` if the
         * derived class implements it, or calls `m_kernel.rseek()` directly.
         * @endif
         *
         * @param pos
         * @lang{ZH} 目标反向位置（从流末尾向前的 `external_type` 元素偏移量）。 @endif
         * @lang{EN} Target reverse position as an offset in `external_type` elements measured backwards from the end of the stream. @endif
         */
        void rseek(this auto& self, std::size_t pos)
            requires (enable_positioning && cvt_cpt::support_positioning<KernelType>)
        {
            self.assert_not_tainted();

            if constexpr (requires { self.rseek_impl(pos); })
                self.rseek_impl(pos);
            else self.kernel_rseek(pos);
        }

        /**
         * @lang{ZH}
         * 将 IO 方向切换为输入（读取）模式，并将 `m_io_status` 更新为 `input`。
         *
         * 若已处于输入模式则立即返回（空操作）；否则先调用 `assert_not_tainted()`，
         * 再调用 `switch_to_get_impl()`（若派生类实现了该 hook），最后切换底层 kernel
         * 并更新 `m_io_status`。在 `bos()` 之后、`main_cont_beg()` 之前需要换向时抛出
         * `cvt_error`。
         *
         * 仅在 `enable_io_switch` 为 `true` 且 kernel 支持 IO 方向切换时可用。
         * @endif
         *
         * @lang{EN}
         * Switch the IO direction to input (read) mode and update `m_io_status`
         * to `input`.
         *
         * Returns immediately if already in input mode (no-op). Otherwise calls
         * `assert_not_tainted()`, then `switch_to_get_impl()` if the derived class
         * implements it, then switches the underlying kernel and updates `m_io_status`.
         * Throws `cvt_error` if a switch is needed after `bos()` but before `main_cont_beg()`.
         *
         * Only available when `enable_io_switch` is `true` and the kernel supports
         * IO-direction switching.
         * @endif
         */
        void switch_to_get(this auto& self)
            requires (enable_io_switch && cvt_cpt::support_io_switch<KernelType>)
        {
            if (self.m_io_status == io_status::input)
                return;

            self.assert_not_tainted();
            if (!self.m_is_bos_done && self.m_io_status != io_status::neutral)
                throw cvt_error("abs_cvt::switch_to_get fail: cannot switch in the BOS phase");
            assert(self.m_buf_end == 0);    // put commits before it returns

            // Note: invoke the derived-layer hook first (e.g. precondition checks), then switch the lower level.
            if constexpr (requires { self.switch_to_get_impl(); })
                self.switch_to_get_impl();

            self.m_kernel.switch_to_get();
            self.m_io_status = io_status::input;
        }

        /**
         * @lang{ZH}
         * 将 IO 方向切换为输出（写入）模式，并将 `m_io_status` 更新为 `output`。
         *
         * 若已处于输出模式则立即返回（空操作）；否则先调用 `assert_not_tainted()`，
         * 再把取数区里没消费的字节还给下层（定位回 `kernel_tell()`，待报的错误一并丢弃；
         * 下层不能定位时抛出），然后调用 `switch_to_put_impl()`（若派生类实现了该 hook），
         * 最后切换底层 kernel 并更新 `m_io_status`。派生类因此看不到取数区。
         * 在 `bos()` 之后、`main_cont_beg()` 之前需要换向时抛出 `cvt_error`。
         *
         * 仅在 `enable_io_switch` 为 `true` 且 kernel 支持 IO 方向切换时可用。
         *
         * @note 换向**可以被拒绝**：派生类的 `switch_to_put_impl()` 抛出即表示当前状态下
         *       不允许换向，什么条件下拒绝由派生类自行规定。被拒时取数区可能已还给下层，
         *       但再读得到的内容不变；kernel 与 `m_io_status` 未动。
         * @endif
         *
         * @lang{EN}
         * Switch the IO direction to output (write) mode and update `m_io_status`
         * to `output`.
         *
         * Returns immediately if already in output mode (no-op). Otherwise calls
         * `assert_not_tainted()`, hands the unconsumed bytes of the read area back to the
         * layer below (a seek to `kernel_tell()`, which drops a pending error too; it throws
         * when the layer below cannot be positioned), then calls `switch_to_put_impl()` if the
         * derived class implements it, then switches the underlying kernel and updates
         * `m_io_status`. The derived class therefore never sees the read area.
         * Throws `cvt_error` if a switch is needed after `bos()` but before `main_cont_beg()`.
         *
         * Only available when `enable_io_switch` is `true` and the kernel supports
         * IO-direction switching.
         *
         * @note A switch **may be refused**: a throw from the derived class's
         *       `switch_to_put_impl()` means the current state does not permit it, and what
         *       warrants a refusal is up to that class. On a refusal the read area may have
         *       gone back to the layer below, but reading on gets the same bytes; the kernel
         *       and `m_io_status` are untouched.
         * @endif
         */
        void switch_to_put(this auto& self)
            requires (enable_io_switch && cvt_cpt::support_io_switch<KernelType>)
        {
            if (self.m_io_status == io_status::output)
                return;

            self.assert_not_tainted();
            if (!self.m_is_bos_done && self.m_io_status != io_status::neutral)
                throw cvt_error("abs_cvt::switch_to_put fail: cannot switch in the BOS phase");

            // Hand the read area back first; transparent to the layers above, so the
            // derived-layer hook never has to know about it.
            if (self.m_buf_cur != self.m_buf_end || self.m_get_error)
            {
                if constexpr (cvt_cpt::support_positioning<KernelType>)
                    self.kernel_seek(self.kernel_tell());
                else
                    throw cvt_error("abs_cvt::switch_to_put fail: unread input and kernel does not support positioning");
            }
            // A drained read area can end anywhere, and m_buf_end is the staged length from here.
            self.m_buf_cur = self.m_buf_end = 0;

            if constexpr (requires { self.switch_to_put_impl(); })
                self.switch_to_put_impl();

            self.m_kernel.switch_to_put();
            self.m_io_status = io_status::output;
        }

    private:
        /** @lang{ZH} 底层 IO 转换核心，持有对底层设备的所有权。 @endif
         *  @lang{EN} The underlying IO conversion kernel, which owns the underlying device. @endif */
        KernelType  m_kernel;

    protected:
        // NOLINTBEGIN(cppcoreguidelines-non-private-member-variables-in-classes)
        /** @lang{ZH}
         *  当前 IO 方向状态：`neutral`（未激活）、`input`（读取模式）或 `output`（写入模式）。
         *  由 `bos()`、`switch_to_get()`、`switch_to_put()`、`detach()` 和 `attach()` 更新。
         *  @endif
         *  @lang{EN}
         *  Current IO direction state: `neutral` (inactive), `input` (read mode), or `output` (write mode).
         *  Updated by `bos()`, `switch_to_get()`, `switch_to_put()`, `detach()`, and `attach()`.
         *  @endif */
        io_status   m_io_status = io_status::neutral;

        /** @lang{ZH}
         *  标记 BOS 阶段是否已完成。`false` 表示仍处于 BOS 阶段（直接传递原始字节）；
         *  `true` 表示已进入主内容阶段（调用派生类的 `get_main`/`put_main`）。
         *  由 `main_cont_beg()` 置为 `true`，由 `detach()` 和 `attach()` 重置为 `false`。
         *  @endif
         *  @lang{EN}
         *  Indicates whether the BOS phase has been completed. `false` means still in the
         *  BOS phase (raw byte passthrough); `true` means the main-content phase has been
         *  entered (invoking the derived class's `get_main`/`put_main`).
         *  Set to `true` by `main_cont_beg()`; reset to `false` by `detach()` and `attach()`.
         *  @endif */
        bool        m_is_bos_done = false;
        // NOLINTEND(cppcoreguidelines-non-private-member-variables-in-classes)

        /**
         * @lang{ZH}
         * 若当前转换器已被标记为 tainted，则抛出 `cvt_error`；否则什么也不做。
         *
         * 派生类应在依赖底层 kernel 状态完整性的操作（如定位、IO 方向切换等）
         * 入口处调用此函数，以快速失败、阻止在已损坏的状态上继续操作。
         * @endif
         *
         * @lang{EN}
         * Throws `cvt_error` if the converter has been marked tainted; otherwise
         * does nothing.
         *
         * Derived classes should call this at the entry of any operation whose
         * correctness depends on the kernel being in a known-good state — e.g.,
         * positioning or IO-direction switching — so that further use after a
         * partial-failure is refused fast rather than silently corrupting data.
         * @endif
         *
         * @throws cvt_error
         * @lang{ZH} 若 `m_is_tainted` 为 `true`。 @endif
         * @lang{EN} If `m_is_tainted` is `true`. @endif
         */
        void assert_not_tainted() const
        {
            if (m_is_tainted)
                throw cvt_error("abs_cvt: converter is in a tainted state; reattach a device to recover");
        }

        /**
         * @lang{ZH}
         * 将当前转换器标记为 tainted。一旦置位，后续依赖完整内部状态的操作将
         * 通过 `assert_not_tainted()` 立即抛出 `cvt_error`；唯一的恢复路径是
         * 调用 `attach()` 或 `detach()`（二者均会重置该标志）。
         *
         * 派生类应在某个变更操作中途失败、对象处于不一致状态时调用此函数，
         * 从而把"已损坏但尚未销毁"的对象与正常对象区分开。
         *
         * 注意：本函数仅置 `m_is_tainted = true`，不会触碰任何其他状态字段
         * （包括 `m_io_status` 和 `m_is_bos_done`）。这样做避免任何潜在的
         * 副作用——错误路径上越少的状态写入越好。
         * @endif
         *
         * @lang{EN}
         * Marks the current converter as tainted. Once set, any subsequent
         * operation that relies on a known-good internal state will throw
         * `cvt_error` via `assert_not_tainted()`; the only recovery path is
         * to call `attach()` or `detach()`, both of which clear the flag.
         *
         * Derived classes should call this when a mutating operation has
         * failed midway and the object is left in an inconsistent state, so
         * that "broken-but-not-destroyed" objects are distinguished from
         * healthy ones.
         *
         * Note: this function only sets `m_is_tainted = true`; it deliberately
         * does not touch any other state field (including `m_io_status` and
         * `m_is_bos_done`). The fewer writes on the error path, the fewer
         * potential side effects.
         * @endif
         */
        void set_tainted() noexcept
        {
            m_is_tainted = true;
        }

        /**
         * @lang{ZH}
         * 派生层访问底层 kernel 的唯一入口：`m_kernel` 为 private，派生层的读写与定位都经由这些函数。
         * @endif
         *
         * @lang{EN}
         * The only way a derived layer reaches the kernel below: `m_kernel` is private, so the
         * derived layer's reads, writes and positioning all go through these functions.
         * @endif
         */
        /**
         * @lang{ZH}
         * 构造一个读下层的 `cvt_reader`。它的状态都在本类里，所以每次构造出的都等价，取数区里没
         * 消费的字节照样先读到。派生层读下层（`get_main()` 里，或 `bos_impl()` 里读流头），或使用
         * 某种下层的 `cvt_reader` 特有的操作，都经由它。
         * @endif
         *
         * @lang{EN}
         * Builds a `cvt_reader` on the layer below. Its state all lives in this class, so every
         * one built is equivalent, and unconsumed bytes of the read area still come first. A
         * derived layer reads the layer below (in `get_main()`, or a stream header in
         * `bos_impl()`), or uses an operation only the `cvt_reader` of a particular layer below
         * offers, through this.
         * @endif
         *
         * @throws cvt_error
         * @lang{ZH} 当前不是输入方向：换向归 `switch_to_get()` 管，这里不替它做。 @endif
         * @lang{EN} The direction is not input: changing it is `switch_to_get()`'s job, not this one's. @endif
         */
        cvt_reader<KernelType> kernel_reader()
            requires (cvt_cpt::support_get<KernelType>)
        {
            if (m_io_status != io_status::input)
                throw cvt_error("abs_cvt::kernel_reader fail: not in input mode");
            return cvt_reader<KernelType>(m_kernel, m_tmp_io_buffer, m_buf_cur, m_buf_end);
        }

        /**
         * @lang{ZH}
         * 构造一个写下层的 `cvt_writer`。它的状态都在本类里，所以每次构造出的都等价。派生层写下层
         * 都经由它：`put_main()` 里写的由 `put()` 提交；在此之外（`bos_impl()`、`flush_impl()`、
         * 关闭流时）要自己 `commit()`，因为没有 `put()` 替它提交。
         * @endif
         *
         * @lang{EN}
         * Builds a `cvt_writer` on the layer below. Its state all lives in this class, so every
         * one built is equivalent. A derived layer writes the layer below through this: what
         * `put_main()` writes is committed by `put()`; anywhere else (in `bos_impl()`,
         * `flush_impl()`, or when closing the stream) it has to `commit()` itself, as no `put()`
         * will do it.
         * @endif
         *
         * @throws cvt_error
         * @lang{ZH} 当前不是输出方向：换向归 `switch_to_put()` 管，这里不替它做。 @endif
         * @lang{EN} The direction is not output: changing it is `switch_to_put()`'s job, not this one's. @endif
         */
        cvt_writer<KernelType> kernel_writer()
            requires (cvt_cpt::support_put<KernelType>)
        {
            if (m_io_status != io_status::output)
                throw cvt_error("abs_cvt::kernel_writer fail: not in output mode");
            return cvt_writer<KernelType>(m_kernel, m_tmp_io_buffer, m_buf_end);
        }

        [[nodiscard]] std::size_t kernel_tell() const
            requires (cvt_cpt::support_positioning<KernelType>)
        {
            return m_kernel.tell() - (m_buf_end - m_buf_cur);
        }

        void kernel_seek(std::size_t pos)
            requires (cvt_cpt::support_positioning<KernelType>)
        {
            m_kernel.seek(pos);
            m_buf_cur = m_buf_end = 0;
            m_get_error = nullptr;
        }

        void kernel_rseek(std::size_t pos)
            requires (cvt_cpt::support_positioning<KernelType>)
        {
            m_kernel.rseek(pos);
            m_buf_cur = m_buf_end = 0;
            m_get_error = nullptr;
        }

        // The layer below has nothing more: the read area is used up and the kernel is at EOF.
        [[nodiscard]] bool kernel_is_eof()
            requires (cvt_cpt::support_get<KernelType>)
        {
            return m_buf_cur == m_buf_end && m_kernel.is_eof();
        }

    private:
        /**
         * @lang{ZH}
         * 在 `m_io_status` 被复位为 `neutral` **之前**，让派生层释放依赖方向的资源。
         * 仅由 `bos()` 与 `main_cont_beg()` 的失败路径调用。
         *
         * `bos_impl()` 可以按 `m_io_status` 分配只属于某一方向的资源（`zlib_cvt` 就按方向
         * 二选一调 `deflateInit` / `inflateInit`），而释放它同样要知道方向。启动失败时若先把
         * `m_io_status` 抹成 `neutral`，那份信息就没了，派生层的清理再也分不出该走哪条路，
         * 资源于是永不释放。本函数把「先释放、后复位」这个顺序固定在基类里，派生层不必各自记住。
         *
         * 复用已有的 `detach_impl()` 钩子而不另设一个：它已被文档规定为派生层清理、已被
         * `static_assert` 强制 `noexcept`、且本来就要求幂等（正常生命周期里 `detach()` 与析构
         * 会各调一次）。新设钩子等于要求每个未来的转换器都记得实现它。
         *
         * @note 它返回的 `exception_ptr` **被丢弃**：调用点正在传播一个更靠近病因的异常。
         * @endif
         *
         * @lang{EN}
         * Lets the derived layer release direction-dependent resources **before** `m_io_status`
         * is reset to `neutral`. Called only from the failure paths of `bos()` and
         * `main_cont_beg()`.
         *
         * `bos_impl()` may allocate resources belonging to one direction only -- `zlib_cvt` picks
         * between `deflateInit` and `inflateInit` by `m_io_status` -- and releasing them needs
         * that same direction. If start-up fails and `m_io_status` is wiped to `neutral` first,
         * that information is gone, the derived layer's cleanup can no longer tell which path to
         * take, and the resource is never released. This function fixes the "release, then reset"
         * order in the base class so each derived layer does not have to remember it.
         *
         * It reuses the existing `detach_impl()` hook rather than adding another: that hook is
         * already documented as the derived layer's cleanup, already forced `noexcept` by a
         * `static_assert`, and already has to be idempotent (normal life calls it once from
         * `detach()` and once from the destructor). A new hook would instead oblige every future
         * converter to remember to implement it.
         *
         * @note The `exception_ptr` it returns is **discarded**: the caller is already propagating
         *       an exception closer to the cause.
         * @endif
         */
        void release_derived_state(this auto& self) noexcept
        {
            if constexpr (requires { self.detach_impl(); })
            {
                static_assert(noexcept(self.detach_impl()),
                              "detach_impl() must be noexcept");
                (void)self.detach_impl();
            }
        }

        /** @lang{ZH}
         *  IO 缓冲区，供 `cvt_reader` 和 `cvt_writer` 共用。读方向上未消费的数据跨 `get` 调用保留
         *  （见 `m_buf_cur`/`m_buf_end`）；写方向上的暂存数据不跨 `put` 调用保留，`put` 返回前提交。
         *  切到写方向时由 `switch_to_put()` 清空。缓冲区大小由 `reset()` 按需设置。
         *  @endif
         *  @lang{EN}
         *  IO buffer shared by `cvt_reader` and `cvt_writer`. In the read direction, unconsumed
         *  data survives across `get` calls (see `m_buf_cur`/`m_buf_end`); in the write direction
         *  staged data does not survive a `put`, which commits it before returning.
         *  `switch_to_put()` empties it when the write direction takes over.
         *  The buffer is sized on demand by `reset()`.
         *  @endif */
        std::vector<external_type> m_tmp_io_buffer;

        /** @lang{ZH} `m_tmp_io_buffer` 的游标。读方向：`[m_buf_cur, m_buf_end)` 是已从 kernel 取出、尚未消费的数据（取数区）。写方向：`m_buf_cur` 为 0，`[0, m_buf_end)` 是暂存、尚未写入 kernel 的数据。 @endif
         *  @lang{EN} Cursors of `m_tmp_io_buffer`. Read direction: `[m_buf_cur, m_buf_end)` is data taken from the kernel but not yet consumed (the read area). Write direction: `m_buf_cur` is 0, and `[0, m_buf_end)` is data staged and not yet written to the kernel. @endif */
        std::size_t m_buf_cur = 0;
        std::size_t m_buf_end = 0;

        /** @lang{ZH}
         *  Tainted 标志：当 `put` 抛出异常时被置为 `true`，表示底层流的字节
         *  序列可能已被部分写入（auto-flush 已写入的字节无法回退）。一旦置位，
         *  后续的 `put`/`get` 会立即抛出，派生类亦可通过 `assert_not_tainted()`
         *  在其它操作入口处显式拒绝执行。由 `attach()`/`detach()` 重置为 `false`。
         *  注意：`get` 失败本身不会污染该标志。
         *  @endif
         *  @lang{EN}
         *  Tainted flag: set to `true` whenever `put` propagates an exception.
         *  Indicates that the underlying byte stream may have been partially
         *  written (auto-flushed bytes are not rollback-able). Once set,
         *  further `put`/`get` calls fail fast; derived classes may also
         *  query it via `assert_not_tainted()` at the entry of other
         *  state-dependent operations. Reset to `false` by `attach()`/`detach()`.
         *  Note: failures inside `get` do NOT set this flag on their own.
         *  @endif */
        bool m_is_tainted = false;

        /** @lang{ZH}
         *  `get_main()` 在交出字符之后遇到的错误：本次 `get` 先把字符交出，下一次 `get` 再抛出它。
         *  有它时 `is_eof()` 为 `false`；任何重新定位（`kernel_seek`/`kernel_rseek`）、`attach()`、`detach()` 丢弃它。
         *  @endif
         *  @lang{EN}
         *  An error `get_main()` hit after it had delivered characters: this `get` hands the characters
         *  over and the next `get` throws it. While it is held `is_eof()` is `false`; any reposition
         *  (`kernel_seek`/`kernel_rseek`), `attach()` and `detach()` drop it.
         *  @endif */
        std::exception_ptr m_get_error;
    };
}
