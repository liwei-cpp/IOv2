// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file sing_temp.h
 * @lang{ZH}
 * 基于 CRTP 的单例模板，用于静态初始化期间的单例管理。
 * @endif
 * @lang{EN}
 * CRTP-based singleton template for singleton management during static initialization.
 * @endif
 */

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>
#include <type_traits>

namespace IOv2
{
/**
 * @lang{ZH}
 * 基于 CRTP（奇异递归模板模式）的单例模板基类。
 *
 * 此类设计用于在静态初始化期间（main() 之前）创建单例对象。
 * init 对象按引用计数工作（见 `init`）：只要还有 init 对象存活，单例就只有一个，不会重复
 * 构造。没有登记退出钩子的单例在最后一个 init 对象析构时析构，此后再来的 init 对象会重新构造它；
 * 进程退出时对单例做什么由派生类在构造时登记的退出钩子决定（见 `exit_hook`）。
 *
 * @tparam T 派生类类型（CRTP 模式）
 *
 * @par 示例
 * @code
 * // 定义单例类（默认：退出时析构）
 * class my_singleton_t : public some_base_class
 *                      , public sing_temp<my_singleton_t>
 * {
 *     friend sing_temp<my_singleton_t>;
 *
 * private:
 *     my_singleton_t() { ... }  // 私有构造函数
 *     ~my_singleton_t() { ... }
 * };
 *
 * // 登记退出钩子：退出时只刷新、不析构（输出流一类的单例）
 * class my_stream_t : public some_ostream_base
 *                   , public sing_temp<my_stream_t>
 * {
 *     friend sing_temp<my_stream_t>;
 *
 * private:
 *     my_stream_t()
 *         : sing_temp<my_stream_t>([](my_stream_t* p) noexcept { try { p->flush(); } catch (...) {} })
 *     {}
 *     ...
 * };
 *
 * // 在头文件中声明 inline 初始化器和引用（inline = 全程序唯一实体）
 * inline my_singleton_t::init _my_singleton_init;
 * inline my_singleton_t& my_singleton = _my_singleton_init.get();
 *
 * // 使用单例
 * my_singleton.doSomething();
 * @endcode
 * @endif
 *
 * @lang{EN}
 * CRTP (Curiously Recurring Template Pattern) based singleton template base class.
 *
 * This class is designed for creating singleton objects during static initialization
 * (before main()). Init objects are reference-counted (see `init`): while any is alive
 * there is one singleton, never constructed a second time. A singleton with no exit hook
 * registered is destroyed along with the last init object, and an init object that comes
 * afterwards constructs it anew. What happens to the singleton at process exit is decided
 * by the exit hook the derived class registers at construction (see `exit_hook`).
 *
 * @tparam T The derived class type (CRTP pattern)
 *
 * @par Example
 * @code
 * // Define the singleton class (default: destroyed at exit)
 * class my_singleton_t : public some_base_class
 *                      , public sing_temp<my_singleton_t>
 * {
 *     friend sing_temp<my_singleton_t>;
 *
 * private:
 *     my_singleton_t() { ... }  // Private constructor
 *     ~my_singleton_t() { ... }
 * };
 *
 * // Register an exit hook: flush at exit, never destroy (output-stream-like singletons)
 * class my_stream_t : public some_ostream_base
 *                   , public sing_temp<my_stream_t>
 * {
 *     friend sing_temp<my_stream_t>;
 *
 * private:
 *     my_stream_t()
 *         : sing_temp<my_stream_t>([](my_stream_t* p) noexcept { try { p->flush(); } catch (...) {} })
 *     {}
 *     ...
 * };
 *
 * // Declare inline initializer and reference in header (inline = one entity program-wide)
 * inline my_singleton_t::init _my_singleton_init;
 * inline my_singleton_t& my_singleton = _my_singleton_init.get();
 *
 * // Use the singleton
 * my_singleton.doSomething();
 * @endcode
 * @endif
 */
template <typename T>
    requires (std::is_class_v<T>)
class sing_temp
{
public:
    /**
     * @lang{ZH}
     * @brief 退出钩子的类型：以单例指针调用、不抛出的函数指针。
     *
     * 派生类通过 `sing_temp(exit_hook)` 构造函数登记它。最后一个 init 对象析构时以 `T*`
     * 调用，只调用这一次：那个 init 不把计数减回 0，此后再来的 init 对象只增减计数，`get()`
     * 拿到的仍是这个单例。钩子可以刷新单例或什么都不做，但不得析构它；需要在退出时析构的
     * 单例不登记钩子，未登记（默认构造 `sing_temp`）时 init 对象析构单例（`~T()`）。
     * 登记了钩子时，单例的存储（静态缓冲）与其持有的堆内存保持可达、由操作系统在
     * 进程结束时回收，退出后既有引用仍然有效——这正是 libstdc++ 对
     * `std::cout` 等标准流对象的处理方式，也是需要在退出阶段被其它线程继续使用的
     * 进程级单例应当采用的方式。无捕获的 `noexcept` lambda 可直接转换为本类型。
     *
     * 选用函数指针而非 `std::function`：常量初始化、平凡析构，不引入新的静态初始化 /
     * 析构顺序依赖。
     * @endif
     *
     * @lang{EN}
     * @brief Type of the exit hook: a non-throwing function pointer called with the
     * singleton pointer.
     *
     * The derived class registers it through the `sing_temp(exit_hook)` constructor. It is
     * called with a `T*` when the last init object is destroyed, and that once only: that
     * init does not take the count back to zero, an init object that comes afterwards only
     * moves the count, and its `get()` returns the same singleton. The hook may flush the
     * singleton or do nothing, but must not destroy it; a singleton that is to be destroyed
     * at exit registers no hook, and without one (default-constructed `sing_temp`) the init
     * object destroys the singleton (`~T()`). With a hook, the singleton's storage (a static
     * buffer) and the heap it owns stay reachable and are reclaimed by the operating system
     * at process end, and existing references remain valid after exit begins -- exactly how
     * libstdc++ treats `std::cout` and the other standard stream objects, and the right
     * choice for any process-wide singleton that other threads may still use during exit.
     * A captureless `noexcept` lambda converts to this type directly.
     *
     * A function pointer rather than `std::function`: constant-initialized and trivially
     * destructible, so it adds no static initialization / destruction ordering edge.
     * @endif
     */
    using exit_hook = void (*)(T*) noexcept;

    /**
     * @lang{ZH}
     * 用于管理单例生命周期的初始化器类。
     *
     * 按引用计数工作，与 `std::ios_base::Init` 相同：第一个构造的 init 对象构造单例，
     * 最后一个析构的 init 对象执行退出逻辑，其余的只增减计数。惯用法仍是在头文件里定义
     * 一个 inline init 对象；它先于包含该头文件的翻译单元里其后的静态对象初始化、晚于它们
     * 析构，因此用户另外构造的 init 对象（`static`、块作用域皆可）都落在它的生命期之内，
     * 不会重建或提前收尾正在使用的单例。登记了退出钩子时，钩子执行之后再来的 init 对象
     * 既不在单例身上重新构造一次，也不再执行钩子，只增减计数。
     *
     * @warning 共享库模式下，各模块的 `sing_temp<T>` 静态量（存储、计数）是该模块私有的。
     *          本库的标准流与 `ori_facet_buf` 只在 `libiov2.so` 里构造；消费者模块里构造
     *          它们的 init 对象会在本模块另造一份单例，`get()` 拿到的不是全局那一个。共享
     *          模式下不要自行构造这些类型的 init 对象。
     * @warning 计数从 0 起、真正构造单例的那一次假定没有并发：惯用的 inline init 对象在
     *          静态初始化期间完成它。之后在别的线程上构造 init，须与那次构造有 happens-before
     *          （互斥量、线程创建、`join` 等）：计数只负责计数，不负责发布单例。只靠计数或
     *          relaxed 标志得知单例已建好，读到的单例指针是数据竞争。
     * @warning 不支持在单例自身的构造与析构中使用它：`T` 的构造函数，以及未登记退出钩子时
     *          `T` 的析构（含其各基类的析构函数），其调用链里（直接或经别的函数）不得构造
     *          `T::init`，否则进程以 `std::abort()` 终止。前者此时尚无单例可给；后者的单例
     *          正在被析构，内层 init 析构时会再析构一次。登记了钩子时，钩子里构造 init
     *          不受此限。
     * @warning 进程退出时仍有 init 对象存活，最后一个 init 对象就不会析构，退出逻辑（钩子，
     *          或未登记钩子时的析构）不会执行。`exit()` 不析构块作用域的对象，它的调用者或仍在
     *          运行的线程持有的 init 对象都属此列；`fork()` 的子进程里，父进程别的线程当时持有
     *          的 init 对象也一直计数。靠钩子刷新的输出流可能因此丢失尚未写出的内容，有这类
     *          情形时，退出前自行 `flush()`。
     * @warning 如果派生类定义了在构造期间使用的静态成员，它们必须在 init 对象
     *          之前初始化。使用 `inline static` 可以确保这一点。
     * @endif
     *
     * @lang{EN}
     * Initializer class for managing singleton lifetime.
     *
     * Reference-counted, like `std::ios_base::Init`: the first init object constructed
     * constructs the singleton, the last one destroyed runs the exit logic, and the rest
     * only move the count. The idiom is still one inline init object defined in the
     * header; it is initialized before, and destroyed after, the statics that follow it in
     * any translation unit including that header, so an init object a user constructs on
     * top (`static` or at block scope alike) lies within its lifetime and neither rebuilds
     * nor winds up the singleton in use. With an exit hook registered, an init object that
     * comes after the hook ran neither constructs the singleton again over itself nor runs
     * the hook again; it only moves the count.
     *
     * @warning In shared-library mode each module has its own `sing_temp<T>` statics
     *          (storage and count). This library's standard streams and `ori_facet_buf` are
     *          constructed in `libiov2.so` only; constructing their init object in a
     *          consumer module builds a second singleton in that module, and `get()` returns
     *          that one, not the global one. Do not construct init objects of these types in
     *          shared mode.
     * @warning The construction that starts the count from zero, the one that builds the
     *          singleton, is assumed not to race: the idiomatic inline init object does it
     *          during static initialization. An init constructed afterwards on another thread
     *          needs a happens-before from that construction (a mutex, the thread's creation,
     *          a `join`, ...): the count counts, it does not publish the singleton. Learning
     *          of the singleton through the count or a relaxed flag alone, reading its pointer
     *          is a data race.
     * @warning The singleton cannot be used in its own construction and destruction: no
     *          `T::init` may be constructed from `T`'s constructor, nor, when no exit hook
     *          is registered, from `T`'s destruction (the destructors of its bases
     *          included), directly or through other functions; the process ends with
     *          `std::abort()` if one is. In the first there is no singleton to give yet; in
     *          the second the singleton is being destroyed, and the nested init would
     *          destroy it again as it goes. An init made in an exit hook is not affected.
     * @warning While an init object is still alive at process exit, the last init object is
     *          not destroyed and the exit logic (the hook, or the destruction without one)
     *          does not run. `exit()` destroys no block-scope object, so this includes an
     *          init object held by its caller or by a thread still running; in the child of
     *          a `fork()`, the init objects the parent's other threads held at that moment
     *          stay counted too. An output stream flushed by its hook may then lose what it
     *          has not written yet: where this can happen, `flush()` it before exiting.
     * @warning If the derived class defines static members used during construction,
     *          they must be initialized BEFORE the init object. Use `inline static`
     *          to ensure this.
     * @endif
     */
    struct init
    {
        init() noexcept
        {
            // Here, not in the class's requires-clause: T is still incomplete where it names
            // sing_temp<T> as its base, and is_abstract needs a complete type.
            static_assert(!std::is_abstract_v<T>, "sing_temp: T cannot be abstract");

            // Only the first init constructs; the others only move the count.
            //
            // An init made inside T() or inside the destruction an init runs is not
            // supported, and ends the process here rather than in a null reference or a
            // double destruction further on. Neither reads the singleton. In T() the count
            // is not 0 yet there is no singleton, as s_instance is set only after T()
            // returns. With a hook the count never falls back to 0 (see ~init), so a count
            // of 0 with the singleton still there means one with no hook is being
            // destroyed: in ~T(), or in a base's destructor after sing_temp<T> is gone, as
            // s_instance is set to null only after the whole destruction.
            if (sing_temp::s_init_count.fetch_add(1) != 0)
            {
                if (sing_temp::s_instance == nullptr)
                    std::abort();
                return;
            }
            if (sing_temp::s_instance != nullptr)
                std::abort();
            try {
                // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
                sing_temp::s_instance = ::new (sing_temp::storage()) T();
            } catch (...) {
                // sing_temp is designed for static initialization before main().
                // If T() throws, the singleton cannot be constructed and there is
                // no safe recovery path. Abort explicitly.
                std::abort();
            }
        }

        ~init()
        {
            // Only the last init runs the exit logic. Without a hook the singleton is
            // destroyed. With a hook the last init keeps its count, so the count never falls
            // back to 0: the hook runs once, and an init that comes after it, in the hook or
            // anywhere else, only moves the count above 1. The hook is read while this init
            // still holds the singleton alive.
            if (const exit_hook h = sing_temp::registered_hook(); h != nullptr) {
                // Lower the count by one unless it is 1, as one step: lowered and raised
                // again, it would pass through 0, and an init made meanwhile on another
                // thread would take that for a singleton with no hook being destroyed.
                std::size_t n = sing_temp::s_init_count.load();
                while (n != 1 && !sing_temp::s_init_count.compare_exchange_weak(n, n - 1)) {}
                if (n == 1)
                    h(sing_temp::s_instance);
            } else if (sing_temp::s_init_count.fetch_sub(1) == 1) {
                sing_temp::s_instance->~T();
                sing_temp::s_instance = nullptr;
            }
        }

        /**
         * @lang{ZH}
         * @brief 返回本 init 对象所构造的单例的引用。
         *
         * 这是取得单例的唯一途径：只有持有 init 对象才能拿到引用，而 init 对象存在
         * 即意味着单例已构造，因此不存在「尚未构造」或「已析构」的返回值。
         * 惯用法是紧跟 init 的定义写 `inline my_t& my = _my_init.get();`。
         * @return 单例的引用。
         * @endif
         *
         * @lang{EN}
         * @brief Returns a reference to the singleton this init object constructed.
         *
         * This is the only way to obtain the singleton: a reference is available only
         * through an init object, and an init object's existence means the singleton
         * has been constructed, so there is no "not yet constructed" or "already
         * destroyed" return value. The idiom is `inline my_t& my = _my_init.get();`
         * right after the init's definition.
         * @return Reference to the singleton.
         * @endif
         */
        [[nodiscard]] T& get() const noexcept
        {
            return *sing_temp::s_instance;
        }

        init(const init&) = delete;
        init& operator=(const init&) = delete;
        init(init&&) = delete;
        init& operator=(init&&) = delete;
    };

private:
    friend T;

    /**
     * @lang{ZH}
     * @brief 登记退出钩子；不给（默认的 `nullptr`）时不登记，init 对象析构时析构单例。
     *
     * 由派生类的构造函数在其初始化列表里调用；派生类的构造发生在 init 对象的构造函数
     * 内部，因此钩子一定先于 init 对象的析构登记完毕。钩子存在单例里（`m_exit_hook`），
     * 派生类的构造函数可以在类外定义、编进另一个模块（共享库）。
     *
     * @param hook 退出钩子，见 `exit_hook`；`nullptr` 表示不登记。
     * @endif
     *
     * @lang{EN}
     * @brief Registers the exit hook; without one (the default `nullptr`) none is registered,
     *        and the init object destroys the singleton.
     *
     * Called from the derived class's constructor in its initializer list; the derived
     * class is constructed inside the init object's constructor, so the hook is always
     * registered before the init object is destroyed. The hook is kept in the singleton
     * (`m_exit_hook`), so the derived class's constructor may be defined out of the class
     * and compiled into another module (a shared library).
     *
     * @param hook The exit hook, see `exit_hook`; `nullptr` registers none.
     * @endif
     */
    explicit sing_temp(exit_hook hook = nullptr) noexcept
        : m_exit_hook(hook)
    {}

    ~sing_temp() = default;

public:
    sing_temp(const sing_temp&) = delete;
    sing_temp& operator=(const sing_temp&) = delete;
    sing_temp(sing_temp&&) = delete;
    sing_temp& operator=(sing_temp&&) = delete;

private:
    /**
     * @lang{ZH}
     * @brief 已登记的退出钩子；nullptr 表示未登记。
     *
     * 存在单例里，不是静态量：写它的 `sing_temp(exit_hook)` 随派生类的构造函数编进那个
     * 构造函数所在的模块，读它的 init 编进构造 init 的模块。静态量每模块一份时（ELF 上以
     * `-fvisibility-ms-compat` 或 hidden 编译，或 `RTLD_LOCAL` 载入的插件；Windows 的每个
     * DLL），二者不是同一个变量，构造函数在共享库里类外定义的单例就被当作没有钩子而析构。
     * 经 `s_instance` 读，两边看到的是同一个对象。
     * @endif
     *
     * @lang{EN}
     * @brief The registered exit hook; nullptr when none is registered.
     *
     * Kept in the singleton, not in a static: `sing_temp(exit_hook)`, which writes it, is
     * compiled along with the derived class's constructor into that constructor's module,
     * and the init that reads it into the module constructing the init. Where each module has
     * statics of its own (on ELF built with `-fvisibility-ms-compat` or hidden, or a plugin
     * loaded with `RTLD_LOCAL`; every DLL on Windows), the two were different variables, and a
     * singleton whose constructor was defined out of the class in a shared library was taken
     * for one with no hook and destroyed. Read through `s_instance`, both see the one object.
     * @endif
     */
    exit_hook m_exit_hook;

    // The singleton's hook. Read only by ~init, while the init still holds the singleton
    // alive: never in the singleton's own destruction.
    [[nodiscard]] static exit_hook registered_hook() noexcept
    {
        return static_cast<const sing_temp&>(*s_instance).m_exit_hook;
    }

    /**
     * @lang{ZH}
     * @brief 指向单例对象的规范指针。
     *
     * 该指针由构造单例的 placement-new 表达式产出并在此保存；对单例的所有访问都
     * 经由它，因此无需 std::launder。其值在构造前为 nullptr；未登记退出钩子时
     * 析构后亦为 nullptr，登记了钩子时 init 不清空它。
     *
     * 它只是 `T*`，不需要 `T` 完整，因此直接是本类的静态数据成员（存储则要借 `storage_of`）。
     * @endif
     *
     * @lang{EN}
     * @brief The canonical pointer to the singleton object.
     *
     * The pointer is produced and stored by the placement-new that constructs the
     * singleton; every access goes through it, so std::launder is never needed. Its
     * value is nullptr before construction, and after destruction when no exit hook
     * is registered; with a hook, init leaves it untouched.
     *
     * It is a mere `T*` and needs no complete `T`, so it is a static data member of this
     * class directly (the storage needs `storage_of`).
     * @endif
     */
    inline static constinit T* s_instance = nullptr;

    /**
     * @lang{ZH}
     * @brief 存活的 init 对象个数。
     *
     * 常量初始化，任何 init 运行之前即已就绪；原子的，因为 main 之后 init 可能在任意线程上
     * 来去——原子只保证计数正确，不发布单例（见 `init` 的 `@warning`）。登记了钩子时，执行
     * 钩子的最后一个 init 不把它减回 0（见 `~init`），此后它不再低于 1：计数为 0 而单例还在，
     * 就只能是未登记钩子的单例正在析构。
     *
     * 每个 `T` 的状态——单例指针、计数、存储——全是静态数据成员（退出钩子在单例里），
     * 链接时按同一套规则解析：要么全进程一份，要么每个模块一份。函数内静态量的可见性跟着
     * 所在的内联函数走，`-fvisibility-inlines-hidden`（Xcode 的默认设置）下每个模块各一份，
     * 静态数据成员却不受它影响；两者混用时，主程序与插件共用单例指针而各有计数，插件里最后
     * 一个 init 会析构主程序还在用的单例。
     * @endif
     *
     * @lang{EN}
     * @brief How many init objects are alive.
     *
     * Constant-initialized, so it is ready before any init runs; atomic, since an init may
     * come and go on any thread after main -- which keeps the count right, and publishes no
     * singleton (see the `@warning`s of `init`). With a hook, the last init, which runs it,
     * does not take the count back to 0 (see `~init`), and from then on the count stays at 1
     * or above: a count of 0 with the singleton still there can only be a singleton with no
     * hook being destroyed.
     *
     * Every piece of state a `T` has -- the singleton pointer, the count, the storage -- is a
     * static data member (the exit hook is in the singleton), so the linker resolves them all
     * by the same rules: one per process, or one per module. A function-local static goes by
     * the visibility of its inline function, one per module under `-fvisibility-inlines-hidden`
     * (Xcode's default), while a static data member is untouched by that switch; with the two
     * mixed, a program and a plugin shared the singleton pointer but kept a count each, and
     * the plugin's last init destroyed the singleton the program still used.
     * @endif
     */
    inline static constinit std::atomic<std::size_t> s_init_count{0};

    /**
     * @lang{ZH}
     * 单例的原始、正确对齐的存储，是 `storage_of<T>` 的静态数据成员。
     *
     * `sizeof(T)` / `alignas(T)` 要求 `T` 完整，而 CRTP 下 `sing_temp<T>` 实例化时 `T` 尚不
     * 完整，因此它不能是本类的静态数据成员：成员模板 `storage_of<T>` 直到 `storage()` 被调用
     * 才实例化，那时 `T` 已完整。它仍是静态数据成员，与 `s_instance` 同进同退（见
     * `s_init_count`）。
     * @endif
     *
     * @lang{EN}
     * The raw, correctly-aligned storage for the singleton, a static data member of
     * `storage_of<T>`.
     *
     * `sizeof(T)` / `alignas(T)` need a complete `T`, while under CRTP `T` is still
     * incomplete when `sing_temp<T>` is instantiated, so the storage cannot be a static data
     * member of this class: the member template `storage_of<T>` is not instantiated until
     * `storage()` is called, by which time `T` is complete. It is still a static data member,
     * and goes with `s_instance` (see `s_init_count`).
     * @endif
     */
    template <typename U>
    struct storage_of
    {
        alignas(U) inline static constinit std::array<std::byte, sizeof(U)> buf{};
    };

    /**
     * @lang{ZH}
     * 获取单例的存储（见 `storage_of`）。仅用作 placement-new 的目标；对象本身一律通过
     * `s_instance` 访问。
     *
     * @return 指向存储首字节的指针
     * @endif
     *
     * @lang{EN}
     * Get the storage for the singleton (see `storage_of`). Used only as the placement-new
     * target; the object itself is always accessed through `s_instance`.
     *
     * @return Pointer to the first byte of the storage
     * @endif
     */
    [[nodiscard]] static void* storage() noexcept
    {
        return storage_of<T>::buf.data();
    }
};
}
