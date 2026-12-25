// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

#include <IOv2/common/copyable_mutex.h>

#include <support/platform_macros.h>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <concepts>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <shared_mutex>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#if IOV2_TEST_LINUX_GLIBC || IOV2_TEST_MACOS
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#if IOV2_TEST_LINUX_GLIBC
#include <sched.h>
#endif

using namespace IOv2;

// ---------------------------------------------------------------------------
// 1. copyable_mutex 自身的特殊成员特性：可拷贝、可移动，且 move 为 noexcept
// ---------------------------------------------------------------------------
static_assert(std::is_default_constructible_v<copyable_mutex<>>);
static_assert(std::is_copy_constructible_v<copyable_mutex<>>);
static_assert(std::is_copy_assignable_v<copyable_mutex<>>);
static_assert(std::is_move_constructible_v<copyable_mutex<>>);
static_assert(std::is_move_assignable_v<copyable_mutex<>>);
static_assert(std::is_nothrow_copy_constructible_v<copyable_mutex<>>);
static_assert(std::is_nothrow_move_constructible_v<copyable_mutex<>>);

// 递归形态同样保持“拷贝/移动透明”，其可拷贝/可移动性不受底层 recursive_mutex 影响。
// 是否 noexcept 随 recursive_mutex 的默认构造：libc++ 的会抛（pthread_mutex_init 失败时）。
static_assert(std::is_copy_constructible_v<copyable_mutex<std::recursive_mutex>>);
static_assert(std::is_move_constructible_v<copyable_mutex<std::recursive_mutex>>);
static_assert(std::is_nothrow_copy_constructible_v<copyable_mutex<std::recursive_mutex>>
              == std::is_nothrow_default_constructible_v<std::recursive_mutex>);
static_assert(std::is_nothrow_move_constructible_v<copyable_mutex<std::recursive_mutex>>
              == std::is_nothrow_default_constructible_v<std::recursive_mutex>);

// ---------------------------------------------------------------------------
// 2. 对拷贝性/移动性的“透明”传播：外层类型的可拷贝/可移动性由**其它成员**决定，
//    而不再被 mutex 成员一票否决。这正是引入 copyable_mutex 的核心目的。
// ---------------------------------------------------------------------------
namespace
{
    struct MoveOnlyHolder
    {
        std::unique_ptr<int> p;
        copyable_mutex<>     m;
    };

    struct CopyableHolder
    {
        int              x;
        copyable_mutex<> m;
    };

    // 对比基线：直接内嵌 std::mutex 会让外层既不可拷贝也不可移动。
    struct RawMutexHolder
    {
        int        x;
        std::mutex m;
    };
}

static_assert(std::is_move_constructible_v<MoveOnlyHolder>);
static_assert(!std::is_copy_constructible_v<MoveOnlyHolder>);

static_assert(std::is_copy_constructible_v<CopyableHolder>);
static_assert(std::is_move_constructible_v<CopyableHolder>);

static_assert(!std::is_copy_constructible_v<RawMutexHolder>);
static_assert(!std::is_move_constructible_v<RawMutexHolder>);

// 包装只在 TMutex 有 try_lock() 时才有：只满足 BasicLockable 的 TMutex 包出来的也只是
// BasicLockable，std::scoped_lock 多把锁、std::try_lock 等不会选中它再在头文件里出错。
namespace
{
    struct basic_lockable_only
    {
        void lock() {}
        void unlock() {}
    };

    template <typename M>
    concept has_try_lock = requires (M& m) { m.try_lock(); };
}

static_assert(!has_try_lock<copyable_mutex<basic_lockable_only>>);
static_assert(has_try_lock<copyable_mutex<>>);
static_assert(has_try_lock<copyable_mutex<std::recursive_mutex>>);

// 限时加锁同样只在 TMutex 有时才有。
namespace
{
    template <typename M>
    concept has_timed_locks = requires (M& m, std::chrono::milliseconds d, std::chrono::steady_clock::time_point t)
    { { m.try_lock_for(d) } -> std::same_as<bool>; { m.try_lock_until(t) } -> std::same_as<bool>; };

    template <typename M>
    concept has_shared_timed_locks = requires (M& m, std::chrono::milliseconds d, std::chrono::steady_clock::time_point t)
    { { m.try_lock_shared_for(d) } -> std::same_as<bool>; { m.try_lock_shared_until(t) } -> std::same_as<bool>; };
}

static_assert(!has_timed_locks<copyable_mutex<>>);
static_assert(!has_timed_locks<copyable_mutex<std::shared_mutex>>);
static_assert(has_timed_locks<copyable_mutex<std::timed_mutex>>);
static_assert(has_timed_locks<copyable_mutex<std::recursive_timed_mutex>>);
static_assert(has_timed_locks<copyable_mutex<std::shared_timed_mutex>>);
static_assert(!has_shared_timed_locks<copyable_mutex<std::timed_mutex>>);
static_assert(!has_shared_timed_locks<copyable_mutex<std::shared_mutex>>);
static_assert(has_shared_timed_locks<copyable_mutex<std::shared_timed_mutex>>);

// 默认构造会抛的 TMutex（如 boost::mutex 抛 thread_resource_error）：包装的三个构造照实不是
// noexcept，抛出的异常传到调用方，而不是 std::terminate。
namespace
{
    struct throwing_mutex
    {
        static inline bool fail = false;
        throwing_mutex()
        {
            if (fail)
                throw std::runtime_error("throwing_mutex");
        }
        void lock() {}
        void unlock() {}
    };
}

static_assert(!std::is_nothrow_default_constructible_v<copyable_mutex<throwing_mutex>>);
static_assert(!std::is_nothrow_copy_constructible_v<copyable_mutex<throwing_mutex>>);
static_assert(!std::is_nothrow_move_constructible_v<copyable_mutex<throwing_mutex>>);
static_assert(std::is_nothrow_copy_assignable_v<copyable_mutex<throwing_mutex>>);
static_assert(std::is_nothrow_move_assignable_v<copyable_mutex<throwing_mutex>>);

TEST(CopyableMutex, AThrowingMutexConstructorReachesTheCaller)
{
    throwing_mutex::fail = false;
    copyable_mutex<throwing_mutex> m;
    throwing_mutex::fail = true;
    EXPECT_THROW(copyable_mutex<throwing_mutex>{}, std::runtime_error);
    EXPECT_THROW(copyable_mutex<throwing_mutex>{m}, std::runtime_error);
    EXPECT_THROW(copyable_mutex<throwing_mutex>{std::move(m)}, std::runtime_error);
    throwing_mutex::fail = false;
}

// 默认构造平凡的 TMutex：包装对它值初始化，在用过的内存上构造也从未加锁状态开始。此前是默认
// 初始化，读到的是内存里原有的内容。
namespace
{
    struct trivial_mutex
    {
        int state;
        void lock() { state = 1; }
        void unlock() { state = 0; }
        bool try_lock() { return state == 0 && (state = 1) == 1; }
    };
    static_assert(std::is_trivially_default_constructible_v<trivial_mutex>);
}

TEST(CopyableMutex, ATrivialMutexStartsUnlockedInUsedMemory)
{
    using mutex_type = copyable_mutex<trivial_mutex>;
    alignas(mutex_type) unsigned char memory[sizeof(mutex_type)];
    const auto starts_unlocked = [&memory](auto&&... args) {
        std::memset(memory, 0xFF, sizeof(memory));
        auto* const m = ::new (static_cast<void*>(memory)) mutex_type(std::forward<decltype(args)>(args)...);
        const bool res = m->try_lock();
        std::destroy_at(m);
        return res;
    };

    mutex_type other;
    EXPECT_TRUE(starts_unlocked());
    EXPECT_TRUE(starts_unlocked(std::as_const(other)));
    EXPECT_TRUE(starts_unlocked(std::move(other)));
}

// fork 记录平凡析构，退出时不登记析构：退出途中加锁读到的记录仍在生存期内（第十一轮问题 1）。
static_assert(std::is_trivially_destructible_v<detail::fork_state>);
static_assert(std::is_trivially_destructible_v<detail::fork_refresh_lock>);

TEST(CopyableMutex, Traits)
{
    // 所有断言均为编译期 static_assert；能编译通过即已验证。
    SUCCEED();
}

// ---------------------------------------------------------------------------
// 3. BasicLockable / Lockable 行为：lock / unlock / try_lock 语义正确。
//
// “已加锁时 try_lock 失败”这一条必须由另一个线程来观察：对调用线程已持有的
// 非递归 mutex 调用 try_lock 是未定义行为（[thread.mutex.requirements.mutex]），
// 而 copyable_mutex::try_lock() 直接转发给底层 mutex。libstdc++ 自己的
// 30_threads/mutex/try_lock/2.cc 起一个线程也正是为此。
// ---------------------------------------------------------------------------
namespace
{
    bool try_lock_from_another_thread(copyable_mutex<>& m)
    {
        bool acquired = false;
        // 必须在同一线程解锁：由非持有线程 unlock 同样是未定义行为。
        std::thread t([&]
        {
            acquired = m.try_lock();
            if (acquired)
                m.unlock();
        });
        t.join();
        return acquired;
    }
}

TEST(CopyableMutex, Lockable)
{
    copyable_mutex<> m;

    // 空闲时可 try_lock 成功；持有期间另一线程再试则失败（非递归）。
    EXPECT_TRUE(m.try_lock());
    EXPECT_FALSE(try_lock_from_another_thread(m));
    m.unlock();

    // 解锁后可再次获取。
    EXPECT_TRUE(m.try_lock());
    m.unlock();

    // 可直接用于 std::lock_guard。
    {
        std::lock_guard g(m);
        EXPECT_FALSE(try_lock_from_another_thread(m));
    }
    // 离开作用域后已解锁。
    EXPECT_TRUE(m.try_lock());
    m.unlock();
}

// ---------------------------------------------------------------------------
// 3b. 递归形态 copyable_mutex<std::recursive_mutex>：同一线程可重入加锁，
//     这是 sentry 在 sync() 已持有 io_mutex() 时再次加锁不自锁死的前提。
// ---------------------------------------------------------------------------
TEST(CopyableMutex, Recursive)
{
    copyable_mutex<std::recursive_mutex> m;

    // 同一线程可重复获取递归锁，须逐次解锁。
    m.lock();
    EXPECT_TRUE(m.try_lock());     // 同线程重入成功（非递归会失败）
    m.lock();
    m.unlock();
    m.unlock();
    m.unlock();

    // 全部释放后再次可用。
    EXPECT_TRUE(m.try_lock());
    m.unlock();

    // 可直接用于 std::lock_guard，且与手动加锁在同线程内可叠加。
    {
        std::lock_guard g(m);
        EXPECT_TRUE(m.try_lock());  // 同线程重入
        m.unlock();
    }
}

// ---------------------------------------------------------------------------
// 4. 拷贝/移动**不搬运锁状态**：副本/移动目标持有一把全新的、独立且未加锁的锁。
// ---------------------------------------------------------------------------
TEST(CopyableMutex, CopyConstructionYieldsFreshMutex)
{
    // 拷贝构造：源已加锁，副本仍应是独立且未加锁的。
    copyable_mutex<> a;
    a.lock();
    copyable_mutex<> b = a;         // copy ctor -> 全新未加锁 mutex
    EXPECT_TRUE(b.try_lock());     // 与 a 相互独立
    b.unlock();
    a.unlock();
}

TEST(CopyableMutex, MoveConstructionYieldsFreshMutex)
{
    // 移动构造：目标应是全新未加锁的锁。
    copyable_mutex<> c;
    copyable_mutex<> d = std::move(c);
    EXPECT_TRUE(d.try_lock());
    d.unlock();
}

TEST(CopyableMutex, CopyAssignmentYieldsFreshMutex)
{
    // 拷贝赋值：不转移锁状态，目标保持可用。
    copyable_mutex<> e, f;
    e.lock();
    f = e;                         // copy assign -> no-op wrt lock state
    EXPECT_TRUE(f.try_lock());
    f.unlock();
    e.unlock();
}

TEST(CopyableMutex, MoveAssignmentYieldsFreshMutex)
{
    // 移动赋值：同样不转移锁状态。
    copyable_mutex<> g, h;
    h = std::move(g);
    EXPECT_TRUE(h.try_lock());
    h.unlock();
}

// ---------------------------------------------------------------------------
// 5. 真实互斥：多线程在锁保护下累加非原子计数器，最终值必须精确无丢失更新。
// ---------------------------------------------------------------------------
TEST(CopyableMutex, MutualExclusion)
{
    copyable_mutex<>   m;
    long long          counter    = 0;          // 故意用非原子类型
    const int          kThreads   = 8;
    const long long    kPerThread = 50000;

    std::vector<std::thread> threads;
    threads.reserve(kThreads);
    for (int t = 0; t < kThreads; ++t)
    {
        threads.emplace_back([&]
        {
            for (long long i = 0; i < kPerThread; ++i)
            {
                std::lock_guard guard(m);
                ++counter;
            }
        });
    }
    for (auto& th : threads)
        th.join();

    EXPECT_EQ(counter, static_cast<long long>(kThreads) * kPerThread);
}

// fork 记录的重建锁是自旋锁，同样要真正互斥。线程数取得比本机核数多，等待的线程要靠让出
// 处理器让持锁线程跑完。
TEST(CopyableMutex, TheForkRecordsRebuildLockExcludes)
{
    detail::fork_refresh_lock lock;
    long long       counter    = 0;
    const int       kThreads   = 8;
    const long long kPerThread = 20000;

    std::vector<std::thread> threads;
    threads.reserve(kThreads);
    for (int t = 0; t < kThreads; ++t)
    {
        threads.emplace_back([&]
        {
            for (long long i = 0; i < kPerThread; ++i)
            {
                std::lock_guard guard(lock);
                ++counter;
            }
        });
    }
    for (auto& th : threads)
        th.join();

    EXPECT_EQ(counter, static_cast<long long>(kThreads) * kPerThread);
}

// ---------------------------------------------------------------------------
// 6. 含 copyable_mutex 的外层类型可被实际拷贝/移动后仍正常工作。
// ---------------------------------------------------------------------------
TEST(CopyableMutex, EnclosingTypeCopy)
{
    CopyableHolder src{42, {}};

    // 拷贝：值成员被复制；锁成员为一把独立的新锁。
    CopyableHolder copy = src;
    EXPECT_EQ(copy.x, 42);
    EXPECT_TRUE(copy.m.try_lock());
    copy.m.unlock();
    // 源的锁与副本的锁相互独立。
    src.m.lock();
    EXPECT_TRUE(copy.m.try_lock());
    copy.m.unlock();
    src.m.unlock();
}

TEST(CopyableMutex, EnclosingTypeMove)
{
    // 移动：仅可移动的外层类型也应能移动。
    MoveOnlyHolder mo{std::make_unique<int>(7), {}};
    MoveOnlyHolder moved = std::move(mo);
    ASSERT_NE(moved.p, nullptr);
    EXPECT_EQ(*moved.p, 7);
    EXPECT_TRUE(moved.m.try_lock());
    moved.m.unlock();
}

// ---------------------------------------------------------------------------
// 7. 共享形态：TMutex 有 lock_shared() 一族时照样转发，可用于 std::shared_lock。
// ---------------------------------------------------------------------------
TEST(CopyableMutex, SharedFlavorForwardsTheSharedLocks)
{
    copyable_mutex<std::shared_mutex> m;
    {
        std::shared_lock a(m);
        EXPECT_TRUE(m.try_lock_shared());   // readers share it
        m.unlock_shared();
        EXPECT_FALSE(m.try_lock());         // a writer has to wait
    }
    EXPECT_TRUE(m.try_lock());
    m.unlock();
}

// TMutex 有限时加锁时照样转发，可用于 std::unique_lock、std::shared_lock 的限时构造。
TEST(CopyableMutex, TimedFlavorForwardsTheTimedLocks)
{
    using namespace std::chrono_literals;
    // Runs f in another thread, as the one holding a lock may not ask for it again.
    const auto elsewhere = [](auto f) {
        bool res = false;
        std::thread([&] { res = f(); }).join();
        return res;
    };

    copyable_mutex<std::timed_mutex> m;
    {
        const std::unique_lock lock(m, 1s);
        ASSERT_TRUE(lock.owns_lock());
        EXPECT_FALSE(elsewhere([&] { return m.try_lock_for(1ms); }));
        EXPECT_FALSE(elsewhere([&] { return m.try_lock_until(std::chrono::steady_clock::now() + 1ms); }));
    }
    EXPECT_TRUE(m.try_lock_until(std::chrono::steady_clock::now() + 1s));
    m.unlock();

    copyable_mutex<std::shared_timed_mutex> s;
    {
        const std::shared_lock lock(s, 1s);
        ASSERT_TRUE(lock.owns_lock());
        EXPECT_FALSE(elsewhere([&] { return s.try_lock_for(1ms); }));   // a writer has to wait
        EXPECT_TRUE(elsewhere([&] {                                     // readers share it
            const std::shared_lock other(s, std::chrono::steady_clock::now() + 1s);
            return other.owns_lock();
        }));
    }
    EXPECT_TRUE(s.try_lock_for(1s));
    EXPECT_FALSE(elsewhere([&] { return s.try_lock_shared_for(1ms); }));
    s.unlock();
}

// ---------------------------------------------------------------------------
// 8. 跨 fork()：fork 时另一线程持有的锁，在子进程里仍能加锁。fork() 只把调用它的线程
//    带进子进程，裸 std::mutex 在子进程里会永久阻塞（多线程程序 fork 后 exec 失败、
//    往 cerr 报错即是这一形态）。子进程是裸 fork（检查的正是 fork 本身），只看它是否
//    在时限内经管道回报；卡住的子进程被杀掉，不会拖住整个测试。子进程以 exec
//    /bin/true 结束，不 _exit：valgrind 在 _exit 时把 fork 时别的线程拥有的内存报成
//    泄漏，exec 则不做退出检查，而子进程里的访问错误在发生时就已报出。
// ---------------------------------------------------------------------------
#if IOV2_TEST_LINUX_GLIBC || IOV2_TEST_MACOS
namespace
{
    // Forks; the child runs `in_child` and, if it returns true, writes one byte back.
    // True when that byte arrived within `timeout_ms`.
    template <typename F>
    bool child_gets_through(F in_child, int timeout_ms = 5000)
    {
        int fds[2];
        if (::pipe(fds) != 0)
            return false;
        const pid_t pid = ::fork();
        if (pid == 0)
        {
            ::close(fds[0]);
            const char ok = 'k';
            if (in_child())
                (void)!::write(fds[1], &ok, 1);
            ::execl("/bin/true", "true", static_cast<char*>(nullptr));
            ::_exit(127);
        }
        ::close(fds[1]);
        pollfd p{fds[0], POLLIN, 0};
        char c = 0;
        const bool got = pid > 0 && ::poll(&p, 1, timeout_ms) == 1 && ::read(fds[0], &c, 1) == 1;
        if (pid > 0 && !got)
            ::kill(pid, SIGKILL);
        if (pid > 0)
            ::waitpid(pid, nullptr, 0);
        ::close(fds[0]);
        return got;
    }

    // Runs `body` while another thread holds `m` through `lock` / `unlock`.
    template <typename M, typename Lock, typename Unlock, typename F>
    void while_another_thread_holds(M& m, Lock lock, Unlock unlock, F body)
    {
        std::atomic<bool> held{false}, release{false};
        std::thread t([&] {
            lock(m);
            held = true;
            while (!release)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            unlock(m);
        });
        while (!held)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        body();
        release = true;
        t.join();
    }

    template <typename M>
    void check_exclusive_held_across_fork()
    {
        M m;
        while_another_thread_holds(m, [](M& x) { x.lock(); }, [](M& x) { x.unlock(); }, [&] {
            EXPECT_TRUE(child_gets_through([&] {
                m.lock();
                m.unlock();
                if (!m.try_lock())
                    return false;
                m.unlock();
                return true;
            }));
        });
    }
}
#endif

TEST(CopyableMutex, ALockAnotherThreadHeldAtForkIsUsableInTheChild)
{
#if IOV2_TEST_LINUX_GLIBC || IOV2_TEST_MACOS
    {
        SCOPED_TRACE("std::mutex");
        check_exclusive_held_across_fork<copyable_mutex<std::mutex>>();
    }
    {
        SCOPED_TRACE("std::recursive_mutex");
        check_exclusive_held_across_fork<copyable_mutex<std::recursive_mutex>>();
    }
    {
        SCOPED_TRACE("std::shared_mutex");
        check_exclusive_held_across_fork<copyable_mutex<std::shared_mutex>>();
    }
#else
    GTEST_SKIP() << "needs fork()";
#endif
}

// 限时加锁也是子进程里的第一次加锁，同样先重建：否则等到超时，加不上。
TEST(CopyableMutex, ATimedLockAnotherThreadHeldAtForkIsUsableInTheChild)
{
#if IOV2_TEST_LINUX_GLIBC || IOV2_TEST_MACOS
    using mutex_type = copyable_mutex<std::shared_timed_mutex>;
    const auto check = [](auto take) {
        mutex_type m;
        while_another_thread_holds(m, [](auto& x) { x.lock(); }, [](auto& x) { x.unlock(); }, [&] {
            EXPECT_TRUE(child_gets_through([&] { return take(m); }));
        });
    };
    constexpr std::chrono::milliseconds wait{100};
    check([=](mutex_type& m) { return m.try_lock_for(wait); });
    check([=](mutex_type& m) { return m.try_lock_until(std::chrono::steady_clock::now() + wait); });
    check([=](mutex_type& m) { return m.try_lock_shared_for(wait); });
    check([=](mutex_type& m) { return m.try_lock_shared_until(std::chrono::steady_clock::now() + wait); });
#else
    GTEST_SKIP() << "needs fork()";
#endif
}

// fork 时别的线程正持有重建锁（它正在重建某个互斥量）：子进程回调须放开它，子进程里重建
// 过期的锁才不会自旋到超时。
TEST(CopyableMutex, ARebuildLockAnotherThreadHeldAtForkIsReleasedInTheChild)
{
#if IOV2_TEST_LINUX_GLIBC || IOV2_TEST_MACOS
    copyable_mutex<std::mutex> m;
    auto& refresh = detail::copyable_mutex_fork_state.refresh;
    while_another_thread_holds(refresh, [](auto& r) { r.lock(); }, [](auto& r) { r.unlock(); }, [&] {
        while_another_thread_holds(m, [](auto& x) { x.lock(); }, [](auto& x) { x.unlock(); }, [&] {
            EXPECT_TRUE(child_gets_through([&] {
                m.lock();
                m.unlock();
                return true;
            }));
        });
    });
#else
    GTEST_SKIP() << "needs fork()";
#endif
}

TEST(CopyableMutex, ASharedLockAnotherThreadHeldAtForkLetsTheChildWrite)
{
#if IOV2_TEST_LINUX_GLIBC || IOV2_TEST_MACOS
    copyable_mutex<std::shared_mutex> m;
    while_another_thread_holds(m, [](auto& x) { x.lock_shared(); }, [](auto& x) { x.unlock_shared(); }, [&] {
        EXPECT_TRUE(child_gets_through([&] {
            std::lock_guard g(m);
            return true;
        }));
    });
#else
    GTEST_SKIP() << "needs fork()";
#endif
}

// The parent's own lock is untouched by the fork: still held by the other thread, free
// once it lets go.
TEST(CopyableMutex, AForkLeavesTheParentsLockAlone)
{
#if IOV2_TEST_LINUX_GLIBC || IOV2_TEST_MACOS
    copyable_mutex<std::mutex> m;
    while_another_thread_holds(m, [](auto& x) { x.lock(); }, [](auto& x) { x.unlock(); }, [&] {
        EXPECT_TRUE(child_gets_through([] { return true; }));
        EXPECT_FALSE(m.try_lock());
    });
    EXPECT_TRUE(m.try_lock());
    m.unlock();
#else
    GTEST_SKIP() << "needs fork()";
#endif
}

// A signal handler forks between the prepare and parent handlers of another fork(), and its
// child returns into that one, whose parent handler then runs in the child after the child
// handler. The handlers are called in that order here, in a child of their own. `forking` wrapped
// round, and each later fork brought it back to zero, so its child saw no fork and kept the
// parent's other threads' locks held.
TEST(CopyableMutex, AParentHandlerRunAfterTheChildHandlerLeavesNoForkPending)
{
#if IOV2_TEST_LINUX_GLIBC || IOV2_TEST_MACOS
    EXPECT_TRUE(child_gets_through([] {
        detail::copyable_mutex_on_fork_prepare();
        detail::copyable_mutex_on_fork_child();
        detail::copyable_mutex_on_fork_parent();
        return detail::copyable_mutex_fork_state.forking.load() == 0;
    }));
#else
    GTEST_SKIP() << "needs fork()";
#endif
}

// A lock the child destroys without taking it, held by another thread at the fork while a
// third waits in lock(): the child's copy still records both. Destroyed as it was, a libc++
// shared_mutex or timed_mutex blocks forever in pthread_cond_destroy (glibc waits there for
// the waiter, which the child does not have); the static destructors a child runs on exit()
// come this way. libstdc++'s shared_mutex is a pthread rwlock and never blocked here.
#if IOV2_TEST_LINUX_GLIBC || IOV2_TEST_MACOS
namespace
{
    template <typename M, typename Lock, typename Unlock>
    void check_destroyed_in_the_child(Lock lock, Unlock unlock)
    {
        std::optional<M> m(std::in_place);
        std::thread waiter;
        while_another_thread_holds(*m, lock, unlock, [&] {
            waiter = std::thread([&] {
                m->lock();
                m->unlock();
            });
            // No way to see the waiter blocked; given too little time, the case passes anyway.
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            EXPECT_TRUE(child_gets_through([&] {
                m.reset();
                return true;
            }));
        });
        waiter.join();
    }
}
#endif

TEST(CopyableMutex, ALockTheChildDestroysWithoutTakingItDoesNotBlock)
{
#if IOV2_TEST_LINUX_GLIBC || IOV2_TEST_MACOS
    {
        SCOPED_TRACE("std::shared_mutex, held shared");
        check_destroyed_in_the_child<copyable_mutex<std::shared_mutex>>(
            [](auto& x) { x.lock_shared(); }, [](auto& x) { x.unlock_shared(); });
    }
    {
        SCOPED_TRACE("std::timed_mutex");
        check_destroyed_in_the_child<copyable_mutex<std::timed_mutex>>(
            [](auto& x) { x.lock(); }, [](auto& x) { x.unlock(); });
    }
    {
        SCOPED_TRACE("std::mutex");
        check_destroyed_in_the_child<copyable_mutex<std::mutex>>(
            [](auto& x) { x.lock(); }, [](auto& x) { x.unlock(); });
    }
#else
    GTEST_SKIP() << "needs fork()";
#endif
}

// ---------------------------------------------------------------------------
// 9. 比 IOv2 早登记的 atfork 子进程回调先于 IOv2 的执行，此时子进程的代数还没加一。在其中加
//    fork 时别的线程持有的锁，或者在孙进程里加一把过期的锁、而子进程里别的线程 fork 时正持有
//    重建用的 refresh，都不应阻塞。优先级 101 的构造函数先于普通的静态初始化执行，IOv2 的登记
//    也在其中；只在 Linux glibc 上做，macOS 上构造函数的优先级没有保证。共享库模式下 libiov2
//    先于程序的一切构造函数登记，造不出更早的回调，跳过。
// ---------------------------------------------------------------------------
#if IOV2_TEST_LINUX_GLIBC && !defined(IOV2_SHARED)
namespace
{
    // What the early child handler locks; while null it does nothing.
    copyable_mutex<std::mutex>* g_early_lock = nullptr;
    // Written by the handler in a child, read there; the parent's copies stay false.
    bool g_early_saw_a_fork_pending = false;
    bool g_early_locked = false;
    // Whether the handler forks, once, before it locks.
    bool g_early_forks = false;

    void early_child_handler()
    {
        if (g_early_lock == nullptr)
            return;
        // Nonzero only until IOv2's child handler has run, so this handler ran first.
        g_early_saw_a_fork_pending = detail::copyable_mutex_fork_state.forking.load() != 0;
        if (g_early_forks)
        {
            g_early_forks = false;
            const pid_t pid = ::fork();
            if (pid == 0)
            {
                // Not a plain _exit: Valgrind would check this process for leaks, and find what
                // belongs to the threads that did not come along.
                ::execl("/bin/true", "true", static_cast<char*>(nullptr));
                ::_exit(127);
            }
            ::waitpid(pid, nullptr, 0);
        }
        g_early_lock->lock();
        g_early_lock->unlock();
        g_early_locked = true;
    }

    __attribute__((constructor(101))) void register_early_child_handler()
    {
        ::pthread_atfork(nullptr, nullptr, &early_child_handler);
    }

    // Whether this libc lets a child handler fork. Before 2.36 (and on 2.34, 2.35 without the
    // backport for BZ #24595: Ubuntu 22.04's, say) glibc holds its handler lock while it runs
    // the handlers of a multithreaded program, and a fork in a child handler takes it again
    // and blocks, IOv2 or not. Asked in a child, with a thread of its own, through a handler
    // registered there.
    bool a_child_handler_can_fork()
    {
        return child_gets_through([] {
            static bool forked = false;
            std::thread([] { ::pause(); }).detach();
            ::pthread_atfork(nullptr, nullptr, [] {
                if (forked)
                    return;
                forked = true;
                const pid_t pid = ::fork();
                if (pid == 0)
                {
                    ::execl("/bin/true", "true", static_cast<char*>(nullptr));
                    ::_exit(127);
                }
                ::waitpid(pid, nullptr, 0);
            });
            return child_gets_through([] { return true; }, 2000);
        }, 3000);
    }

    // Points the early child handler at `m` for the scope.
    class early_lock_scope
    {
    public:
        explicit early_lock_scope(copyable_mutex<std::mutex>& m) { g_early_lock = &m; }
        early_lock_scope(const early_lock_scope&) = delete;
        early_lock_scope& operator=(const early_lock_scope&) = delete;
        ~early_lock_scope() { g_early_lock = nullptr; }
    };
}
#endif

TEST(CopyableMutex, AChildHandlerRegisteredBeforeIOv2sTakesALockAnotherThreadHeld)
{
#if IOV2_TEST_LINUX_GLIBC && !defined(IOV2_SHARED)
    copyable_mutex<std::mutex> m;
    const early_lock_scope scope(m);
    ASSERT_TRUE(child_gets_through([] { return g_early_saw_a_fork_pending; }))
        << "the early child handler has to run before IOv2's";
    while_another_thread_holds(m, [](auto& x) { x.lock(); }, [](auto& x) { x.unlock(); }, [&] {
        EXPECT_TRUE(child_gets_through([] { return g_early_locked; }));
    });
#else
    GTEST_SKIP() << "needs fork(), glibc's constructor priorities and header-only mode";
#endif
}

// That fork's prepare handler writes the mark and the process id the child knows itself by.
TEST(CopyableMutex, AnEarlyChildHandlerThatForksFirstTakesALockAnotherThreadHeld)
{
#if IOV2_TEST_LINUX_GLIBC && !defined(IOV2_SHARED)
    if (!a_child_handler_can_fork())
        GTEST_SKIP() << "this glibc blocks a fork in a child handler of a multithreaded program";
    copyable_mutex<std::mutex> m;
    const early_lock_scope scope(m);
    while_another_thread_holds(m, [](auto& x) { x.lock(); }, [](auto& x) { x.unlock(); }, [&] {
        g_early_forks = true;
        EXPECT_TRUE(child_gets_through([] { return g_early_saw_a_fork_pending && g_early_locked; }));
        g_early_forks = false;
    });
#else
    GTEST_SKIP() << "needs fork(), glibc's constructor priorities and header-only mode";
#endif
}

// `m` is never locked in the child, so it is stale there and in the grandchild alike. The
// child waits less than the parent does, so that a stuck grandchild is killed, not orphaned.
TEST(CopyableMutex, AnEarlyChildHandlerInAGrandchildGetsPastARebuildUnderWayAtFork)
{
#if IOV2_TEST_LINUX_GLIBC && !defined(IOV2_SHARED)
    copyable_mutex<std::mutex> m;
    EXPECT_TRUE(child_gets_through([&] {
        const early_lock_scope scope(m);
        auto& refresh = detail::copyable_mutex_fork_state.refresh;
        bool got = false;
        while_another_thread_holds(refresh, [](auto& r) { r.lock(); }, [](auto& r) { r.unlock(); }, [&] {
            got = child_gets_through([] { return g_early_saw_a_fork_pending && g_early_locked; });
        });
        return got;
    }, 10000));
#else
    GTEST_SKIP() << "needs fork(), glibc's constructor priorities and header-only mode";
#endif
}

// ---------------------------------------------------------------------------
// 10. fork 进另一个 PID 命名空间时，子进程号可能与父进程相同：1 号进程 unshare(CLONE_NEWPID)
//     后 fork，子进程是新命名空间里的 1 号。早先 IOv2 以"进程号与 prepare 回调记下的不同"认出
//     还没跑 IOv2 子进程回调的子进程，在这里认不出，第 9 节的早登记回调就卡在别的线程持有的锁上。
//     现在 Linux 上以 MADV_WIPEONFORK 的标记页来认。测试先进新的用户与 PID 命名空间，在其 1 号
//     进程里起持锁的线程、再进一层 PID 命名空间后 fork（unshare(CLONE_NEWPID) 之后内核不许再起
//     线程）；造不出这样的环境（不许非特权用户命名空间）就跳过。
// ---------------------------------------------------------------------------
#if IOV2_TEST_LINUX_GLIBC && !defined(IOV2_SHARED)
namespace
{
    // In a child, enters a user and a PID namespace and forks process 1 of it, which runs
    // `in_pid1`. True when `in_pid1` returned true within `timeout_ms`.
    template <typename F>
    bool in_a_process_1(F in_pid1, int timeout_ms)
    {
        return child_gets_through([&] {
            if (::unshare(CLONE_NEWUSER | CLONE_NEWPID) != 0)
                return false;
            return child_gets_through([&] { return ::getpid() == 1 && in_pid1(); }, timeout_ms - 1000);
        }, timeout_ms);
    }

    // In process 1 of a PID namespace: enters another, so that the next child is process 1 of
    // that one, and forks it as child_gets_through does.
    template <typename F>
    bool fork_a_child_with_the_same_id(F in_child, int timeout_ms)
    {
        return ::unshare(CLONE_NEWPID) == 0
            && child_gets_through([&] { return ::getpid() == 1 && in_child(); }, timeout_ms);
    }
}
#endif

TEST(CopyableMutex, AnEarlyChildHandlerTakesALockAnotherThreadHeldWhenTheChildHasItsParentsId)
{
#if IOV2_TEST_LINUX_GLIBC && !defined(IOV2_SHARED)
    if (!in_a_process_1([] { return fork_a_child_with_the_same_id([] { return true; }, 3000); }, 5000))
        GTEST_SKIP() << "cannot enter user and PID namespaces here";
    // Only the mark page tells such a child apart; without one (a kernel before 4.14, a sandbox
    // refusing MADV_WIPEONFORK, pages larger than the storage) this is the documented exception.
    if (detail::copyable_mutex_fork_mark() == nullptr)
        GTEST_SKIP() << "no fork mark page here";

    copyable_mutex<std::mutex> m;
    EXPECT_TRUE(in_a_process_1([&] {
        const early_lock_scope scope(m);
        bool got = false;
        while_another_thread_holds(m, [](auto& x) { x.lock(); }, [](auto& x) { x.unlock(); }, [&] {
            got = fork_a_child_with_the_same_id([] { return g_early_saw_a_fork_pending && g_early_locked; }, 3000);
        });
        return got;
    }, 10000));
#else
    GTEST_SKIP() << "needs fork(), glibc's constructor priorities and header-only mode";
#endif
}
