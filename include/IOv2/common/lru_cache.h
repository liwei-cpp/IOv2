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
#include <iterator>
#include <list>
#include <optional>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace IOv2
{
/**
 * @lang{ZH}
 * 简单的最近最少使用（LRU）缓存。
 *
 * 当缓存达到容量上限时，最久未被访问的项将被驱逐。
 * get() 和 put() 操作的平均时间复杂度为 O(1)。
 *
 * @tparam TK 键类型，必须可复制、可比较且可哈希
 * @tparam TV 值类型，必须可复制
 * @tparam Capacity 缓存的最大容量
 *
 * @note 此类不是线程安全的。
 *
 * @note 不等于自身的键（如 `double` 的 NaN）不缓存：`put()` 什么也不做，`try_put()` 返回 false。
 *       这样的键存进去也查不到。键的 `==` 还须对其余的值是等价关系，哈希须与 `==` 一致。
 *
 * @note 被驱逐的项与 `put()` 替换下来的旧值，析构时可以调用本缓存的成员：它们在缓存恢复一致之后
 *       才析构。键与值的拷贝、哈希、`==` 不得调用本缓存；缓存析构、移动赋值以及插入失败回滚时
 *       析构的项也不得调用。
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
 * A simple Least Recently Used (LRU) cache.
 *
 * When the cache reaches capacity, the least recently accessed item is evicted.
 * Both get() and put() operations have O(1) average time complexity.
 *
 * @tparam TK Key type, must be copyable, equality comparable, and hashable
 * @tparam TV Value type, must be copyable
 * @tparam Capacity Maximum number of items to store
 *
 * @note This class is NOT thread-safe.
 *
 * @note A key unequal to itself (a `double` NaN, say) is not cached: `put()` does nothing and
 *       `try_put()` returns false. Such a key could not be found once in. A key's `==` must be
 *       an equivalence relation on the other values as well, and its hash agree with `==`.
 *
 * @note An evicted item, and an old value `put()` replaces, may call this cache's members as
 *       they are destroyed: that comes once the cache is whole again. Copying a key or a value,
 *       hashing and `==` may not call this cache, nor may an item destroyed as the cache is
 *       destroyed or move-assigned, or as a failed insert is rolled back.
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
class lru_cache
{
    static_assert(Capacity > 0, "Capacity must be greater than 0");

    using list_type = std::list<std::pair<TK, TV>>;
    using map_type  = std::unordered_map<TK, typename list_type::iterator>;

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
        m_cache_map.swap(val.m_cache_map);
        m_cache_list.swap(val.m_cache_list);
    }

    // Defaulted, a self-move on libstdc++ would empty the list and keep the map's iterators.
    lru_cache& operator=(lru_cache&& val)
        noexcept(std::is_nothrow_move_assignable_v<list_type> &&
                 std::is_nothrow_move_assignable_v<map_type>)
    {
        if (this == &val)
            return *this;
        m_cache_map = std::move(val.m_cache_map);
        m_cache_list = std::move(val.m_cache_list);
        return *this;
    }
    ~lru_cache() = default;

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
     * @endif
     */
    [[nodiscard]] return_type get(key_param_type key)
    {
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
            return &m_it->second->second;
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
     * @note 插入新项时若抛出异常（拷贝键或值、哈希、比较、分配内存），新项不会留在缓存里，缓存仍
     *       一致且不超过容量；缓存已满时，最久未使用的项可能已被驱逐。例外：在 MSVC STL 上，
     *       Capacity 大于 65536 且键的哈希或比较可能抛出时，哈希表扩容中途抛出会清空整个缓存
     *       （缓存仍一致、可用）。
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
     * @note If inserting a new item throws (copying the key or value, hashing, comparing,
     *       allocating), the item is not left in the cache, which stays consistent and within
     *       its capacity; when the cache was full, the least recently used item may have been
     *       evicted. The exception: on the MSVC STL, with a Capacity above 65536 and a key whose
     *       hash or comparison may throw, a throw while the map grows empties the whole cache
     *       (which stays consistent and usable).
     * @endif
     */
    [[nodiscard]] bool try_put(key_param_type key, val_param_type value)
    {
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

        reserve_if_hash_may_throw();
        // The new item is copied in first, as value may refer to the item about to be evicted;
        // the eviction comes inside the try, so a hash or == throwing there changes nothing.
        // The evicted item is destroyed last, the cache whole again (see evict_lru); optional, as
        // the MSVC STL allocates in a list's default constructor, and most puts evict nothing.
        std::optional<list_type> evicted;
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
            roll_back_insert(l_it);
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
     * @endif
     */
    void put(key_param_type key, val_param_type value)
    {
        auto m_it = m_cache_map.find(key);

        // A small value comes by copy and is moved on; moving a const& one still copies.
        if (m_it != m_cache_map.end())
        {
            // The old value is swapped out and destroyed on return, the item already moved to
            // the front: its destructor may call this cache, and evict this very item. Assigned
            // in place, it ran inside the assignment, and the splice after it could find the
            // node gone.
            auto l_it = m_it->second;
            TV held(std::move(value));
            using std::swap;
            swap(l_it->second, held);
            m_cache_list.splice(m_cache_list.begin(), m_cache_list, l_it);
            return;
        }
        // As in try_put: a key unequal to itself is not cached.
        if (!(key == key))
            return;

        reserve_if_hash_may_throw();
        // As in try_put: copied in first, evicted inside the try, destroyed last.
        std::optional<list_type> evicted;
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
            roll_back_insert(l_it);
            throw;
        }
    }

private:
    // Up to this capacity, a cache whose hash or == may throw reserves its buckets up front, a
    // table of some hundreds of KiB at most. Past it, reserving would take memory in proportion to
    // the capacity before anything is cached, or fail on every put; at SIZE_MAX, the standard
    // libraries' reserve converts 2^64 to size_t, which is undefined.
    static constexpr std::size_t reserve_limit = std::size_t{1} << 16;

    // Called before an insert changes anything. The MSVC STL's rehash hashes and compares every
    // key again, and clears the whole map should either throw; an empty map rehashes without
    // them. Reserved while empty, the map never rehashes again: an insert follows its eviction,
    // so the map holds at most Capacity items, and its buckets only grow, or move with the items.
    // A clear() or a copy added later must keep that. The comparison is taken as the map takes it,
    // through std::equal_to, whose conversion of the result to bool may throw on its own. That
    // conversion is a copy-initialization (`return a == b;`, the MSVC STL's _Fake_copy_init<bool>),
    // where an explicit operator bool does not count, so a result with a nothrow explicit one and
    // a throwing implicit one (to int, say) throws there. Both conversions are asked, and either
    // that may throw reserves. The hash likewise: unordered_key lets it return a type that only
    // converts to size_t, and the MSVC STL converts it in the rehash, so that conversion is asked
    // as well as the call.
    // A cache past reserve_limit grows its map as it fills; roll_back_insert() covers it.
    void reserve_if_hash_may_throw()
    {
        using hasher    = typename map_type::hasher;
        using eq_result = decltype(std::declval<const TK&>() == std::declval<const TK&>());
        if constexpr (Capacity <= reserve_limit &&
                      (!std::is_nothrow_invocable_v<const hasher&, const TK&> ||
                       !std::is_nothrow_convertible_v<std::invoke_result_t<const hasher&, const TK&>, std::size_t> ||
                       !noexcept(static_cast<bool>(std::declval<const TK&>() == std::declval<const TK&>())) ||
                       !std::is_nothrow_convertible_v<eq_result, bool>))
        {
            if (m_cache_map.empty())
                m_cache_map.reserve(Capacity);
        }
    }

    // Takes the least recently used item out of the map and the list, into evicted, which the
    // caller destroys once the cache is whole again: the item's destructor may call this cache,
    // and would otherwise run inside pop_back(), between the eviction and the insert, which then
    // found another item at the front. The item is always in the map, as put() and try_put()
    // keep a key unequal to itself out. It is found first and erased by iterator: the MSVC STL's
    // erase by key on a map of unique keys is noexcept whenever the hash is, though it calls ==
    // as well, so an == throwing there would end the process. find() and the list evicted gets
    // let an exception through to the rollback, with nothing changed; erase by iterator calls no
    // ==, and the MSVC STL hashes there before it changes anything. The splice cannot throw.
    void evict_lru(std::optional<list_type>& evicted)
    {
        const auto victim = std::prev(m_cache_list.end());
        const auto m_it = m_cache_map.find(victim->first);
        evicted.emplace();
        m_cache_map.erase(m_it);
        evicted->splice(evicted->begin(), m_cache_list, victim);
    }

    // Takes the new item, at l_it, back off the list. Should the insert have rehashed the map and
    // the MSVC STL cleared it, the list is cleared too: the cache loses what it held, but no node
    // is left without its map entry, to be put again as a duplicate or evicted in place of a live
    // entry. An eviction or insert that throws otherwise leaves the map matching the list once the
    // new item is off it.
    void roll_back_insert(typename list_type::iterator l_it) noexcept
    {
        m_cache_list.erase(l_it);
        if (m_cache_map.size() != m_cache_list.size())
            m_cache_list.clear();
    }

    list_type m_cache_list;
    map_type m_cache_map;
};
}
