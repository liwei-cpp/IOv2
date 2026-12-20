// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

#include <IOv2/common/sing_temp.h>

#include <gtest/gtest.h>

#include <atomic>
#include <csignal>
#include <cstdio>
#include <latch>
#include <optional>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <vector>
#if __has_include(<unistd.h>)
#include <unistd.h>
#endif

using namespace IOv2;

namespace
{
class singleton_probe : public sing_temp<singleton_probe>
{
    friend sing_temp<singleton_probe>;

public:
    static inline int constructions = 0;
    static inline int destructions = 0;

    [[nodiscard]] int value() const noexcept { return 42; }

private:
    singleton_probe() { ++constructions; }
    ~singleton_probe() { ++destructions; }
};

static_assert(!std::is_copy_constructible_v<singleton_probe>);
static_assert(!std::is_move_constructible_v<singleton_probe>);
static_assert(!std::is_copy_constructible_v<singleton_probe::init>);
static_assert(!std::is_move_constructible_v<singleton_probe::init>);

// Registers an exit hook that only flushes: the shape of the standard stream objects.
// The hook is a captureless lambda, converted to sing_temp::exit_hook.
class flushing_probe : public sing_temp<flushing_probe>
{
    friend sing_temp<flushing_probe>;

public:
    static inline int destructions = 0;
    static inline int flushes = 0;

    void flush() { ++flushes; }

private:
    flushing_probe()
        : sing_temp<flushing_probe>([](flushing_probe* p) noexcept { p->flush(); })
    {}
    ~flushing_probe() { ++destructions; }
};

// The hook's exception-swallowing is the hook's own business, but the exit path must
// survive it: a throwing flush() must neither escape ~init nor destroy the object.
class throwing_probe : public sing_temp<throwing_probe>
{
    friend sing_temp<throwing_probe>;

public:
    static inline int destructions = 0;
    static inline int flushes = 0;

    void flush()
    {
        ++flushes;
        throw std::runtime_error("flush failed");
    }

private:
    throwing_probe()
        : sing_temp<throwing_probe>([](throwing_probe* p) noexcept {
              try { p->flush(); } catch (...) {}
          })
    {}
    ~throwing_probe() { ++destructions; }
};
}

TEST(SingTemp, InitOwnsExactlyOneLifecycle)
{
    EXPECT_EQ(singleton_probe::constructions, 0);
    EXPECT_EQ(singleton_probe::destructions, 0);

    {
        singleton_probe::init lifetime;
        singleton_probe& observed = lifetime.get();

        EXPECT_EQ(&lifetime.get(), &observed);
        EXPECT_EQ(observed.value(), 42);
        EXPECT_EQ(singleton_probe::constructions, 1);
        EXPECT_EQ(singleton_probe::destructions, 0);
    }

    EXPECT_EQ(singleton_probe::constructions, 1);
    EXPECT_EQ(singleton_probe::destructions, 1);
}

TEST(SingTemp, ExitHookReplacesDestruction)
{
    flushing_probe* observed = nullptr;
    {
        flushing_probe::init lifetime;
        observed = &lifetime.get();

        EXPECT_EQ(flushing_probe::flushes, 0);
        EXPECT_EQ(flushing_probe::destructions, 0);
    }

    // The hook ran once and the object was not destroyed: it lives in static
    // storage and is still usable through the reference taken earlier -- exactly
    // what std::cout guarantees after exit begins.
    EXPECT_EQ(flushing_probe::flushes, 1);
    EXPECT_EQ(flushing_probe::destructions, 0);
    observed->flush();
    EXPECT_EQ(flushing_probe::flushes, 2);
}

TEST(SingTemp, ExitHookSurvivesAThrowingFlush)
{
    throwing_probe* observed = nullptr;
    {
        throwing_probe::init lifetime;
        observed = &lifetime.get();
    }

    EXPECT_EQ(throwing_probe::flushes, 1);
    EXPECT_EQ(throwing_probe::destructions, 0);
    EXPECT_THROW(observed->flush(), std::runtime_error);   // still alive, still throwing
    EXPECT_EQ(throwing_probe::flushes, 2);
}

namespace
{
// Each test below gets a type of its own: the count and the storage are per type, and
// one process runs every test.
template <int Tag>
class counted_probe : public sing_temp<counted_probe<Tag>>
{
    friend sing_temp<counted_probe<Tag>>;

public:
    // [[maybe_unused]]: clang 23 reports these as set but not used although the tests
    // read them through each instantiation (llvm/llvm-project#231652).
    [[maybe_unused]] static inline int constructions = 0;
    [[maybe_unused]] static inline int destructions = 0;
    int state = 0;

private:
    counted_probe() { ++constructions; }
    ~counted_probe() { ++destructions; }
};

template <int Tag>
class hooked_probe : public sing_temp<hooked_probe<Tag>>
{
    friend sing_temp<hooked_probe<Tag>>;

public:
    // [[maybe_unused]]: as in counted_probe (llvm/llvm-project#231652).
    [[maybe_unused]] static inline int constructions = 0;
    [[maybe_unused]] static inline int destructions = 0;
    [[maybe_unused]] static inline int flushes = 0;
    int state = 0;

private:
    hooked_probe()
        : sing_temp<hooked_probe<Tag>>([](hooked_probe* p) noexcept { p->flush(); })
    {
        ++constructions;
    }
    ~hooked_probe() { ++destructions; }
    void flush() noexcept { ++flushes; }
};
}

// The std::ios_base::Init idiom: an init constructed while another is alive used to
// placement-new the singleton again over the live one (its state reset, what it owned
// leaked) and, on going away, to destroy it under the first init's feet.
TEST(SingTemp, ASecondInitNeitherRebuildsNorWindsUpTheSingleton)
{
    using probe = counted_probe<1>;
    probe::init first;
    first.get().state = 7;
    {
        probe::init second;
        EXPECT_EQ(&second.get(), &first.get());
        EXPECT_EQ(probe::constructions, 1);
        EXPECT_EQ(second.get().state, 7);
    }
    EXPECT_EQ(probe::destructions, 0);
    EXPECT_EQ(first.get().state, 7);
}

// The exit logic belongs to whichever init goes last, not to the one that came first.
TEST(SingTemp, TheLastInitToGoRunsTheExitHook)
{
    using probe = hooked_probe<1>;
    std::optional<probe::init> first(std::in_place);
    std::optional<probe::init> second(std::in_place);
    first.reset();
    EXPECT_EQ(probe::flushes, 0);
    second.reset();
    EXPECT_EQ(probe::flushes, 1);
    EXPECT_EQ(probe::destructions, 0);
}

// The hook runs once and leaves the singleton alive: an init that comes after the count
// fell to zero, during exit say, neither constructs it again over itself nor runs the hook
// again, however often it happens.
TEST(SingTemp, AnInitAfterTheHookOnlyMovesTheCount)
{
    using probe = hooked_probe<2>;
    probe* observed = nullptr;
    {
        probe::init first;
        observed = &first.get();
        observed->state = 7;
    }
    EXPECT_EQ(probe::flushes, 1);
    for (int round = 0; round < 2; ++round)
    {
        probe::init late;
        EXPECT_EQ(&late.get(), observed);
        EXPECT_EQ(late.get().state, 7);
    }
    EXPECT_EQ(probe::constructions, 1);
    EXPECT_EQ(probe::destructions, 0);
    EXPECT_EQ(probe::flushes, 1);
}

// Without a hook the last init destroys the singleton, and the next one starts afresh.
TEST(SingTemp, AnInitAfterTheSingletonWasDestroyedConstructsItAgain)
{
    using probe = counted_probe<2>;
    { probe::init first; first.get().state = 7; }
    EXPECT_EQ(probe::destructions, 1);
    {
        probe::init again;
        EXPECT_EQ(probe::constructions, 2);
        EXPECT_EQ(again.get().state, 0);
    }
    EXPECT_EQ(probe::destructions, 2);
}

namespace
{
// A hook that pins the singleton with an init of its own, as a flush helper would.
class self_using_hook_probe : public sing_temp<self_using_hook_probe>
{
    friend sing_temp<self_using_hook_probe>;

public:
    static inline int hooks = 0;
    static inline int destructions = 0;

private:
    self_using_hook_probe()
        : sing_temp<self_using_hook_probe>([](self_using_hook_probe*) noexcept {
              ++hooks;
              const init pin;
              (void)pin.get();
          })
    {}
    ~self_using_hook_probe() { ++destructions; }
};
}

// An init made in the exit hook is allowed: it neither rebuilds the singleton nor runs the
// hook again as it goes, nor does any init after it.
TEST(SingTemp, AnInitMadeInTheExitHookDoesNotRunItAgain)
{
    using probe = self_using_hook_probe;
    probe* observed = nullptr;
    {
        probe::init first;
        observed = &first.get();
    }
    EXPECT_EQ(probe::hooks, 1);
    {
        probe::init late;
        EXPECT_EQ(&late.get(), observed);
    }
    EXPECT_EQ(probe::hooks, 1);
    EXPECT_EQ(probe::destructions, 0);
}

// Inits come and go on several threads while the one that built the singleton goes away:
// whichever goes last runs the hook, exactly once. The count never passes through 0 on the
// way, or an init made meanwhile would take it for a destruction in progress and abort.
TEST(SingTemp, InitsOnManyThreadsRunTheExitHookOnce)
{
    using probe = hooked_probe<3>;
    std::optional<probe::init> first(std::in_place);
    probe* const observed = &first->get();

    constexpr int threads = 8;
    constexpr int rounds = 2000;
    std::latch start(threads + 1);
    std::atomic<int> wrong{0};
    std::vector<std::thread> workers;
    workers.reserve(threads);
    for (int i = 0; i < threads; ++i)
        workers.emplace_back([&] {
            start.arrive_and_wait();
            for (int r = 0; r < rounds; ++r)
            {
                const probe::init pin;
                if (&pin.get() != observed)
                    wrong.fetch_add(1);
            }
        });
    start.arrive_and_wait();
    first.reset();
    for (auto& t : workers)
        t.join();

    EXPECT_EQ(wrong.load(), 0);
    EXPECT_EQ(probe::constructions, 1);
    EXPECT_EQ(probe::destructions, 0);
    EXPECT_EQ(probe::flushes, 1);
}

#if GTEST_HAS_DEATH_TEST
namespace
{
// The death tests' SIGABRT handler says so, and the death is told from a crash, or from a
// singleton used in its own construction or destruction that let the init through.
void say_abort_on_abort()
{
    std::signal(SIGABRT, [](int) {
        // Flushed: the UCRT buffers stderr redirected to a file.
        std::fputs("sing_temp test: abort\n", stderr);
        std::fflush(stderr);
#if __has_include(<unistd.h>)
        // Where it can, the child ends by exec rather than by the signal: valgrind checks a
        // process for leaks as it ends, an exec runs no exit check. false fails, as
        // EXPECT_DEATH wants; if it cannot run, abort() goes on.
        ::execlp("false", "false", static_cast<char*>(nullptr));  // NOLINT(cppcoreguidelines-pro-type-vararg)
#endif
    });
}

// A singleton that registers no hook and, being destroyed, goes through a function that
// pins it with an init of its own, as a logger's helper would. Only the first destruction
// does, so before the init refused it the singleton was destroyed twice and the process
// went on.
class self_using_on_destruction : public sing_temp<self_using_on_destruction>
{
    friend sing_temp<self_using_on_destruction>;

public:
    static inline bool used = false;

    static void use()
    {
        const init pin;
        (void)pin.get();
    }

private:
    self_using_on_destruction() = default;
    ~self_using_on_destruction()
    {
        if (!used)
        {
            used = true;
            use();
        }
    }
};

void destroy_a_singleton_that_uses_itself()
{
    say_abort_on_abort();
    const self_using_on_destruction::init lifetime;
}

// A singleton whose constructor goes through a function that pins it with an init of its
// own. Before the init refused it, that init gave a reference bound to null.
class self_using_on_construction : public sing_temp<self_using_on_construction>
{
    friend sing_temp<self_using_on_construction>;

public:
    static void use()
    {
        const init pin;
        (void)pin.get();
    }

private:
    self_using_on_construction() { use(); }
    ~self_using_on_construction() = default;
};

void construct_a_singleton_that_uses_itself()
{
    say_abort_on_abort();
    const self_using_on_construction::init lifetime;
}

// sing_temp as the last base, as in the header's example, so the other base is destroyed
// after it: an init made in that base's destructor once read the hook out of the
// sing_temp<T> subobject already destroyed (MSan: use-of-uninitialized-value).
struct base_using_the_singleton
{
    ~base_using_the_singleton();
};

class self_using_in_base_destruction : public base_using_the_singleton
                                     , public sing_temp<self_using_in_base_destruction>
{
    friend sing_temp<self_using_in_base_destruction>;

private:
    self_using_in_base_destruction() = default;
    ~self_using_in_base_destruction() = default;
};

base_using_the_singleton::~base_using_the_singleton()
{
    const self_using_in_base_destruction::init pin;
    (void)pin.get();
}

void destroy_a_singleton_whose_base_uses_it()
{
    say_abort_on_abort();
    const self_using_in_base_destruction::init lifetime;
}
}

// Neither is supported: the init made inside ~T() or T() ends the process.
TEST(SingTempDeathTest, AnInitMadeInTheSingletonsDestructorEndsTheProcess)
{
    EXPECT_DEATH(destroy_a_singleton_that_uses_itself(), "sing_temp test: abort");
}

TEST(SingTempDeathTest, AnInitMadeInTheSingletonsConstructorEndsTheProcess)
{
    EXPECT_DEATH(construct_a_singleton_that_uses_itself(), "sing_temp test: abort");
}

// Nor in the destructor of a base destroyed after sing_temp<T>.
TEST(SingTempDeathTest, AnInitMadeInABaseDestructorEndsTheProcess)
{
    EXPECT_DEATH(destroy_a_singleton_whose_base_uses_it(), "sing_temp test: abort");
}
#endif
