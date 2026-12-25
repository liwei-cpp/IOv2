// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file lru_cache.h
 * @lang{ZH}
 * 简单的 LRU（最近最少使用）缓存实现。
 * @endif
 * @lang{EN}
 * Simple LRU (Least Recently Used) cache implementation.
 * @endif
 */

#pragma once

#include <IOv2/common/metafunctions.h>

#include <concepts>
#include <cstddef>
#include <exception>
#include <functional>
#include <iterator>
#include <list>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace IOv2
{
/**
 * @lang{ZH}
 * 简单的最近最少使用（LRU）缓存，供本库内部使用。
 *
 * 当缓存达到容量上限时，最久未被访问的项将被驱逐。
 * get() 和 put() 操作的平均时间复杂度为 O(1)。
 *
 * @tparam TK 键类型，必须可复制，且满足 `unordered_key`：哈希与 `==` 不抛出，结果分别就是
 *            `std::size_t` 与 `bool`
 * @tparam TV 值类型，必须是可复制的对象类型（不能是引用）
 * @tparam Capacity 缓存的最大容量
 *
 * @note 此类不是线程安全的。
 *
 * @note 不等于自身的键（如 `double` 的 NaN）不缓存：`put()` 什么也不做，`try_put()` 返回 false。
 *       这样的键存进去也查不到。键的 `==` 还须对其余的值是等价关系，哈希须与 `==` 一致。
 *
 * @note 被驱逐的值与 `put()` 替换下来的旧值，析构时可以调用本缓存的成员：它们在调用返回、缓存
 *       恢复一致之后才析构。替换时旧值移出项外，项里那份在赋值中析构，因此值的移动须转走其资源；
 *       只能拷贝的值移出后项里仍是一份完整的旧值，它在赋值中析构时调用本缓存，同下文一样被拒。
 *       除此之外，本缓存的成员函数运行期间不得再调用本缓存，缓存会查出来：
 *       在其中运行的用户代码（键与值的拷贝、移动、赋值，哈希，`==`，驱逐时键的析构，插入失败回滚时
 *       新项的析构）调用 `get()`、`put()`、`try_put()`，这次调用抛 `std::logic_error`，什么也不改。
 *       缓存析构、移动构造、移动赋值期间其中析构的项调用本缓存，同样被拒。调用出自析构函数或不抛出
 *       的哈希、`==` 时，异常若未在其中接住便逃出它们，进程终止。在本缓存的调用期间析构或移动它，
 *       进程终止（`std::terminate`）；自移动赋值除外，它什么也不改。
 *
 * @par 示例
 * @code
 * lru_cache<std::string, int, 100> cache;
 * cache.put("key1", 42);
 * if (auto val = cache.get("key1")) {
 *     // 对于小类型，val 是 std::optional<int>
 *     std::cout << *val << std::endl;
 * }
 * @endcode
 * @endif
 *
 * @lang{EN}
 * A simple Least Recently Used (LRU) cache, for this library's own use.
 *
 * When the cache reaches capacity, the least recently accessed item is evicted.
 * Both get() and put() operations have O(1) average time complexity.
 *
 * @tparam TK Key type, must be copyable and satisfy `unordered_key`: its hash and `==` do not
 *            throw, and yield `std::size_t` and `bool` themselves
 * @tparam TV Value type, must be a copyable object type (not a reference)
 * @tparam Capacity Maximum number of items to store
 *
 * @note This class is NOT thread-safe.
 *
 * @note A key unequal to itself (a `double` NaN, say) is not cached: `put()` does nothing and
 *       `try_put()` returns false. Such a key could not be found once in. A key's `==` must be
 *       an equivalence relation on the other values as well, and its hash agree with `==`.
 *
 * @note An evicted value, and an old value `put()` replaces, may call this cache's members as
 *       they are destroyed: that comes once the call has returned and the cache is whole again.
 *       A replaced old value is moved out of the item, and what the move leaves there is
 *       destroyed in the assignment, so a value's move must take its resources along: one that
 *       can only be copied leaves a whole old value in the item, and that calling this cache as
 *       it is destroyed in the assignment is refused like the calls below.
 *       Otherwise this cache may not be called while one of its member functions runs, and it
 *       finds out: user code run inside one (copying, moving or assigning a key or a value,
 *       hashing, `==`, destroying a key as it is evicted, destroying a new item as a failed insert
 *       is rolled back) that calls `get()`, `put()` or `try_put()` has that call throw
 *       `std::logic_error`, changing nothing. So is a call from an item destroyed while the cache
 *       is destroyed, move constructed or move assigned. Made from a destructor, or from the hash
 *       or `==`, which do not throw, the call's exception leaves them unless caught there, and
 *       ends the process. Destroying or moving this cache while one of its calls runs ends the
 *       process (`std::terminate`); a self-move assignment excepted, which changes nothing.
 *
 * @par Example
 * @code
 * lru_cache<std::string, int, 100> cache;
 * cache.put("key1", 42);
 * if (auto val = cache.get("key1")) {
 *     // For small types, val is std::optional<int>
 *     std::cout << *val << std::endl;
 * }
 * @endcode
 * @endif
 */
template <unordered_key TK, std::copy_constructible TV, std::size_t Capacity>
    requires std::copy_constructible<TK>  // Key is stored twice: in the list and as the map key
             && std::is_object_v<TV>      // copy_constructible admits int&; get() returns a const TV*
class lru_cache
{
    static_assert(Capacity > 0, "Capacity must be greater than 0");

    using list_type = std::list<std::pair<TK, TV>>;
    // std::equal_to<> is the == unordered_key checks; std::equal_to<TK> may be specialized.
    using map_type  = std::unordered_map<TK, typename list_type::iterator, std::hash<TK>, std::equal_to<>>;

public:
    using key_param_type = std::conditional_t<is_small_type_v<TK>, TK, const TK&>;
    using val_param_type = std::conditional_t<is_small_type_v<TV>, TV, const TV&>;
    using return_type = std::conditional_t<is_small_type_v<TV>, std::optional<TV>, const TV*>;

    lru_cache() = default;
    lru_cache(const lru_cache&) = delete;
    lru_cache& operator=(const lru_cache&) = delete;
    // The members are built empty before val is touched: MSVC STL allocates in their default
    // constructors, and a failure there leaves val intact. Swapping then allocates nothing and
    // keeps the map's iterators into the list valid.
    lru_cache(lru_cache&& val)
        noexcept(std::is_nothrow_default_constructible_v<list_type> &&
                 std::is_nothrow_default_constructible_v<map_type> &&
                 std::is_nothrow_swappable_v<list_type> &&
                 std::is_nothrow_swappable_v<map_type>)
    {
        const busy_scope busy_val(val, std::nothrow);
        m_cache_map.swap(val.m_cache_map);
        m_cache_list.swap(val.m_cache_list);
    }

    // Defaulted, a self-move on libstdc++ would empty the list and keep the map's iterators.
    // The items this cache held are destroyed inside, with both caches busy.
    lru_cache& operator=(lru_cache&& val)
        noexcept(std::is_nothrow_move_assignable_v<list_type> &&
                 std::is_nothrow_move_assignable_v<map_type>)
    {
        if (this == &val)
            return *this;
        const busy_scope busy_this(*this, std::nothrow);
        const busy_scope busy_val(val, std::nothrow);
        m_cache_map = std::move(val.m_cache_map);
        m_cache_list = std::move(val.m_cache_list);
        return *this;
    }

    // Left busy, so an item whose destructor calls this cache ends the process rather than reach
    // containers being destroyed. Destroyed while one of its calls runs -- from user code inside
    // it -- the cache would have that call go on in freed memory: that ends the process too.
    ~lru_cache()
    {
        if (m_busy)
            std::terminate();
        m_busy = true;
    }

    /**
     * @lang{ZH}
     * 获取缓存中的值。
     *
     * 如果键存在，该项将被标记为最近使用（移动到缓存前端）。
     *
     * @param key 要查找的键
     * @return 对于小类型返回 std::optional<TV>，对于大类型返回 const TV*；
     *         如果键不存在，返回空 optional 或 nullptr
     *
     * @warning 对于大类型（is_small_type_v<TV> == false），返回的指针指向内部存储。
     *          后续调用 put() 或 try_put() 可能导致该指针失效（当缓存驱逐该项时）。
     *          如需长期持有值，请立即拷贝：
     *          @code
     *          if (auto* p = cache.get(key)) {
     *              TV copy = *p;  // 立即拷贝
     *              // 现在可以安全地调用其他 cache 操作
     *          }
     *          @endcode
     *          `put()` 替换该项的值时就地赋值，指针仍有效，指向新值。
     * @throw std::logic_error 在本缓存的另一次调用期间被调用（见类说明）。
     * @note 对于小类型，复制值抛出时异常照样传出。这时该项已被标为最近使用：失败的 `get()` 也
     *       改变了驱逐次序。
     * @endif
     *
     * @lang{EN}
     * Get a value from the cache.
     *
     * If the key exists, the item is marked as recently used (moved to front).
     *
     * @param key The key to look up
     * @return std::optional<TV> for small types, const TV* for large types;
     *         returns empty optional or nullptr if key not found
     *
     * @warning For large types (is_small_type_v<TV> == false), the returned pointer
     *          points to internal storage. Subsequent calls to put() or try_put()
     *          may invalidate this pointer (when the cache evicts this item).
     *          If you need to hold the value long-term, copy it immediately:
     *          @code
     *          if (auto* p = cache.get(key)) {
     *              TV copy = *p;  // Copy immediately
     *              // Now safe to call other cache operations
     *          }
     *          @endcode
     *          `put()` replacing the item's value assigns it in place: the pointer stays valid,
     *          and points to the new value.
     * @throw std::logic_error If called while another call on this cache runs (see the class).
     * @note For small types, an exception from copying the value propagates. The item has been
     *       marked as recently used by then: a `get()` that fails has changed the eviction
     *       order too.
     * @endif
     */
    [[nodiscard]] return_type get(key_param_type key)
    {
        const busy_scope busy(*this);
        auto m_it = m_cache_map.find(key);
        if (m_it == m_cache_map.end())
        {
            if constexpr (is_small_type_v<TV>)
            {
                return std::optional<TV>{};
            }
            else
            {
                return nullptr;
            }
        }

        auto l_it = m_it->second;
        m_cache_list.splice(m_cache_list.begin(), m_cache_list, l_it);

        if constexpr (is_small_type_v<TV>)
        {
            return m_it->second->second;
        }
        else
        {
            return std::addressof(m_it->second->second);
        }
    }

    /**
     * @lang{ZH}
     * 尝试将键值对放入缓存（不更新已存在的值）。
     *
     * 如果键已存在，仅将其标记为最近使用，不更新值。
     * 如果键不存在，插入新项；如果缓存已满，驱逐最久未使用的项。
     *
     * @param key 键
     * @param value 值
     * @return 如果插入了新项返回 true；键已存在，或键不等于自身（不缓存，见类说明）时返回 false
     * @note 插入新项时若抛出异常（拷贝或移动键与值、分配内存），新项不会留在缓存里，缓存仍一致且
     *       不超过容量；缓存已满时，最久未使用的项可能已被驱逐。
     * @throw std::logic_error 在本缓存的另一次调用期间被调用（见类说明）。
     * @endif
     *
     * @lang{EN}
     * Try to put a key-value pair into the cache (without updating existing values).
     *
     * If the key already exists, only marks it as recently used without updating the value.
     * If the key doesn't exist, inserts a new item; evicts the LRU item if cache is full.
     *
     * @param key The key
     * @param value The value
     * @return true if a new item was inserted; false if the key already existed, or is unequal
     *         to itself (not cached; see the class)
     * @note If inserting a new item throws (copying or moving the key or value, allocating), the
     *       item is not left in the cache, which stays consistent and within its capacity; when the cache
     *       was full, the least recently used item may have been evicted.
     * @throw std::logic_error If called while another call on this cache runs (see the class).
     * @endif
     */
    [[nodiscard]] bool try_put(key_param_type key, val_param_type value)
    {
        // The evicted item is destroyed last, the cache whole again and no longer busy (see
        // evict_lru): declared before busy, it outlives it. Optional, as the MSVC STL allocates in
        // a list's default constructor, and most puts evict nothing.
        std::optional<list_type> evicted;
        const busy_scope busy(*this);
        auto m_it = m_cache_map.find(key);

        if (m_it != m_cache_map.end())
        {
            auto l_it = m_it->second;
            m_cache_list.splice(m_cache_list.begin(), m_cache_list, l_it);
            return false;
        }
        // A key unequal to itself (a NaN) could never be found again, nor evicted: not cached.
        if (!(key == key))
            return false;

        reserve_while_empty();
        // The new item is copied in first, as value may refer to the item about to be evicted;
        // the eviction comes inside the try, so an allocation failing there changes nothing.
        m_cache_list.emplace_front(key, value);
        const auto l_it = m_cache_list.begin();
        try
        {
            if (m_cache_list.size() > Capacity)
                evict_lru(evicted);
            m_cache_map.insert({l_it->first, l_it});
        }
        catch (...)
        {
            // What throws above is an allocation, or a copy or move of the key, and leaves the
            // map as it was but for an eviction already done, which took the item off the list as
            // well (a rehash cannot empty the map, the hash and == not throwing: unordered_key).
            // So the map matches the list once the new item is off it.
            m_cache_list.erase(l_it);
            throw;
        }

        return true;
    }

    /**
     * @lang{ZH}
     * 将键值对放入缓存（更新已存在的值）。
     *
     * 如果键已存在，更新其值并标记为最近使用。
     * 如果键不存在，插入新项；如果缓存已满，驱逐最久未使用的项。
     *
     * @param key 键
     * @param value 值
     * @note 插入新项时若抛出异常，结果同 `try_put`。
     * @note 替换已有项的值时就地赋值，`get()` 给出的指针仍有效。抛出时该项都仍在缓存里：复制新值
     *       抛出时它原样不动；把旧值移出或把新值赋入时抛出，它已被标为最近使用，值是那次移动或
     *       赋值留下的样子（可能是被移走后的状态）。
     * @note 要求值可移动赋值；不可赋值的值（如带 `const` 成员的）只能用 `try_put()`。
     * @throw std::logic_error 在本缓存的另一次调用期间被调用（见类说明）。
     * @endif
     *
     * @lang{EN}
     * Put a key-value pair into the cache (updates existing values).
     *
     * If the key already exists, updates its value and marks it as recently used.
     * If the key doesn't exist, inserts a new item; evicts the LRU item if cache is full.
     *
     * @param key The key
     * @param value The value
     * @note If inserting a new item throws, the outcome is as for `try_put`.
     * @note Replacing an item's value assigns it in place: a pointer `get()` gave stays valid.
     *       Whatever throws, the item stays in the cache: if copying the new value throws, it is
     *       untouched; if moving the old value out or assigning the new one in throws, it has
     *       been marked as recently used, its value as that move or assignment left it (moved
     *       from, possibly).
     * @note The value has to be move assignable; one that cannot be assigned (with a `const`
     *       member, say) can only be put in by `try_put()`.
     * @throw std::logic_error If called while another call on this cache runs (see the class).
     * @endif
     */
    void put(key_param_type key, val_param_type value)
        requires std::is_move_assignable_v<TV>
    {
        // Declared before busy, so destroyed after it, once the cache is whole and no longer
        // busy: the evicted item (as in try_put), and for a replacement the old value and the
        // copy the new one came through. Their destructors may call this cache.
        std::optional<list_type> evicted;
        std::optional<TV> fresh;
        std::optional<TV> old;
        const busy_scope busy(*this);
        auto m_it = m_cache_map.find(key);

        // A small value comes by copy and is moved on; moving a const& one still copies.
        if (m_it != m_cache_map.end())
        {
            // The new value is assigned in place, so a pointer get() gave stays valid. It is
            // copied out first, as value may refer to the old value; the old value is then moved
            // out of the item, and so is destroyed only on return, not inside the assignment.
            // A copy, a move or the assignment throwing leaves the item in the cache, its value
            // as that left it.
            const auto l_it = m_it->second;
            fresh.emplace(std::move(value));
            m_cache_list.splice(m_cache_list.begin(), m_cache_list, l_it);
            old.emplace(std::move(l_it->second));
            l_it->second = std::move(*fresh);
            return;
        }
        // As in try_put: a key unequal to itself is not cached.
        if (!(key == key))
            return;

        reserve_while_empty();
        // As in try_put: copied in first, evicted inside the try, destroyed last.
        m_cache_list.emplace_front(key, std::move(value));
        const auto l_it = m_cache_list.begin();
        try
        {
            if (m_cache_list.size() > Capacity)
                evict_lru(evicted);
            m_cache_map.insert({l_it->first, l_it});
        }
        catch (...)
        {
            m_cache_list.erase(l_it);   // as in try_put
            throw;
        }
    }

private:
    // Up to this capacity a cache reserves its buckets up front, a table of about 1 MiB at most
    // (the MSVC STL's, two pointers a bucket). Past it, reserving would take memory in proportion
    // to the capacity before anything is cached, or fail on every put; at SIZE_MAX, the standard
    // libraries' reserve converts 2^64 to size_t, which is undefined.
    static constexpr std::size_t reserve_limit = std::size_t{1} << 16;

    // Called before an insert changes anything. Reserved while empty, the map never rehashes
    // again: an insert follows its eviction, so the map holds at most Capacity items. That spends
    // no more than a full cache would: a map reserved for Capacity items has, once full, no more
    // buckets than one grown to them on any of the three standard libraries, so reserving only
    // spends the memory sooner, for a cache that never fills.
    // Rehashing would be safe as well. It hashes and compares every key again, and the MSVC STL
    // empties the whole map should either throw; with unordered_key neither can, and each
    // standard library allocates the new buckets before it changes anything. A cache past
    // reserve_limit grows its map as it fills.
    void reserve_while_empty()
    {
        if constexpr (Capacity <= reserve_limit)
        {
            if (m_cache_map.empty())
                m_cache_map.reserve(Capacity);
        }
    }

    // Takes the least recently used item out of the map and the list, into evicted, which the
    // caller destroys once the cache is whole again: the value's destructor may call this cache,
    // and would otherwise run inside pop_back(), between the eviction and the insert, which then
    // found another item at the front. The map's copy of the key is destroyed by erase(), the
    // cache busy: a key's destructor calling it ends the process (see the class). The item is
    // always in the map, as put() and try_put() keep a key unequal to itself out. Only the list
    // evicted gets may throw (the MSVC STL allocates in a list's default constructor), and lets
    // the exception through to the rollback with nothing changed: find() and erase() call no
    // more than the hash and ==, which do not throw (unordered_key), and the splice cannot throw.
    void evict_lru(std::optional<list_type>& evicted)
    {
        const auto victim = std::prev(m_cache_list.end());
        const auto m_it = m_cache_map.find(victim->first);
        evicted.emplace();
        m_cache_map.erase(m_it);
        evicted->splice(evicted->begin(), m_cache_list, victim);
    }

    // Marks the cache busy for one member function. A call that finds it busy already comes from
    // user code that member function runs -- the cache may be half changed, an iterator it holds
    // about to be freed -- and is refused before it changes anything: get(), put() and try_put()
    // throw. The move operations take the nothrow form, which ends the process instead: they are
    // noexcept on most standard libraries, and a throw there would end it anyway, but not on the
    // MSVC STL's move constructor, so one form keeps the outcome the same everywhere. Leaving
    // clears the mark; whatever a member function destroys once the cache is whole is declared
    // before its busy_scope, and so is destroyed after the mark is gone.
    class busy_scope
    {
    public:
        explicit busy_scope(lru_cache& cache) : m_cache(cache)
        {
            if (cache.m_busy)
                throw std::logic_error("IOv2::lru_cache: called while another of its calls runs");
            cache.m_busy = true;
        }
        busy_scope(lru_cache& cache, const std::nothrow_t& /*unused*/) noexcept : m_cache(cache)
        {
            if (cache.m_busy)
                std::terminate();
            cache.m_busy = true;
        }
        busy_scope(const busy_scope&) = delete;
        busy_scope(busy_scope&&) = delete;
        busy_scope& operator=(const busy_scope&) = delete;
        busy_scope& operator=(busy_scope&&) = delete;
        ~busy_scope() { m_cache.m_busy = false; }

    private:
        lru_cache& m_cache;
    };

    bool m_busy = false;
    list_type m_cache_list;
    map_type m_cache_map;
};
}
