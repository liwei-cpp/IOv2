// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

#include <IOv2/common/lru_cache.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

#if __has_include(<unistd.h>)
#include <unistd.h>
#endif

using namespace IOv2;

namespace
{
    // Fault injection: the copy constructor throws on the throw_at-th copy.
    // sizeof is 4, so this key is a small type and lru_cache takes it by value.
    struct ThrowingKey
    {
        int val;
        static inline int copy_count = 0;
        static inline int throw_at = -1;

        ThrowingKey(int v) : val(v) {}
        ThrowingKey(const ThrowingKey& other) : val(other.val)
        {
            if (throw_at != -1 && ++copy_count >= throw_at)
            {
                throw std::runtime_error("Simulated copy failure");
            }
        }
        ThrowingKey& operator=(const ThrowingKey&) = default;
        bool operator==(const ThrowingKey& other) const noexcept { return val == other.val; }
    };

    // 132 bytes, so get() returns const LargeValue* rather than an optional.
    struct LargeValue
    {
        int val;
        char padding[128];
    };

    // Counts its hash calls, which are noexcept, as is ==.
    struct CountingKey
    {
        int val;
        static inline long hash_calls = 0;
        bool operator==(const CountingKey&) const noexcept = default;
    };
}

template <>
struct std::hash<ThrowingKey>
{
    std::size_t operator()(const ThrowingKey& k) const noexcept { return hash<int>{}(k.val); }
};

template <>
struct std::hash<CountingKey>
{
    std::size_t operator()(const CountingKey& k) const noexcept
    {
        ++CountingKey::hash_calls;
        return hash<int>{}(k.val);
    }
};

// unordered_key wants a hash and == that do not throw, and yield size_t and bool themselves: a
// rehash calls both on every key, and a conversion of their results would run there too.
namespace
{
    struct hash_may_throw { int v; bool operator==(const hash_may_throw&) const noexcept = default; };
    struct eq_may_throw { int v; bool operator==(const eq_may_throw& o) const { return v == o.v; } };
    struct eq_not_bool
    {
        int v;
        struct result { bool b; operator bool() const noexcept { return b; } };
        result operator==(const eq_not_bool& o) const noexcept { return {v == o.v}; }
        result operator!=(const eq_not_bool& o) const noexcept { return {v != o.v}; }
    };
    struct hash_not_size_t { int v; bool operator==(const hash_not_size_t&) const noexcept = default; };
    struct hash_double { int v; bool operator==(const hash_double&) const noexcept = default; };
}

template <>
struct std::hash<hash_may_throw>
{
    std::size_t operator()(const hash_may_throw& k) const { return static_cast<std::size_t>(k.v); }
};

template <>
struct std::hash<eq_may_throw>
{
    std::size_t operator()(const eq_may_throw& k) const noexcept { return static_cast<std::size_t>(k.v); }
};

template <>
struct std::hash<eq_not_bool>
{
    std::size_t operator()(const eq_not_bool& k) const noexcept { return static_cast<std::size_t>(k.v); }
};

template <>
struct std::hash<hash_not_size_t>
{
    struct result { std::size_t h; operator std::size_t() const noexcept { return h; } };
    result operator()(const hash_not_size_t& k) const noexcept { return {static_cast<std::size_t>(k.v)}; }
};

// A double converted to size_t out of its range is undefined behaviour.
template <>
struct std::hash<hash_double>
{
    double operator()(const hash_double& k) const noexcept { return k.v * 1e30; }
};

// Nor may the hash object itself throw as it is copied, moved or swapped, which would leave a map
// half moved. One key for each of the five, throwing there alone.
namespace
{
    enum class hasher_op { none, copy, move, copy_assign, move_assign, swap };

    template <hasher_op Throws>
    struct hasher_op_throws
    {
        int v;
        bool operator==(const hasher_op_throws&) const noexcept = default;
    };
}

template <hasher_op Throws>
struct std::hash<hasher_op_throws<Throws>>
{
    hash() = default;
    hash(const hash&) noexcept(Throws != hasher_op::copy) {}
    hash(hash&&) noexcept(Throws != hasher_op::move) {}
    hash& operator=(const hash&) noexcept(Throws != hasher_op::copy_assign) { return *this; }
    hash& operator=(hash&&) noexcept(Throws != hasher_op::move_assign) { return *this; }
    friend void swap(hash&, hash&) noexcept(Throws != hasher_op::swap) {}
    std::size_t operator()(const hasher_op_throws<Throws>& k) const noexcept { return static_cast<std::size_t>(k.v); }
};

static_assert(IOv2::unordered_key<hasher_op_throws<hasher_op::none>>);
static_assert(!IOv2::unordered_key<hasher_op_throws<hasher_op::copy>>);
static_assert(!IOv2::unordered_key<hasher_op_throws<hasher_op::move>>);
static_assert(!IOv2::unordered_key<hasher_op_throws<hasher_op::copy_assign>>);
static_assert(!IOv2::unordered_key<hasher_op_throws<hasher_op::move_assign>>);
static_assert(!IOv2::unordered_key<hasher_op_throws<hasher_op::swap>>);

// A key whose std::equal_to is specialized, throwing as it is copied or moved and finding no two
// keys equal. The cache compares by ==, the one unordered_key checks, and never uses it.
namespace
{
    struct special_equal_to { int v; bool operator==(const special_equal_to&) const noexcept = default; };
}

template <>
struct std::hash<special_equal_to>
{
    std::size_t operator()(const special_equal_to& k) const noexcept { return static_cast<std::size_t>(k.v); }
};

template <>
struct std::equal_to<special_equal_to>
{
    equal_to() = default;
    equal_to(const equal_to&) { throw std::runtime_error("std::equal_to copied"); }
    equal_to& operator=(const equal_to&) { throw std::runtime_error("std::equal_to assigned"); }
    bool operator()(const special_equal_to&, const special_equal_to&) const noexcept { return false; }
};

static_assert(IOv2::unordered_key<special_equal_to>);

// A value too large to be returned by value, whose unary & is overloaded.
namespace
{
    struct no_address_value
    {
        int val;
        char padding[128];
        const no_address_value* operator&() const { return nullptr; }
    };
}

// put() assigns the value it replaces, so it is not there for a value that cannot be assigned;
// try_put(), which replaces none, is.
namespace
{
    struct unassignable_value { const int val; };

    template <typename TCache, typename TV>
    concept can_put = requires (TCache& c, const TV& v) { c.put(1, v); };

    template <typename TCache, typename TV>
    concept can_try_put = requires (TCache& c, const TV& v) { c.try_put(1, v); };
}

static_assert(can_put<IOv2::lru_cache<int, int, 2>, int>);
static_assert(!can_put<IOv2::lru_cache<int, unassignable_value, 2>, unassignable_value>);
static_assert(can_try_put<IOv2::lru_cache<int, unassignable_value, 2>, unassignable_value>);

// A reference is copy_constructible but no value type: get() would return a pointer to it. It
// is turned away by the constraint, not a hard error inside the class.
namespace
{
    template <typename TV>
    concept lru_value_ok = requires { typename IOv2::lru_cache<int, TV, 2>; };
}

static_assert(lru_value_ok<int>);
static_assert(lru_value_ok<const int>);
static_assert(!lru_value_ok<int&>);
static_assert(!lru_value_ok<const int&>);
static_assert(!lru_value_ok<int&&>);

static_assert(!IOv2::unordered_key<hash_may_throw>);
static_assert(!IOv2::unordered_key<eq_may_throw>);
static_assert(!IOv2::unordered_key<eq_not_bool>);
static_assert(!IOv2::unordered_key<hash_not_size_t>);
static_assert(!IOv2::unordered_key<hash_double>);
static_assert(IOv2::unordered_key<ThrowingKey>);
static_assert(IOv2::unordered_key<int>);
static_assert(IOv2::unordered_key<double>);
static_assert(IOv2::unordered_key<char>);
static_assert(IOv2::unordered_key<std::string>);

TEST(LruCache, Basic)
{
    lru_cache<int, std::string, 3> cache;
    cache.put(1, "one");
    cache.put(2, "two");
    cache.put(3, "three");

    // std::string is 32 bytes, so get() hands back a pointer, not an optional.
    const std::string* r1 = cache.get(1);
    ASSERT_NE(r1, nullptr);
    EXPECT_EQ(*r1, "one");

    const std::string* r2 = cache.get(2);
    ASSERT_NE(r2, nullptr);
    EXPECT_EQ(*r2, "two");

    const std::string* r3 = cache.get(3);
    ASSERT_NE(r3, nullptr);
    EXPECT_EQ(*r3, "three");
}

// With std::equal_to<TK> as the map's predicate, a throw as it was moved left the map half moved,
// and the next get() read a freed node.
TEST(LruCache, ASpecializedEqualToIsNotUsed)
{
    using cache_t = lru_cache<special_equal_to, int, 4>;
    cache_t a;
    cache_t b;
    a.put({1}, 10);
    b.put({3}, 30);
    b.put({3}, 31);
    ASSERT_NO_THROW(a = std::move(b));
    EXPECT_EQ(a.get({3}), 31);
    EXPECT_EQ(a.get({1}), std::nullopt);

    std::optional<cache_t> c;
    ASSERT_NO_THROW(c.emplace(std::move(a)));
    EXPECT_EQ(c->get({3}), 31);
}

TEST(LruCache, AHitOnAValueWithItsOwnAddressOfIsFound)
{
    lru_cache<int, no_address_value, 2> cache;
    cache.put(1, no_address_value{7, {}});
    const no_address_value* hit = cache.get(1);
    ASSERT_NE(hit, nullptr);
    EXPECT_EQ(hit->val, 7);
}

TEST(LruCache, PutOverwritesExistingKey)
{
    lru_cache<int, std::string, 3> cache;
    cache.put(1, "hello");
    cache.put(1, "world");

    const std::string* result = cache.get(1);
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(*result, "world");
}

TEST(LruCache, TryPutKeepsExistingValue)
{
    lru_cache<int, std::string, 3> cache;
    EXPECT_TRUE(cache.try_put(1, "hello"));
    EXPECT_FALSE(cache.try_put(1, "world"));

    const std::string* result = cache.get(1);
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(*result, "hello");
}

TEST(LruCache, PutEvictsLeastRecentlyUsed)
{
    lru_cache<int, std::string, 2> cache;
    cache.put(1, "one");
    cache.put(2, "two");

    // Reading 1 makes it the most recent, which leaves 2 as the eviction victim.
    (void)cache.get(1);
    cache.put(3, "three");

    const std::string* r1 = cache.get(1);
    ASSERT_NE(r1, nullptr);
    EXPECT_EQ(*r1, "one");

    EXPECT_EQ(cache.get(2), nullptr);

    const std::string* r3 = cache.get(3);
    ASSERT_NE(r3, nullptr);
    EXPECT_EQ(*r3, "three");
}

TEST(LruCache, TryPutEvictsLeastRecentlyUsed)
{
    lru_cache<int, std::string, 2> cache;
    EXPECT_TRUE(cache.try_put(1, "one"));
    EXPECT_TRUE(cache.try_put(2, "two"));

    (void)cache.get(1);
    EXPECT_TRUE(cache.try_put(3, "three"));

    const std::string* r1 = cache.get(1);
    ASSERT_NE(r1, nullptr);
    EXPECT_EQ(*r1, "one");

    EXPECT_EQ(cache.get(2), nullptr);

    const std::string* r3 = cache.get(3);
    ASSERT_NE(r3, nullptr);
    EXPECT_EQ(*r3, "three");
}

TEST(LruCache, SmallValueTypeYieldsOptional)
{
    lru_cache<int, int, 2> cache;
    cache.put(1, 100);
    cache.put(2, 200);

    auto r1 = cache.get(1);
    ASSERT_TRUE(r1.has_value());
    EXPECT_EQ(*r1, 100);

    auto r2 = cache.get(2);
    ASSERT_TRUE(r2.has_value());
    EXPECT_EQ(*r2, 200);

    // 2 was read last, so 1 goes.
    cache.put(3, 300);
    EXPECT_FALSE(cache.get(1).has_value());
}

TEST(LruCache, CapacityOne)
{
    lru_cache<int, int, 1> cache;
    cache.put(1, 100);
    auto r1 = cache.get(1);
    ASSERT_TRUE(r1.has_value());
    EXPECT_EQ(*r1, 100);

    cache.put(2, 200);
    EXPECT_FALSE(cache.get(1).has_value());
    auto r2 = cache.get(2);
    ASSERT_TRUE(r2.has_value());
    EXPECT_EQ(*r2, 200);

    EXPECT_TRUE(cache.try_put(3, 300));
    EXPECT_FALSE(cache.get(2).has_value());
    auto r3 = cache.get(3);
    ASSERT_TRUE(r3.has_value());
    EXPECT_EQ(*r3, 300);
}

TEST(LruCache, LargeValueTypeYieldsPointer)
{
    lru_cache<int, LargeValue, 2> cache;
    LargeValue lv{42, {0}};
    cache.put(1, lv);

    const LargeValue* ptr = cache.get(1);
    ASSERT_NE(ptr, nullptr);
    EXPECT_EQ(ptr->val, 42);

    EXPECT_EQ(cache.get(2), nullptr);
}

// put() of a key it holds assigns the new value in place: a pointer get() gave stays valid and
// sees the new value. A replacement building a new item would have left it dangling.
TEST(LruCache, ReplacingAValueKeepsItsPointerValid)
{
    lru_cache<int, LargeValue, 2> cache;
    cache.put(1, LargeValue{42, {0}});
    const LargeValue* ptr = cache.get(1);
    ASSERT_NE(ptr, nullptr);

    cache.put(1, LargeValue{43, {0}});
    EXPECT_EQ(cache.get(1), ptr);
    EXPECT_EQ(ptr->val, 43);
}

// The value put() is given may be the very value it replaces: it is copied before the old one
// is moved out of the item.
TEST(LruCache, PuttingAnItemsOwnValueBackKeepsIt)
{
    lru_cache<int, std::string, 2> cache;   // a std::string is not small: get() gives a pointer
    cache.put(1, std::string(64, 'x'));
    const std::string* ptr = cache.get(1);
    ASSERT_NE(ptr, nullptr);

    cache.put(1, *ptr);
    ASSERT_NE(cache.get(1), nullptr);
    EXPECT_EQ(*cache.get(1), std::string(64, 'x'));
}

TEST(LruCache, MoveCarriesContents)
{
    lru_cache<int, int, 2> cache1;
    cache1.put(1, 100);

    lru_cache<int, int, 2> cache2(std::move(cache1));
    auto moved = cache2.get(1);
    ASSERT_TRUE(moved.has_value());
    EXPECT_EQ(*moved, 100);

    lru_cache<int, int, 2> cache3;
    cache3 = std::move(cache2);
    auto assigned = cache3.get(1);
    ASSERT_TRUE(assigned.has_value());
    EXPECT_EQ(*assigned, 100);
}

// Moving hands the nodes over without allocating; only MSVC STL's default constructors,
// which the move constructor starts from, allocate.
static_assert(std::is_nothrow_move_assignable_v<lru_cache<int, int, 2>>);
#if !defined(_MSVC_STL_VERSION)
static_assert(std::is_nothrow_move_constructible_v<lru_cache<int, int, 2>>);
#endif

// Defaulted, the move assignment emptied the list and kept the map on libstdc++, whose
// iterators then pointed at freed nodes (heap-use-after-free under ASan).
TEST(LruCache, SelfMoveAssignmentKeepsContents)
{
    lru_cache<int, int, 2> cache;
    cache.put(1, 100);
    cache.put(2, 200);

    auto& alias = cache;   // through a reference, so -Wself-move stays quiet
    auto& result = (cache = std::move(alias));
    EXPECT_EQ(&result, &cache);

    auto r1 = cache.get(1);
    ASSERT_TRUE(r1.has_value());
    EXPECT_EQ(*r1, 100);

    // 1 was read last, so 2 goes: the eviction walks the map's iterators too.
    cache.put(3, 300);
    EXPECT_FALSE(cache.get(2).has_value());
    auto r3 = cache.get(3);
    ASSERT_TRUE(r3.has_value());
    EXPECT_EQ(*r3, 300);
}

// Assigning over a filled cache must free the target's old nodes and leave no iterator to
// them in either object.
TEST(LruCache, MoveAssignmentOverAFilledCacheLeavesBothUsable)
{
    lru_cache<int, int, 2> source;
    source.put(1, 100);
    source.put(2, 200);

    lru_cache<int, int, 2> target;
    target.put(3, 300);
    target.put(4, 400);

    target = std::move(source);
    EXPECT_FALSE(target.get(3).has_value());
    EXPECT_FALSE(target.get(4).has_value());
    auto t1 = target.get(1);
    ASSERT_TRUE(t1.has_value());
    EXPECT_EQ(*t1, 100);

    // The moved-from source is unspecified but valid: looking up either side's old keys
    // and filling it past capacity must not touch freed nodes.
    (void)source.get(1);
    (void)source.get(3);
    source.put(5, 500);
    source.put(6, 600);
    source.put(7, 700);
    auto s7 = source.get(7);
    ASSERT_TRUE(s7.has_value());
    EXPECT_EQ(*s7, 700);
}

// The key's trip wire is static, so a case that left it armed would derail
// whichever case ran next. The fixture disarms it on both sides instead of
// trusting each case to clean up after itself.
class LruCacheFaultInjection : public ::testing::Test
{
protected:
    void SetUp() override { disarm_all(); }
    void TearDown() override { disarm_all(); }

    static void disarm_all() { arm(-1); }

    static void arm(int throw_at)
    {
        ThrowingKey::copy_count = 0;
        ThrowingKey::throw_at = throw_at;
    }
};

// put() copies the key twice: once into the list, once into the map. Only the
// second is inside the try block, so the two throw points reach different code.
TEST_F(LruCacheFaultInjection, FailureBeforeTheTryBlockLeavesCacheIntact)
{
    lru_cache<ThrowingKey, std::string, 2> cache;
    cache.put(ThrowingKey(1), "one");

    arm(1);
    EXPECT_THROW(cache.put(ThrowingKey(2), "two"), std::runtime_error);
    arm(-1);

    const std::string* r1 = cache.get(ThrowingKey(1));
    ASSERT_NE(r1, nullptr);
    EXPECT_EQ(*r1, "one");
    EXPECT_EQ(cache.get(ThrowingKey(2)), nullptr);

    // The cache is not merely unchanged, it is still usable.
    cache.put(ThrowingKey(3), "three");
    const std::string* r3 = cache.get(ThrowingKey(3));
    ASSERT_NE(r3, nullptr);
    EXPECT_EQ(*r3, "three");
}

TEST_F(LruCacheFaultInjection, PutRollsBackWhenTheMapInsertThrows)
{
    lru_cache<ThrowingKey, int, 2> cache;

    arm(2);
    EXPECT_THROW(cache.put(ThrowingKey(1), 100), std::runtime_error);
    arm(-1);

    EXPECT_FALSE(cache.get(ThrowingKey(1)).has_value());
}

TEST_F(LruCacheFaultInjection, TryPutRollsBackWhenTheMapInsertThrows)
{
    lru_cache<ThrowingKey, int, 2> cache;

    arm(2);
    EXPECT_THROW((void)cache.try_put(ThrowingKey(2), 200), std::runtime_error);
    arm(-1);

    EXPECT_FALSE(cache.get(ThrowingKey(2)).has_value());
}

// A full cache evicts before the key is copied into the map. Whichever copy of the key throws,
// the new key is not left in, the capacity holds, and the cache goes on working.
TEST_F(LruCacheFaultInjection, ACopyThrowingWhileFullKeepsTheCapacity)
{
    for (const bool use_put : {true, false})
    {
        bool went_through = false;
        for (int n = 1; !went_through && n <= 16; ++n)
        {
            SCOPED_TRACE(std::string(use_put ? "put" : "try_put") + ", copy #" + std::to_string(n));
            lru_cache<ThrowingKey, int, 2> cache;
            cache.put(ThrowingKey(1), 10);
            cache.put(ThrowingKey(2), 20);

            arm(n);
            try
            {
                if (use_put)
                    cache.put(ThrowingKey(3), 30);
                else
                    (void)cache.try_put(ThrowingKey(3), 30);
                went_through = true;
            }
            catch (const std::runtime_error&) {}
            arm(-1);

            const auto present = [&](int k) { return cache.get(ThrowingKey(k)).has_value() ? 1 : 0; };
            EXPECT_EQ(present(3), went_through ? 1 : 0);
            EXPECT_LE(present(1) + present(2) + present(3), 2);

            // Still a working cache of two.
            cache.put(ThrowingKey(4), 40);
            cache.put(ThrowingKey(5), 50);
            EXPECT_EQ(present(1) + present(2) + present(3) + present(4) + present(5), 2);
            EXPECT_EQ(cache.get(ThrowingKey(5)).value_or(-1), 50);
        }
        EXPECT_TRUE(went_through);
    }
}

// A cache within the limit reserves its buckets while empty, and so never rehashes: no put
// hashes more than a few keys. A rehash would hash every key the map holds (the MSVC STL always,
// libstdc++ for a nothrow hash, whose codes it does not keep).
TEST(LruCache, ACacheWithinTheLimitNeverRehashes)
{
    lru_cache<CountingKey, int, 256> cache;
    long most = 0;
    for (int k = 0; k < 1024; ++k)   // fills the cache, then evicts as it goes
    {
        const long before = CountingKey::hash_calls;
        cache.put({k}, k);
        most = std::max(most, CountingKey::hash_calls - before);
    }
    EXPECT_LE(most, 16) << "a put hashed many keys: the map rehashed";
    for (int k = 1024 - 256; k < 1024; ++k)
        EXPECT_EQ(cache.get({k}).value_or(-1), k) << "key " << k;
}

// A cache reserves its buckets on its first put. Too large a capacity would fail that
// reservation on every put, and the cache stay empty; at SIZE_MAX the standard libraries'
// reserve converts 2^64 to size_t, which is undefined. Past a limit, the cache grows as it fills.
template <std::size_t Capacity>
static void expect_a_large_cache_to_work()
{
    lru_cache<int, int, Capacity> cache;
    for (int k = 1; k <= 100; ++k)
        cache.put({k}, k * 10);
    for (int k = 1; k <= 100; ++k)
        EXPECT_EQ(cache.get({k}).value_or(-1), k * 10) << "key " << k;
}

TEST(LruCache, AVeryLargeCapacityWorks)
{
    // Too many buckets to allocate: 2^40 where size_t has 64 bits, 2^30 where it has 32.
    expect_a_large_cache_to_work<std::size_t{1} << (sizeof(std::size_t) >= 8 ? 40 : 30)>();
    expect_a_large_cache_to_work<static_cast<std::size_t>(-1)>();
}

// A key unequal to itself -- a double NaN -- was cached: never found again, and at its eviction
// the map's find() came back with end(), which was then erased, undefined behaviour. Such a key
// is not cached now; the other keys and the capacity are untouched by it.
TEST(LruCache, AKeyUnequalToItselfIsNotCached)
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    lru_cache<double, int, 2> cache;

    EXPECT_FALSE(cache.try_put(nan, 1));
    cache.put(nan, 2);
    EXPECT_FALSE(cache.get(nan).has_value());

    cache.put(1.0, 10);
    cache.put(2.0, 20);
    for (int i = 0; i < 4; ++i)
    {
        cache.put(nan, i);
        EXPECT_FALSE(cache.try_put(nan, i));
    }
    // Neither key made room for a NaN.
    EXPECT_EQ(cache.get(1.0).value_or(-1), 10);
    EXPECT_EQ(cache.get(2.0).value_or(-1), 20);

    // Evictions go on as before.
    cache.put(3.0, 30);
    cache.put(4.0, 40);
    EXPECT_FALSE(cache.get(1.0).has_value());
    EXPECT_FALSE(cache.get(2.0).has_value());
    EXPECT_EQ(cache.get(3.0).value_or(-1), 30);
    EXPECT_EQ(cache.get(4.0).value_or(-1), 40);
}

namespace
{
    // A cached object whose destructor calls the cache back once, when its id is armed, as a
    // value holding an RAII handle might.
    struct reentry_guard
    {
        int id;
        static inline int armed = -1;
        static inline std::function<void()> on_destroy;

        explicit reentry_guard(int i) : id(i) {}
        reentry_guard(const reentry_guard&) = delete;
        reentry_guard& operator=(const reentry_guard&) = delete;
        ~reentry_guard()
        {
            if (id == armed)
            {
                armed = -1;
                const auto call = std::move(on_destroy);
                call();
            }
        }
    };

    template <std::size_t Capacity>
    using guard_cache = lru_cache<int, std::shared_ptr<reentry_guard>, Capacity>;

    auto guard(int id) { return std::make_shared<reentry_guard>(id); }

    class LruCacheReentry : public ::testing::Test
    {
    protected:
        void SetUp() override { disarm(); }
        void TearDown() override { disarm(); }
        static void disarm()
        {
            reentry_guard::armed = -1;
            reentry_guard::on_destroy = nullptr;
        }
    };
}

// An evicted value whose destructor put into the same cache ran inside the eviction, between it
// and the insert of the new item. The insert took whatever was at the front of the list -- the
// key the destructor had put, already in the map -- and the new item was left on the list and
// out of the map: never found, and at its own eviction the map's end() was erased. The evicted
// item is destroyed once the cache is whole now.
TEST_F(LruCacheReentry, AnEvictedValueMayPutIntoTheCacheAsItIsDestroyed)
{
    guard_cache<2> cache;
    const auto present = [&](int k) { return cache.get(k) ? 1 : 0; };
    cache.put(1, guard(1));
    cache.put(2, guard(2));

    reentry_guard::armed = 1;
    reentry_guard::on_destroy = [&] { cache.put(100, guard(100)); };
    cache.put(3, guard(3));   // evicts 1, whose destructor puts 100, which evicts 2
    EXPECT_EQ(reentry_guard::armed, -1) << "the evicted value was not destroyed";

    EXPECT_EQ(present(1) + present(2), 0);
    ASSERT_TRUE(cache.get(3));
    EXPECT_EQ((*cache.get(3))->id, 3);
    ASSERT_TRUE(cache.get(100));
    EXPECT_EQ((*cache.get(100))->id, 100);

    // Both are evicted in turn, as any key is.
    cache.put(4, guard(4));
    cache.put(5, guard(5));
    EXPECT_EQ(present(3) + present(100), 0);
    EXPECT_EQ(present(4) + present(5), 2);
}

// put() of a key it holds assigned the new value over the old in place, the old value's
// destructor running inside the assignment. Putting a key there could evict the very item
// being assigned -- in a cache of one, always -- and the splice after it moved a freed node. The
// old value is moved out of the item and destroyed once the cache is whole now.
TEST_F(LruCacheReentry, AReplacedValueMayPutIntoTheCacheAsItIsDestroyed)
{
    guard_cache<1> cache;
    cache.put(1, guard(1));

    reentry_guard::armed = 1;
    reentry_guard::on_destroy = [&] { cache.put(100, guard(100)); };
    cache.put(1, guard(11));   // replaces 1, whose destructor puts 100, which evicts 1
    EXPECT_EQ(reentry_guard::armed, -1) << "the replaced value was not destroyed";

    EXPECT_FALSE(cache.get(1));
    ASSERT_TRUE(cache.get(100));
    EXPECT_EQ((*cache.get(100))->id, 100);

    cache.put(2, guard(2));
    EXPECT_FALSE(cache.get(100));
    ASSERT_TRUE(cache.get(2));
    EXPECT_EQ((*cache.get(2))->id, 2);
}

namespace
{
    // A value with copy operations only, whose destructor calls the cache back once, when its tag
    // is armed. It has no swap of its own, and a copy of it reacts as it does. Copy operations
    // only, on purpose: a move of it is a copy, which is what the case needs.
    struct tagged_value  // NOLINT(cppcoreguidelines-special-member-functions)
    {
        int tag;
        std::string pad = std::string(32, 'p');   // not small: put() takes it by const&
        static inline int armed = -1;
        static inline std::function<void()> on_destroy;

        explicit tagged_value(int t) : tag(t) {}
        tagged_value(const tagged_value& other) = default;
        tagged_value& operator=(const tagged_value& other) = default;
        ~tagged_value()
        {
            if (tag == armed)
            {
                armed = -1;
                const auto call = std::move(on_destroy);
                call();
            }
        }
    };
}

// The old value was once swapped out with std::swap, whose temporary -- a copy of the old value
// for a type like this one -- was destroyed inside the swap, before the item was moved to the
// front. Its destructor's put evicted the item, and the splice after it moved a freed node.
TEST_F(LruCacheReentry, AReplacedValueWithoutASwapMayPutIntoTheCacheAsItIsDestroyed)
{
    lru_cache<int, tagged_value, 1> cache;
    cache.put(1, tagged_value(1));

    tagged_value::armed = 1;
    tagged_value::on_destroy = [&] { cache.put(100, tagged_value(100)); };
    cache.put(1, tagged_value(11));   // replaces 1, whose copy's destructor puts 100, evicting 1
    EXPECT_EQ(tagged_value::armed, -1) << "no copy of the replaced value was destroyed";
    tagged_value::on_destroy = nullptr;

    EXPECT_EQ(cache.get(1), nullptr);
    ASSERT_NE(cache.get(100), nullptr);
    EXPECT_EQ(cache.get(100)->tag, 100);
}

namespace
{
    // A value whose copy calls a hook once when one is set.
    // Copy operations only, on purpose: every copy, a move included, passes the hook.
    struct hooked_value  // NOLINT(cppcoreguidelines-special-member-functions)
    {
        int val;
        std::string pad = std::string(32, 'p');
        static inline std::function<void()> on_copy;

        explicit hooked_value(int v) : val(v) {}
        hooked_value(const hooked_value& other) : val(other.val), pad(other.pad)
        {
            if (const auto call = std::exchange(on_copy, nullptr))
                call();
        }
        hooked_value& operator=(const hooked_value&) = default;
        ~hooked_value() = default;
    };
}

// A call into the cache from user code one of its calls runs would find it half changed. It is
// refused with std::logic_error before it changes anything, and the outer call fails with it.
TEST(LruCacheBusy, ACallFromACopyOfTheValueIsRefused)
{
    lru_cache<int, hooked_value, 4> cache;
    cache.put(1, hooked_value(10));

    // Inserting: the copy into the new item.
    hooked_value::on_copy = [&] { (void)cache.get(1); };
    EXPECT_THROW(cache.put(2, hooked_value(20)), std::logic_error);
    EXPECT_EQ(cache.get(2), nullptr);

    // Replacing: the copy the new value is taken through, before the item is touched.
    hooked_value::on_copy = [&] { cache.put(3, hooked_value(30)); };
    EXPECT_THROW(cache.put(1, hooked_value(11)), std::logic_error);
    hooked_value::on_copy = nullptr;
    ASSERT_NE(cache.get(1), nullptr);
    EXPECT_EQ(cache.get(1)->val, 10);
    EXPECT_EQ(cache.get(3), nullptr);

    cache.put(1, hooked_value(11));
    EXPECT_EQ(cache.get(1)->val, 11);
}

#if GTEST_HAS_DEATH_TEST
namespace
{
    // The death tests' terminate handler says so, and the death is told from a crash in a cache
    // that let the call through.
    void say_terminate_on_terminate()
    {
        std::set_terminate([] {
            // Flushed: abort() does not, and the UCRT buffers stderr redirected to a file.
            std::fputs("lru_cache test: std::terminate\n", stderr);
            std::fflush(stderr);
#if __has_include(<unistd.h>)
            // Where it can, the child ends by exec rather than abort(): valgrind checks a process
            // for leaks as it ends, and the exception that got here is still allocated, while an
            // exec runs no exit check. false fails, as EXPECT_DEATH wants; abort() if it cannot run.
            ::execlp("false", "false", static_cast<char*>(nullptr));  // NOLINT(cppcoreguidelines-pro-type-vararg)
#endif
            std::abort();
        });
    }

    // A key whose destructor, once armed for its value, calls on_destroy.
    struct calling_key  // NOLINT(cppcoreguidelines-special-member-functions): copies stay default
    {
        int v;
        static inline int armed = -1;
        static inline std::function<void()> on_destroy;

        bool operator==(const calling_key& other) const noexcept { return v == other.v; }
        ~calling_key()
        {
            if (v == armed)
            {
                armed = -1;
                const auto call = std::move(on_destroy);
                call();
            }
        }
    };
}

template <>
struct std::hash<calling_key>
{
    // Calls on_hash once when one is set.
    static inline std::function<void()> on_hash;
    std::size_t operator()(const calling_key& k) const noexcept
    {
        if (const auto call = std::exchange(on_hash, nullptr))
            call();
        return hash<int>{}(k.v);
    }
};

namespace
{
    // Calls the cache from the hash, which unordered_key has be noexcept.
    void hash_a_key_that_calls_the_cache()
    {
        say_terminate_on_terminate();
        lru_cache<calling_key, int, 4> cache;
        cache.put({1}, 1);
        std::hash<calling_key>::on_hash = [&] { (void)cache.get({1}); };
        cache.put({2}, 2);
        std::hash<calling_key>::on_hash = nullptr;
    }
}

// A call from the hash finds the cache busy and is refused; the refusal leaves a noexcept
// function, and the process ends.
TEST(LruCacheBusyDeathTest, ACallFromTheHashEndsTheProcess)
{
    EXPECT_DEATH(hash_a_key_that_calls_the_cache(), "lru_cache test: std::terminate");
}

namespace
{
    // A cache destroyed with an item whose destructor calls it.
    void destroy_a_cache_its_item_calls()
    {
        say_terminate_on_terminate();
        {
            lru_cache<int, tagged_value, 2> cache;
            cache.put(1, tagged_value(1));
            tagged_value::armed = 1;
            tagged_value::on_destroy = [&] { (void)cache.get(2); };
        }
        tagged_value::armed = -1;
    }
}

// An item calling the cache from its destructor while the cache itself is destroyed: the call is
// refused, and as the refusal is an exception leaving a destructor, the process ends.
TEST(LruCacheBusyDeathTest, AnItemCallingTheCacheAsTheCacheIsDestroyedEndsTheProcess)
{
    EXPECT_DEATH(destroy_a_cache_its_item_calls(), "lru_cache test: std::terminate");
}

namespace
{
    // Evicts key 1, the first copy of which to die is the map's, inside the put, and calls the
    // cache from its destructor. Before the busy check, the inner put evicted again, picked the
    // node the outer erase had just unlinked, found no key for it and erased end().
    void evict_a_key_that_calls_the_cache()
    {
        say_terminate_on_terminate();
        lru_cache<calling_key, int, 2> cache;
        cache.put({1}, 1);
        cache.put({2}, 2);
        calling_key::armed = 1;
        calling_key::on_destroy = [&] { cache.put({100}, 100); };
        cache.put({3}, 3);
        calling_key::armed = -1;
    }
}

// A key calling the cache from its destructor as it is evicted: the cache is busy, the call is
// refused, and as the refusal is an exception leaving a destructor, the process ends.
TEST(LruCacheBusyDeathTest, AKeyCallingTheCacheAsItIsEvictedEndsTheProcess)
{
    EXPECT_DEATH(evict_a_key_that_calls_the_cache(), "lru_cache test: std::terminate");
}

namespace
{
    // Replaces a value that has no move of its own with an empty optional. Moving the old value
    // out copies it, the item keeps a whole old value, and the assignment destroys that inside
    // put(), the cache busy.
    void replace_a_copy_only_value_that_calls_the_cache()
    {
        say_terminate_on_terminate();
        lru_cache<int, std::optional<tagged_value>, 2> cache;
        cache.put(1, tagged_value(1));
        tagged_value::armed = 1;
        tagged_value::on_destroy = [&] { (void)cache.get(2); };
        cache.put(1, std::nullopt);
        tagged_value::armed = -1;
    }
}

// The old value a replacement destroys once the cache is whole may call it; for a value without
// a move of its own, the copy left in the item is destroyed inside the assignment instead, its
// call is refused, and as the refusal leaves a destructor, the process ends (see the class).
TEST(LruCacheBusyDeathTest, ACopyOnlyValueCallingTheCacheAsItIsReplacedEndsTheProcess)
{
    EXPECT_DEATH(replace_a_copy_only_value_that_calls_the_cache(), "lru_cache test: std::terminate");
}
#endif
