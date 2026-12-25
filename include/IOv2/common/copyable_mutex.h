// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file copyable_mutex.h
 * @lang{ZH}
 * 对拷贝/移动“透明”的互斥量包装：使含有它的类型仍可按成员自动合成拷贝/移动构造。
 * @endif
 * @lang{EN}
 * A copy/move-"transparent" mutex wrapper: lets an enclosing type keep its
 * implicitly-defined copy/move constructors instead of having them deleted by the mutex.
 * @endif
 */

#pragma once

#include <IOv2/common/iov2_export.h>
#include <IOv2/common/platform/fork_backend.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <type_traits>

namespace IOv2::detail
{
/**
 * @lang{ZH}
 * fork 记录的重建锁：在 `std::atomic_flag` 上自旋，平凡析构，常量初始化（未加锁）。只在 fork
 * 的子进程里、几个线程同时重建过期互斥量时才有争用，临界区只是一次 `construct_at`。
 *
 * 自旋不同于阻塞：持锁线程跑不到时，等待的线程一直占着处理器。`SCHED_FIFO` 之类的实时线程
 * 绑在同一个处理器上，高优先级的线程在这里等低优先级的持锁线程，就会永远等下去（让出处理器
 * 只让给同优先级的线程）。不支持在 fork 的子进程里这样使用。
 * @endif
 *
 * @lang{EN}
 * The fork record's rebuild lock: a spin on a `std::atomic_flag`, trivially destructible and
 * constant-initialized (unlocked). It is contended only in the child of a fork, by threads
 * rebuilding stale mutexes at once, and holds for one `construct_at`.
 *
 * A spin is not a block: while the holder cannot run, a waiter keeps the processor. Real-time
 * threads (`SCHED_FIFO`, say) on one processor, a higher-priority one waiting here for a
 * lower-priority holder, wait forever, as yielding the processor yields it to threads of the
 * same priority only. Such use in the child of a fork is not supported.
 * @endif
 */
struct fork_refresh_lock
{
    void lock() noexcept
    {
        while (flag.test_and_set(std::memory_order_acquire))
            fork_yield();
    }
    void unlock() noexcept { flag.clear(std::memory_order_release); }

    std::atomic_flag flag;
};

/**
 * @lang{ZH}
 * `copyable_mutex` 的进程级 fork 记录：`generation` 在每次 `fork()` 的子进程里加一，
 * `refresh` 串行化子进程里对过期互斥量的重建。
 *
 * 记录平凡析构，退出时不登记析构，整个退出过程中都可用：别的静态对象的析构函数、标准流的退出
 * 钩子（在 fork 的子进程里刷新时）都可能还要加锁。所以 `refresh` 是自旋锁（`fork_refresh_lock`），
 * 不是 `std::mutex`——后者在 Apple 与 MSVC 上析构不平凡；早先把它放进 union、给记录写空的
 * 析构函数，记录仍登记析构，生存期照样在退出时结束。
 *
 * `forking` 是已过 IOv2 的 prepare 回调、尚未到 parent 回调的 `fork()` 数。子进程里 `forking`
 * 是 fork 那一刻的值，不为零，直到子进程回调把代数加一并清零；`forking` 不为零时，靠 `mark`
 * 认出自己是这样的子进程。`mark` 指向第一次 fork 时在 `mark_storage` 里建立的标记页（见
 * `platform/fork_backend.h` 的 `make_fork_mark`）：prepare 回调写 1，内核在子进程里把它清零，
 * 子进程回调再写回 1。没有这种页时（Linux 4.14 以前、非 Linux，或建立失败，此后 `no_mark`
 * 为真）退回比较进程号：`forker` 是执行 prepare 回调的进程号，进程号与它不同即是子进程。
 * 进程号可能与父进程相同（fork 进另一个 PID 命名空间时，例如 1 号进程 `unshare` 后 fork），
 * 所以有标记页时不用它。
 *
 * 标记页就在本记录里，不另行 `mmap`：header-only 模式下插件可能有自己的一份记录，页属于插件
 * 的映像，不另占进程级的页。登记了回调的模块不会卸载（见 `copyable_mutex_fork_watch`），记录
 * 与标记页一直有效。
 * @endif
 *
 * @lang{EN}
 * The process-wide fork record of `copyable_mutex`: `generation` goes up by one in the
 * child of every `fork()`, and `refresh` serializes rebuilding stale mutexes in the child.
 *
 * The record is trivially destructible, so nothing is registered to destroy it at exit and it
 * stays usable all through exit: another static object's destructor, or a standard stream's
 * exit hook flushing in the child of a fork, may still lock. Hence `refresh` is a spin lock
 * (`fork_refresh_lock`) and not a `std::mutex`, whose destructor is not trivial on Apple and
 * MSVC. Putting one in a union and giving the record an empty destructor, as was once done,
 * still has the record registered for destruction, its lifetime ending at exit all the same.
 *
 * `forking` counts the `fork()`s past IOv2's prepare handler and not yet at its parent
 * handler. A child holds `forking` as it was at the fork, nonzero, until the child handler
 * bumps the generation and clears it; while `forking` is nonzero, `mark` tells the child it is
 * such a child. `mark` points into the mark page made in `mark_storage` at the first fork (see
 * `make_fork_mark` in `platform/fork_backend.h`): the prepare handler writes 1, the kernel
 * clears it in the child, and the child handler writes 1 back. Where there is no such page
 * (Linux before 4.14, other systems, or a failure to make it, after which `no_mark` is true),
 * the process id is compared instead: `forker` is the process that ran the prepare handler,
 * and an id other than it means a child. A child's id may equal its parent's (forking into
 * another PID namespace, as when process 1 calls `unshare` and forks), so the id is not used
 * where there is a page.
 *
 * The mark page is part of this record, not mmap()ed apart: in header-only mode a plugin may
 * have a record of its own, and the page belongs to the plugin's image rather than taking one
 * of the process's. A module that registered the handlers is never unloaded (see
 * `copyable_mutex_fork_watch`), so the record and its page stay valid.
 * @endif
 */
struct fork_state
{
    std::atomic<unsigned> generation{0};
    std::atomic<unsigned> forking{0};
    std::atomic<long>     forker{0};
    fork_refresh_lock     refresh;
    std::atomic<std::atomic<unsigned char>*> mark{nullptr};
    std::atomic<bool>     no_mark{false};
    fork_mark_storage     mark_storage;
};
static_assert(std::is_trivially_destructible_v<fork_state>,
              "otherwise it is registered for destruction at exit, see above");

#if defined(IOV2_SHARED)
// Defined in iov2_objects.cpp and exported, so every module of the process shares one.
extern IOV2_API fork_state copyable_mutex_fork_state;
#else
inline constinit fork_state copyable_mutex_fork_state;
#endif

/**
 * @lang{ZH}
 * 取标记页里的标记，第一次调用时建立。建立失败就记下 `no_mark`，此后不再尝试，返回空指针。
 * 两个线程同时第一次 fork 时建立的是同一页，得到同一个标记。
 * @endif
 *
 * @lang{EN}
 * The mark in the mark page, made on the first call. A failure to make it sets `no_mark`, after
 * which no attempt is made and a null pointer is returned. Two threads forking for the first
 * time at once make the same page, and get the same mark.
 * @endif
 */
inline std::atomic<unsigned char>* copyable_mutex_fork_mark() noexcept
{
    auto& state = copyable_mutex_fork_state;
    auto* mark = state.mark.load(std::memory_order_acquire);
    if (mark != nullptr || state.no_mark.load(std::memory_order_relaxed))
        return mark;
    mark = make_fork_mark(state.mark_storage);
    if (mark == nullptr)
    {
        state.no_mark.store(true, std::memory_order_relaxed);
        return nullptr;
    }
    mark->store(1, std::memory_order_relaxed);
    state.mark.store(mark, std::memory_order_release);
    return mark;
}

inline void copyable_mutex_catch_up_fork() noexcept;   // defined below, used by the prepare handler

/**
 * @lang{ZH}
 * `pthread_atfork` 的 prepare 回调：记下本进程号，标记写 1，`forking` 加一。release 让别的
 * 线程读到 `forking` 不为零时也读到标记页与这个进程号，不会把自己误认作子进程。标记每次都写：
 * 绕过回调的 `clone` 之类留下的子进程里它是 0，它此后再 fork 时就得改回来。
 *
 * 先调用 `copyable_mutex_catch_up_fork`：比 IOv2 早登记的子进程回调若在 IOv2 的子进程回调
 * 执行之前又 fork，这里改写标记与进程号后，子进程就认不出自己，子进程回调的事须在此之前做完。
 * @endif
 *
 * @lang{EN}
 * The prepare handler for `pthread_atfork`: records this process's id, writes 1 to the mark
 * and bumps `forking`. The release makes another thread that reads `forking` as nonzero see
 * the mark page and this id as well, so that it never takes itself for a child. The mark is
 * written every time: in a child made around the handlers (by a bare `clone`, say) it is 0,
 * and has to be put back when that child forks in turn.
 *
 * `copyable_mutex_catch_up_fork` comes first: should a child handler registered before IOv2's
 * fork again before IOv2's has run, the mark and the id written here would keep the child from
 * knowing itself, so what the child handler does has to be done by then.
 * @endif
 */
inline void copyable_mutex_on_fork_prepare() noexcept
{
    copyable_mutex_catch_up_fork();
    auto& state = copyable_mutex_fork_state;
    state.forker.store(current_process_id(), std::memory_order_relaxed);
    if (auto* mark = copyable_mutex_fork_mark())
        mark->store(1, std::memory_order_relaxed);
    state.forking.fetch_add(1, std::memory_order_release);
}

/**
 * @lang{ZH}
 * `pthread_atfork` 的 parent 回调：`forking` 减一。用计数而不是标志：别的线程可能同时在
 * fork，glibc 调用回调时不持锁。
 *
 * 已为零时不减。信号处理函数在一次 `fork()` 的 prepare 与 parent 回调之间又 fork、其子进程从
 * 处理函数返回时，外层那次 `fork()` 的 parent 回调在这个子进程里执行，而 `forking` 已由子进程
 * 回调清零；再减就回绕，此后每次 fork 加一都回到零，它的子进程便认不出自己。
 * @endif
 *
 * @lang{EN}
 * The parent handler for `pthread_atfork`: brings `forking` down by one. A count rather than
 * a flag, since another thread may be forking at the same time; glibc holds no lock while it
 * calls the handlers.
 *
 * A zero is left alone. When a signal handler forks between the prepare and parent handlers of
 * another `fork()`, and its child returns from the signal handler, the outer `fork()` runs its
 * parent handler in that child, where the child handler has cleared `forking` already. Taking
 * one off would wrap it round, every later fork's increment would bring it back to zero, and
 * the children of those forks would not know themselves.
 * @endif
 */
inline void copyable_mutex_on_fork_parent() noexcept
{
    auto& forking = copyable_mutex_fork_state.forking;
    unsigned n = forking.load(std::memory_order_relaxed);
    while (n != 0 && !forking.compare_exchange_weak(n, n - 1, std::memory_order_relaxed)) {}
}

/**
 * @lang{ZH}
 * `pthread_atfork` 的子进程回调：此时子进程里只有调用 `fork()` 的那个线程。只加代数、
 * 放开 `refresh`、`forking` 清零、标记写回 1（孙进程靠它认出自己）；各互斥量在下一次加锁时
 * 自行重建。
 *
 * 比 IOv2 早登记的子进程回调先执行；它们加锁时已由 `copyable_mutex_catch_up_fork` 代做了
 * 这一步（`forking` 已为零），这里就不再加代数：否则刚重建、可能仍被那个回调持有的锁会又
 * 一次被判过期。
 * @endif
 *
 * @lang{EN}
 * The child handler for `pthread_atfork`, run while the child has only the thread that
 * called `fork()`. It only bumps the generation, releases `refresh`, clears `forking` and
 * writes 1 back to the mark (by which a grandchild knows itself); each mutex rebuilds itself
 * on its next lock.
 *
 * Child handlers registered before IOv2's run first; if one of them locked, that lock already
 * did this through `copyable_mutex_catch_up_fork` (`forking` is zero), and the generation is
 * not bumped again here: a lock just rebuilt, and maybe still held by that handler, would be
 * judged stale once more.
 * @endif
 */
inline void copyable_mutex_on_fork_child() noexcept
{
    auto& state = copyable_mutex_fork_state;
    if (state.forking.load(std::memory_order_relaxed) == 0)
        return;
    state.forking.store(0, std::memory_order_relaxed);
    state.generation.fetch_add(1, std::memory_order_relaxed);
    state.refresh.unlock();   // a thread that did not come along may have held it
    if (auto* mark = state.mark.load(std::memory_order_relaxed))
        mark->store(1, std::memory_order_relaxed);
}

/**
 * @lang{ZH}
 * 在 IOv2 的子进程回调执行之前的子进程里（比 IOv2 早登记的子进程回调正在加锁或 fork），先做
 * 子进程回调的事。别处什么都不做：父进程里 `forking` 不为零只说明有 fork 在进行，标记是 1（没有
 * 标记页时，进程号与 `forker` 相同）。
 * @endif
 *
 * @lang{EN}
 * In a child before IOv2's child handler has run (a child handler registered before IOv2's
 * is locking or forking), does the child handler's work first. Anywhere else it does nothing:
 * in the parent a nonzero `forking` only means a fork is under way, and the mark is 1 (with no
 * mark page, the process id is `forker`).
 * @endif
 */
inline void copyable_mutex_catch_up_fork() noexcept
{
    auto& state = copyable_mutex_fork_state;
    if (state.forking.load(std::memory_order_acquire) == 0)
        return;
    // The acquire above saw the mark page if the prepare handler it pairs with made it. Another
    // thread's may have made it, its own attempt having failed: acquire the page from there
    // too, or the mark could read as the 0 it was before that thread wrote 1.
    const auto* mark = state.mark.load(std::memory_order_acquire);
    const bool child = mark != nullptr
        ? mark->load(std::memory_order_relaxed) == 0
        : state.forker.load(std::memory_order_relaxed) != current_process_id();
    if (child)
        copyable_mutex_on_fork_child();
}

/**
 * @lang{ZH}
 * 模块载入时登记上面三个回调，每个模块一次；没有 `fork()` 的平台上后端什么都不做（见
 * `platform/fork_backend.h`）。标准允许把这类初始化推迟到首次使用，GCC 与 Clang 都在载入时
 * 进行。
 *
 * 共享库模式下各模块各登记一次。这无害：prepare 与 parent 回调成对增减 `forking`，子进程里
 * 第一个执行的子进程回调做完事后清零，其余的什么都不做；包含本头文件的模块载入后不可卸载
 * （见 `iov2_export.h`），libiov2 自己也是，登记的回调地址一直有效。header-only 模式下，登记回调的模块同样
 * 不可卸载：macOS 与 glibc 上由后端钉住（glibc 卸载模块时虽注销其回调，却不等待正在进行的
 * `fork`，见 `platform/posix/fork_backend.h`），musl 从不卸载模块。这样的插件 `dlclose` 后仍留在
 * 内存里，再以同一路径 `dlopen` 得到的仍是这一份；要载入新版本，换一个文件名。
 * @endif
 *
 * @lang{EN}
 * Registers the three handlers above when the module is loaded, once per module; on platforms
 * without `fork()` the backend does nothing (see `platform/fork_backend.h`). The standard lets
 * such an initialization be put off until first use; GCC and Clang both run it at load.
 *
 * In shared mode every module registers them once. That is harmless: the prepare and parent
 * handlers raise and lower `forking` in pairs, and in a child the first child handler to run
 * does the work and clears it, the rest doing nothing; a module that includes this header
 * cannot be unloaded (see `iov2_export.h`), nor can libiov2 itself, so the registered handlers
 * stay mapped. In
 * header-only mode a module registering the handlers cannot be unloaded either: on macOS and
 * glibc the backend pins it (glibc drops a module's handlers as it unloads it, but does not wait
 * for a `fork` under way; see `platform/posix/fork_backend.h`), and musl never unloads a module.
 * Such a plugin stays in memory after `dlclose`, and a `dlopen` of the same path gives the same
 * one again; to load a new version, give it a new file name.
 * @endif
 */
inline const int copyable_mutex_fork_watch = register_fork_handlers(
    &copyable_mutex_on_fork_prepare, &copyable_mutex_on_fork_parent, &copyable_mutex_on_fork_child);
}

namespace IOv2
{
/**
 * @lang{ZH}
 * 对拷贝与移动“透明”的互斥量。
 *
 * `std::mutex` 既不可拷贝也不可移动，任何把它作为成员的类型都会因此丢失编译器
 * 合成的拷贝/移动构造函数。本包装把这一层挡掉：它自身可拷贝、可移动，但**不搬运
 * 锁状态**——拷贝或移动只是持有一把全新的、未加锁的底层互斥量。
 *
 * 于是含有它的流类型，其可拷贝/可移动性重新由**其余成员**（如底层 iochannel、
 * cvt、device）决定，无需手写任何拷贝/移动逻辑。
 *
 * 语义上这也是正确的：互斥量保护的是“对象自身的临界区”，而非需要被复制的值；
 * 一个副本是独立的对象，理应拥有自己独立的锁。
 *
 * 底层互斥量的**形态**由模板参数 `TMutex` 决定：默认 `std::mutex`（普通形态）；
 * 传 `std::recursive_mutex` 即得到可重入形态——例如 sentry 在已被 `sync` 持有的
 * `io_mutex()` 上再次加锁时必须用递归形态，否则同一线程自锁死锁。只要 `TMutex`
 * 满足 `BasicLockable`/`Lockable`，本包装即照样满足，可直接用于 `std::lock_guard`、
 * `std::unique_lock`、`std::scoped_lock` 等。`TMutex` 提供 `lock_shared()` 一族时（如
 * `std::shared_mutex`）也照样转发，可用于 `std::shared_lock`；提供 `try_lock_for()` 等限时加锁时
 * （如 `std::timed_mutex`、`std::shared_timed_mutex`）同样转发。
 *
 * **跨 `fork()` 可用**（POSIX）：`fork()` 只把调用它的线程带进子进程，别的线程持有的锁在
 * 子进程里永远不会释放——裸用 `std::mutex` 时，子进程一加锁就永久阻塞，例如多线程程序
 * fork 后 `exec` 失败、往 `cerr` 报错。本类在子进程里第一次加锁时把这样的锁原地重建成未加锁
 * 状态，此后照常使用；子进程里没加过锁就析构时也先重建（否则 fork 时有线程在等的 libc++
 * `std::shared_mutex`、`std::timed_mutex` 析构时会永久等待已不存在的线程，例如子进程 `exit()`
 * 时的静态析构）；在比 IOv2 更早登记的 `pthread_atfork` 子进程回调里加锁也是如此（只有一种
 * 例外：没有 fork 标记页（Linux 内核早于 4.14、沙箱拒绝 `MADV_WIPEONFORK`、页大于 64 KiB 等），
 * 又 fork 进另一个 PID 命名空间、子进程号恰与父进程相同时，这样的回调里加锁不受保护）。这一切
 * 靠程序启动时登记的 `pthread_atfork` 回调；登记失败时本类不报错，此后 fork 出的子进程里与裸用
 * `TMutex` 相同。glibc 只在内存不足时登记失败；macOS 的登记表有上限
 * （`vm_page_size / 24` 项，x86_64 上 170、arm64 上 682，登记永不删除），header-only 模式下每个
 * 使用 IOv2 的模块各占一项，表被程序里别的登记占满时 IOv2 的登记也失败（返回 `ENOMEM`）。
 * 回调登记在载入该模块的那份 libc 里：经 glibc 的 `dlmopen` 载入另一链接命名空间的模块，登记进
 * 那个命名空间自己的 libc，程序 fork 时不会执行，该模块里的本类在子进程里同样与裸用 `TMutex`
 * 相同；绕过回调的 fork（裸 `clone`、`_Fork()`）也是如此。平时的代价是每次加锁多三次读；
 * 不 fork 的进程里重建从不发生，没有 `fork()` 的平台上不登记任何东西。重建只救回锁，不修复它
 * 保护的数据：持锁线程若正改到一半，子进程看到的就是半截状态（glibc 在 fork 时重置 `FILE` 的
 * 锁，取舍相同）。重建时不先析构旧的 `TMutex`（它可能正被已不存在的线程持有），因此 `TMutex`
 * 的析构不得有对象之外的副作用，例如释放它持有的堆内存：否则每个子进程里每重建一把锁就漏掉
 * 一份。
 *
 * @warning 拷贝/移动时**不会**转移锁的持有状态。请勿在锁被持有期间拷贝或移动
 *          外层对象——那本身就是对该对象的数据竞争。
 *
 * @warning **不支持持有本锁期间由同一线程调用 `fork()`**（例如在 `IOv2::sync` 圈住的一段里，
 *          或在用户的 `io_traits::swrite` 里 fork）：子进程里这个线程随后对本锁的解锁是未定义
 *          行为——与 `std::mutex` 跨 fork 相同（glibc 上子进程已不是持有者，再加锁会永久阻塞）。
 *          本类在这里只保证再加锁不阻塞；glibc + libstdc++ 上多出的解锁被忽略，libc++ 开着断言
 *          时可能 abort。
 *
 * @warning **musl 上不支持在比 IOv2 更早登记的 `pthread_atfork` 子进程回调里再 `fork()`**：musl 的
 *          内层 fork 会打乱外层回调的次序，外层的子进程此后不再重建锁，加一把 fork 时被别的线程持有的
 *          锁会永久阻塞。glibc 不受影响。
 * @endif
 *
 * @lang{EN}
 * A mutex that is "transparent" to copy and move.
 *
 * `std::mutex` is neither copyable nor movable, so any type holding one as a member
 * loses its compiler-generated copy/move constructors. This wrapper absorbs that:
 * it is itself copyable and movable, but it does **not** carry lock state -- a copy
 * or move simply holds a fresh, unlocked underlying mutex.
 *
 * As a result, an enclosing stream type's copyability/movability is decided again by
 * its **other** members (e.g. the underlying iochannel / cvt / device), with no
 * hand-written copy/move logic required.
 *
 * This is also semantically correct: the mutex protects "the object's own critical
 * section", not a value that needs copying; a copy is a distinct object and should
 * own a distinct lock.
 *
 * The **flavor** of the underlying mutex is selected by the template parameter
 * `TMutex`: it defaults to `std::mutex` (the plain flavor); passing
 * `std::recursive_mutex` yields a reentrant flavor -- required, for instance, when a
 * sentry re-locks an `io_mutex()` that a `sync` already holds, since a non-recursive
 * mutex would self-deadlock the same thread. As long as `TMutex` models
 * `BasicLockable`/`Lockable`, so does this wrapper, so it drops directly into
 * `std::lock_guard`, `std::unique_lock`, `std::scoped_lock`, etc. When `TMutex` has the
 * `lock_shared()` family (`std::shared_mutex`, say), those are forwarded too, so it works
 * with `std::shared_lock`; and so are the timed locks, `try_lock_for()` and the like, when it
 * has them (`std::timed_mutex`, `std::shared_timed_mutex`).
 *
 * **Usable across `fork()`** (POSIX): `fork()` takes only the calling thread into the child,
 * so a lock another thread held is never released there -- with a bare `std::mutex` the
 * child blocks forever on its first lock, say when a multithreaded program forks, `exec`
 * fails, and the child reports it on `cerr`. This class rebuilds such a lock, unlocked, in
 * place on the child's first lock, and it is used as usual from then on; one the child
 * destroys without locking is rebuilt first as well (a libc++ `std::shared_mutex` or
 * `std::timed_mutex` some thread was waiting on at the fork would otherwise wait forever, as
 * it is destroyed, for a thread that did not come along -- in the static destructors the
 * child runs on `exit()`, say); so it is, too, when the lock is taken in a `pthread_atfork`
 * child handler registered before IOv2's (with one exception: where there is no fork mark
 * page -- a Linux kernel older than 4.14, a sandbox refusing `MADV_WIPEONFORK`, pages larger
 * than 64 KiB and the like -- a fork into another PID namespace that gives the child its
 * parent's process id leaves a lock in such a handler unprotected). All this rests on
 * `pthread_atfork` handlers registered at program start; if registration fails, this class
 * does not report it, and in the children of later forks it behaves as a bare `TMutex`. glibc
 * fails to register only when out of memory; macOS caps its table
 * (`vm_page_size / 24` entries, 170 on x86_64 and 682 on arm64, never removed), in
 * header-only mode every module using IOv2 takes an entry, and once other registrations in
 * the program fill the table, IOv2's fails too (with `ENOMEM`). The handlers go to the libc
 * that loaded the module: a module glibc's `dlmopen` loads into another link namespace
 * registers them with that namespace's own libc, which the program's fork does not run, and
 * in the child this class in that module behaves as a bare `TMutex` as well; so does it after
 * a fork that bypasses the handlers (a bare `clone`, `_Fork()`). The everyday cost is three
 * extra loads per lock; in a process that never forks no rebuild happens, and on platforms
 * without `fork()` nothing is registered. The rebuild saves the lock only, not the data it
 * guards: if the holder was halfway through a change, the child sees it half done (glibc
 * resets the `FILE` locks at fork, with the same trade-off). The rebuild does not destroy
 * the old `TMutex` first (a thread that no longer exists may hold it), so `TMutex`'s
 * destructor must have no effect beyond the object, such as freeing heap memory it owns:
 * otherwise every rebuilt lock leaks one in every child.
 *
 * @warning Copy/move does **not** transfer lock ownership. Do not copy or move the
 *          enclosing object while the lock is held -- that is itself a data race on
 *          the object.
 *
 * @warning **Calling `fork()` from a thread that holds this lock is not supported** (inside
 *          a stretch held by `IOv2::sync`, say, or in a user's `io_traits::swrite`): that
 *          thread's later unlocks of this lock in the child are undefined behavior -- the same
 *          as `std::mutex` across fork (on glibc the child is no longer the holder, and a
 *          relock blocks forever). This class only guarantees that relocking does not block;
 *          on glibc + libstdc++ the extra unlocks are ignored, and libc++ with assertions on
 *          may abort.
 *
 * @warning **On musl, calling `fork()` again in a `pthread_atfork` child handler registered
 *          before IOv2's is not supported**: musl's inner fork upsets the order the outer one
 *          runs its handlers in, and the outer child rebuilds no lock from then on, so taking one
 *          another thread held at the fork blocks forever. glibc is not affected.
 * @endif
 */
template <typename TMutex = std::mutex>
class copyable_mutex
{
public:
    // Throws what TMutex() throws (libc++'s recursive_mutex, say, when pthread_mutex_init fails).
    // Value-initialized, as the rebuild after a fork() does it: a TMutex whose default
    // constructor is trivial would start with whatever the memory held.
    copyable_mutex() noexcept(std::is_nothrow_default_constructible_v<TMutex>)
        : m_mutex()
        , m_generation(detail::copyable_mutex_fork_state.generation.load(std::memory_order_relaxed))
    { }

    // Copy/move construct a fresh, unlocked mutex; no lock state is carried over.
    copyable_mutex(const copyable_mutex&) noexcept(std::is_nothrow_default_constructible_v<TMutex>)
        : copyable_mutex() {}
    copyable_mutex& operator=(const copyable_mutex&) noexcept { return *this; }
    copyable_mutex(copyable_mutex&&) noexcept(std::is_nothrow_default_constructible_v<TMutex>)
        : copyable_mutex() {}
    copyable_mutex& operator=(copyable_mutex&&) noexcept { return *this; }

    // A child of fork() may destroy a lock it never took, still held or waited on by threads
    // that did not come along; destroying that as it is can block forever (libc++'s
    // shared_mutex and timed_mutex wait in pthread_cond_destroy for waiters that are gone). It
    // is rebuilt first, as the first lock would; should that throw, it is destroyed as it is.
    ~copyable_mutex()
    {
        try { refresh_after_fork(); }
        catch (...) {} // NOLINT(bugprone-empty-catch)
    }

    void lock()     { refresh_after_fork(); m_mutex.lock(); }
    void unlock()   { m_mutex.unlock(); }
    bool try_lock() requires requires (TMutex& m) { m.try_lock(); }
    {
        refresh_after_fork();
        return m_mutex.try_lock();
    }
    // The timed locks take any type TMutex's do, which spares every stream header <chrono>.
    template <typename TDuration>
    bool try_lock_for(const TDuration& rel_time) requires requires (TMutex& m) { m.try_lock_for(rel_time); }
    {
        refresh_after_fork();
        return m_mutex.try_lock_for(rel_time);
    }
    template <typename TTimePoint>
    bool try_lock_until(const TTimePoint& abs_time) requires requires (TMutex& m) { m.try_lock_until(abs_time); }
    {
        refresh_after_fork();
        return m_mutex.try_lock_until(abs_time);
    }

    void lock_shared() requires requires (TMutex& m) { m.lock_shared(); }
    {
        refresh_after_fork();
        m_mutex.lock_shared();
    }
    void unlock_shared() requires requires (TMutex& m) { m.unlock_shared(); }
    {
        m_mutex.unlock_shared();
    }
    bool try_lock_shared() requires requires (TMutex& m) { m.try_lock_shared(); }
    {
        refresh_after_fork();
        return m_mutex.try_lock_shared();
    }
    template <typename TDuration>
    bool try_lock_shared_for(const TDuration& rel_time)
        requires requires (TMutex& m) { m.try_lock_shared_for(rel_time); }
    {
        refresh_after_fork();
        return m_mutex.try_lock_shared_for(rel_time);
    }
    template <typename TTimePoint>
    bool try_lock_shared_until(const TTimePoint& abs_time)
        requires requires (TMutex& m) { m.try_lock_shared_until(abs_time); }
    {
        refresh_after_fork();
        return m_mutex.try_lock_shared_until(abs_time);
    }

private:
    // In the child of a fork() the mutex may be held by a thread that did not come along;
    // the first lock there rebuilds it unlocked. Kept small so that lock() stays inlined.
    void refresh_after_fork()
    {
        const auto& fork_state = detail::copyable_mutex_fork_state;
        const unsigned gen = fork_state.generation.load(std::memory_order_relaxed);
        if (m_generation.load(std::memory_order_acquire) == gen
            && fork_state.forking.load(std::memory_order_relaxed) == 0) [[likely]]
            return;
        refresh_slow();
    }

    // A fork is under way in the parent, or this is a child whose mutex may be stale; never
    // taken in a process that has not forked.
    void refresh_slow()
    {
        auto& fork_state = detail::copyable_mutex_fork_state;
        detail::copyable_mutex_catch_up_fork();
        const unsigned gen = fork_state.generation.load(std::memory_order_relaxed);
        if (m_generation.load(std::memory_order_acquire) == gen)
            return;

        std::lock_guard guard(fork_state.refresh);
        if (m_generation.load(std::memory_order_relaxed) != gen)
        {
            std::construct_at(&m_mutex);
            m_generation.store(gen, std::memory_order_release);
        }
    }

    TMutex                m_mutex;
    std::atomic<unsigned> m_generation;
};
}
