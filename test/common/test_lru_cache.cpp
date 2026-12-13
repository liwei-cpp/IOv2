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
        bool operator==(const ThrowingKey& other) const { return val == other.val; }
    };

    // 132 bytes, so get() returns const LargeValue* rather than an optional.
    struct LargeValue
    {
        int val;
        char padding[128];
    };

    // Fault injection: hashing throws on the throw_at-th call.
    struct HashThrowingKey
    {
        int val;
        static inline int hash_count = 0;
        static inline int throw_at = -1;

        bool operator==(const HashThrowingKey&) const = default;
    };

    // Fault injection: == throws on the throw_at-th call. Hashing never throws, and puts every
    // key in one bucket, so that a rehash has keys to compare.
    struct EqThrowingKey
    {
        int val;
        static inline int eq_count = 0;
        static inline int throw_at = -1;

        bool operator==(const EqThrowingKey& other) const
        {
            if (throw_at != -1 && ++eq_count >= throw_at)
                throw std::runtime_error("Simulated == failure");
            return val == other.val;
        }
    };

    // Fault injection: == is noexcept, but yields a class whose conversion to bool throws on the
    // throw_at-th call. Hashing puts every key in one bucket, as for EqThrowingKey.
    struct ConvThrowingKey
    {
        int val;
        static inline int conv_count = 0;
        static inline int throw_at = -1;

        struct result
        {
            bool v;
            operator bool() const
            {
                if (throw_at != -1 && ++conv_count >= throw_at)
                    throw std::runtime_error("Simulated conversion failure");
                return v;
            }
            bool operator!() const { return !static_cast<bool>(*this); }
        };

        // A rewritten != needs an == that yields bool, so != is spelled out.
        result operator==(const ConvThrowingKey& other) const noexcept { return {val == other.val}; }
        result operator!=(const ConvThrowingKey& other) const noexcept { return {val != other.val}; }
    };

    // Fault injection: == is noexcept and yields a class with a nothrow explicit operator bool,
    // which static_cast<bool> picks, and an implicit conversion to int that throws on the
    // throw_at-th call, which a copy-initialization of bool goes through, as std::equal_to's
    // return does. Hashing puts every key in one bucket, as for EqThrowingKey.
    struct ImplicitConvThrowingKey
    {
        int val;
        static inline int conv_count = 0;
        static inline int throw_at = -1;

        struct result
        {
            bool v;
            explicit operator bool() const noexcept { return v; }
            operator int() const
            {
                if (throw_at != -1 && ++conv_count >= throw_at)
                    throw std::runtime_error("Simulated implicit conversion failure");
                return v ? 1 : 0;
            }
            bool operator!() const noexcept { return !v; }
        };

        result operator==(const ImplicitConvThrowingKey& other) const noexcept { return {val == other.val}; }
        result operator!=(const ImplicitConvThrowingKey& other) const noexcept { return {val != other.val}; }
    };

    // Fault injection: hashing is noexcept, but yields a class whose conversion to size_t throws
    // on the throw_at-th call. unordered_key admits it, while std::hash's own requirements want
    // size_t itself.
    struct HashConvThrowingKey
    {
        int val;
        static inline int conv_count = 0;
        static inline int throw_at = -1;

        struct hash_value
        {
            std::size_t v;
            operator std::size_t() const
            {
                if (throw_at != -1 && ++conv_count >= throw_at)
                    throw std::runtime_error("Simulated hash conversion failure");
                return v;
            }
        };

        bool operator==(const HashConvThrowingKey&) const = default;
    };

    // Fault injection: hashing is noexcept and yields a class with two ways to size_t: an
    // implicit operator int that never throws, and an explicit operator size_t that throws on the
    // throw_at-th call. A copy-initialization takes the first; the MSVC STL's static_cast, a
    // direct-initialization, the second.
    struct ExplicitHashConvThrowingKey
    {
        int val;
        static inline int conv_count = 0;
        static inline int throw_at = -1;

        struct hash_value
        {
            std::size_t v;
            // NOLINTNEXTLINE(cppcoreguidelines-explicit-constructor): the implicit way is the point
            operator int() const noexcept { return static_cast<int>(v); }
            explicit operator std::size_t() const
            {
                if (throw_at != -1 && ++conv_count >= throw_at)
                    throw std::runtime_error("Simulated explicit hash conversion failure");
                return v;
            }
        };

        bool operator==(const ExplicitHashConvThrowingKey&) const = default;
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
    std::size_t operator()(const ThrowingKey& k) const { return hash<int>{}(k.val); }
};

template <>
struct std::hash<HashThrowingKey>
{
    std::size_t operator()(const HashThrowingKey& k) const
    {
        if (HashThrowingKey::throw_at != -1
            && ++HashThrowingKey::hash_count >= HashThrowingKey::throw_at)
            throw std::runtime_error("Simulated hash failure");
        return hash<int>{}(k.val);
    }
};

template <>
struct std::hash<EqThrowingKey>
{
    std::size_t operator()(const EqThrowingKey&) const noexcept { return 0; }
};

template <>
struct std::hash<ConvThrowingKey>
{
    std::size_t operator()(const ConvThrowingKey&) const noexcept { return 0; }
};

template <>
struct std::hash<ImplicitConvThrowingKey>
{
    std::size_t operator()(const ImplicitConvThrowingKey&) const noexcept { return 0; }
};

template <>
struct std::hash<HashConvThrowingKey>
{
    HashConvThrowingKey::hash_value operator()(const HashConvThrowingKey& k) const noexcept
    {
        return {hash<int>{}(k.val)};
    }
};

static_assert(IOv2::unordered_key<ConvThrowingKey>);
static_assert(IOv2::unordered_key<ImplicitConvThrowingKey>);
template <>
struct std::hash<ExplicitHashConvThrowingKey>
{
    ExplicitHashConvThrowingKey::hash_value operator()(const ExplicitHashConvThrowingKey& k) const noexcept
    {
        return {static_cast<std::size_t>(k.val)};
    }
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

static_assert(IOv2::unordered_key<HashConvThrowingKey>);
static_assert(IOv2::unordered_key<ExplicitHashConvThrowingKey>);
// The call and the copy-initialization are nothrow; the direct-initialization is not.
static_assert(std::is_nothrow_convertible_v<ExplicitHashConvThrowingKey::hash_value, std::size_t>);
static_assert(!noexcept(static_cast<std::size_t>(std::declval<const ExplicitHashConvThrowingKey::hash_value&>())));
// The call is nothrow; the conversion a map makes of its result is not.
static_assert(std::is_nothrow_invocable_v<const std::hash<HashConvThrowingKey>&, const HashConvThrowingKey&>);
static_assert(!std::is_nothrow_convertible_v<HashConvThrowingKey::hash_value, std::size_t>);
// The two conversions a cache has to ask about part ways here.
static_assert(noexcept(static_cast<bool>(std::declval<const ImplicitConvThrowingKey&>() ==
                                         std::declval<const ImplicitConvThrowingKey&>())));
static_assert(!std::is_nothrow_convertible_v<ImplicitConvThrowingKey::result, bool>);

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

// The keys' trip wires are static, so a case that left one armed would derail
// whichever case ran next. The fixture disarms them on both sides instead of
// trusting each case to clean up after itself.
class LruCacheFaultInjection : public ::testing::Test
{
protected:
    void SetUp() override { disarm_all(); }
    void TearDown() override { disarm_all(); }

    static void disarm_all()
    {
        arm(-1);
        arm_hash(-1);
        arm_eq(-1);
        arm_conv(-1);
        arm_implicit_conv(-1);
        arm_hash_conv(-1);
        arm_explicit_hash_conv(-1);
    }

    static void arm_explicit_hash_conv(int throw_at)
    {
        ExplicitHashConvThrowingKey::conv_count = 0;
        ExplicitHashConvThrowingKey::throw_at = throw_at;
    }

    static void arm(int throw_at)
    {
        ThrowingKey::copy_count = 0;
        ThrowingKey::throw_at = throw_at;
    }

    static void arm_hash(int throw_at)
    {
        HashThrowingKey::hash_count = 0;
        HashThrowingKey::throw_at = throw_at;
    }

    static void arm_eq(int throw_at)
    {
        EqThrowingKey::eq_count = 0;
        EqThrowingKey::throw_at = throw_at;
    }

    static void arm_conv(int throw_at)
    {
        ConvThrowingKey::conv_count = 0;
        ConvThrowingKey::throw_at = throw_at;
    }

    static void arm_implicit_conv(int throw_at)
    {
        ImplicitConvThrowingKey::conv_count = 0;
        ImplicitConvThrowingKey::throw_at = throw_at;
    }

    static void arm_hash_conv(int throw_at)
    {
        HashConvThrowingKey::conv_count = 0;
        HashConvThrowingKey::throw_at = throw_at;
    }

    // A cache of 16 holds keys 1-8, and putting key 9 fails at its n-th hash (or ==) for
    // n = 1, 2, ... until the put goes through. A failed put must leave 1-8 in and 9 out, and the
    // cache must then fill up to 16 without losing a key. With moved_from, the cache is one a
    // filled cache was moved out of: its map is empty again, with the fewest buckets.
    template <typename Key>
    static void put_ninth_key_failing_each_call(bool use_put, bool moved_from)
    {
        const auto arm_key = [](int throw_at) {
            if constexpr (std::is_same_v<Key, HashThrowingKey>)
                arm_hash(throw_at);
            else if constexpr (std::is_same_v<Key, EqThrowingKey>)
                arm_eq(throw_at);
            else if constexpr (std::is_same_v<Key, ConvThrowingKey>)
                arm_conv(throw_at);
            else if constexpr (std::is_same_v<Key, ImplicitConvThrowingKey>)
                arm_implicit_conv(throw_at);
            else if constexpr (std::is_same_v<Key, ExplicitHashConvThrowingKey>)
                arm_explicit_hash_conv(throw_at);
            else
                arm_hash_conv(throw_at);
        };

        bool went_through = false;
        for (int n = 1; !went_through && n <= 1000; ++n)
        {
            SCOPED_TRACE(std::string(use_put ? "put" : "try_put") + (moved_from ? ", moved from" : "") +
                         ", call #" + std::to_string(n) + " throws");
            lru_cache<Key, int, 16> cache;
            if (moved_from)
            {
                for (int k = 1; k <= 16; ++k)
                    cache.put({k}, k);
                const lru_cache<Key, int, 16> taker(std::move(cache));
            }
            for (int k = 1; k <= 8; ++k)
                cache.put({k}, k * 10);

            arm_key(n);
            try
            {
                if (use_put)
                    cache.put({9}, 90);
                else
                    (void)cache.try_put({9}, 90);
                went_through = true;
            }
            catch (const std::runtime_error&) {}
            arm_key(-1);

            const auto present = [&](int k) { return cache.get({k}).has_value(); };
            for (int k = 1; k <= 8; ++k)
                EXPECT_TRUE(present(k)) << "key " << k;
            EXPECT_EQ(present(9), went_through);

            for (int k = 10; k <= 17; ++k)
                cache.put({k}, k * 10);
            int held = 0;
            for (int k = 1; k <= 17; ++k)
                held += present(k) ? 1 : 0;
            EXPECT_EQ(held, 16);
        }
        EXPECT_TRUE(went_through);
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

// A full cache evicts, and evicting hashes the victim's key. That used to come after the new
// item was in, outside the try: a hash throwing there left the new item in, and the cache one
// past its capacity for good. Whichever hash throws now, the new key is not left in and the
// capacity holds.
TEST_F(LruCacheFaultInjection, AHashThrowingWhileFullKeepsTheCapacity)
{
    for (const bool use_put : {true, false})
        for (int n = 1; n <= 8; ++n)
        {
            SCOPED_TRACE(std::string(use_put ? "put" : "try_put") + ", hash #" + std::to_string(n));
            lru_cache<HashThrowingKey, int, 2> cache;
            cache.put({1}, 10);
            cache.put({2}, 20);

            arm_hash(n);
            bool threw = false;
            try
            {
                if (use_put)
                    cache.put({3}, 30);
                else
                    (void)cache.try_put({3}, 30);
            }
            catch (const std::runtime_error&) { threw = true; }
            arm_hash(-1);

            const auto present = [&](int k) { return cache.get({k}).has_value() ? 1 : 0; };
            if (threw)
            {
                EXPECT_EQ(present(3), 0);
            }
            EXPECT_LE(present(1) + present(2) + present(3), 2);

            // Still a working cache of two.
            cache.put({4}, 40);
            cache.put({5}, 50);
            EXPECT_EQ(present(1) + present(2) + present(3) + present(4) + present(5), 2);
            EXPECT_EQ(cache.get({5}).value_or(-1), 50);
        }
}

// The MSVC STL's rehash hashes and compares every key again, and clears the whole map should
// either throw. Putting the ninth key into a cache of 16 grows its eight buckets, so a throw
// there used to lose every key the cache held, and leave their nodes behind to be evicted in
// place of live ones. A cache whose hash or == may throw now reserves its buckets while empty.
// Elsewhere a rehash calls neither, and these cases held before.
TEST_F(LruCacheFaultInjection, AHashThrowingInARehashLosesNoKey)
{
    for (const bool use_put : {true, false})
        for (const bool moved_from : {false, true})
            put_ninth_key_failing_each_call<HashThrowingKey>(use_put, moved_from);
}

TEST_F(LruCacheFaultInjection, AnEqualityThrowingInARehashLosesNoKey)
{
    for (const bool use_put : {true, false})
        for (const bool moved_from : {false, true})
            put_ninth_key_failing_each_call<EqThrowingKey>(use_put, moved_from);
}

// == is noexcept, but its result's conversion to bool may throw, and the MSVC STL's rehash
// compares through std::equal_to, which converts inside. The reservation used to look at == alone
// and leave this key out.
TEST_F(LruCacheFaultInjection, AConversionThrowingInARehashLosesNoKey)
{
    for (const bool use_put : {true, false})
        for (const bool moved_from : {false, true})
            put_ninth_key_failing_each_call<ConvThrowingKey>(use_put, moved_from);
}

// std::equal_to returns a == b as bool, a copy-initialization: an explicit operator bool does not
// count there, and a result that has a nothrow one besides a throwing conversion to int throws in
// the MSVC STL's rehash. The reservation used to ask static_cast<bool>, which picks the explicit
// one, and left this key out.
TEST_F(LruCacheFaultInjection, AnImplicitConversionThrowingInARehashLosesNoKey)
{
    for (const bool use_put : {true, false})
        for (const bool moved_from : {false, true})
            put_ninth_key_failing_each_call<ImplicitConvThrowingKey>(use_put, moved_from);
}

// unordered_key lets the hash return a type that only converts to size_t, and the MSVC STL's
// rehash converts it. The reservation used to ask the call alone, nothrow here, and left this
// key out: a conversion throwing in the rehash emptied the cache. libstdc++ takes such a hash
// for nothrow too, caches no hash codes, and converts again in a noexcept function as it links
// a node in: the process ends there, whatever the cache does.
TEST_F(LruCacheFaultInjection, AHashConversionThrowingInARehashLosesNoKey)
{
#if defined(__GLIBCXX__)
    GTEST_SKIP() << "libstdc++ ends the process when this conversion throws";
#else
    for (const bool use_put : {true, false})
        for (const bool moved_from : {false, true})
            put_ninth_key_failing_each_call<HashConvThrowingKey>(use_put, moved_from);
#endif
}

// The hash's result converts to size_t two ways, and the MSVC STL's rehash takes the explicit
// one, which may throw. Whether to reserve was once decided by predicting that, and the
// prediction asked the implicit conversion only: the cache did not reserve, and a throw in the
// rehash emptied it. Every cache within the limit reserves now. libstdc++ and libc++ convert by
// copy-initialization, never reach the explicit one, and so never throw here.
TEST_F(LruCacheFaultInjection, AnExplicitHashConversionThrowingInARehashLosesNoKey)
{
    for (const bool use_put : {true, false})
        for (const bool moved_from : {false, true})
            put_ninth_key_failing_each_call<ExplicitHashConvThrowingKey>(use_put, moved_from);
}

// A cache within the limit reserves its buckets while empty, whatever its hash and == may throw,
// and so never rehashes: no put hashes more than a few keys. A rehash would hash every key the
// map holds (the MSVC STL always, libstdc++ for a nothrow hash, whose codes it does not keep).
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

// A cache whose hash may throw used to reserve its whole capacity on its first put. Too large a
// capacity failed that reservation on every put, and the cache stayed empty; at SIZE_MAX the
// standard libraries' reserve converts 2^64 to size_t, which is undefined. Past a limit, the
// cache now grows as it fills, as it did before the reservation.
template <std::size_t Capacity>
static void expect_a_large_cache_to_work()
{
    lru_cache<HashThrowingKey, int, Capacity> cache;
    for (int k = 1; k <= 100; ++k)
        cache.put({k}, k * 10);
    for (int k = 1; k <= 100; ++k)
        EXPECT_EQ(cache.get({k}).value_or(-1), k * 10) << "key " << k;
}

TEST(LruCache, AVeryLargeCapacityWithAThrowingHashWorks)
{
    // Too many buckets to allocate: 2^40 where size_t has 64 bits, 2^30 where it has 32.
    expect_a_large_cache_to_work<std::size_t{1} << (sizeof(std::size_t) >= 8 ? 40 : 30)>();
    expect_a_large_cache_to_work<static_cast<std::size_t>(-1)>();
}

// A cache past the limit has no reservation, and on the MSVC STL a throw in a rehash clears its
// map. The rollback then clears the list as well: the cache loses its keys, but none is left as
// a node the map has lost, to be put again as a duplicate or evicted in place of a live entry.
// Elsewhere the rehash calls no hash, and the keys stay.
TEST_F(LruCacheFaultInjection, ALargeCacheStaysConsistentWhenARehashThrows)
{
    constexpr std::size_t capacity = (std::size_t{1} << 16) + 1;
    constexpr int cap = static_cast<int>(capacity);

    for (const bool use_put : {true, false})
    {
        bool went_through = false;
        for (int n = 1; !went_through && n <= 1000; ++n)
        {
            SCOPED_TRACE(std::string(use_put ? "put" : "try_put") + ", hash #" + std::to_string(n));
            lru_cache<HashThrowingKey, int, capacity> cache;
            for (int k = 1; k <= 8; ++k)
                cache.put({k}, k * 10);

            arm_hash(n);
            try
            {
                if (use_put)
                    cache.put({9}, 90);
                else
                    (void)cache.try_put({9}, 90);
                went_through = true;
            }
            catch (const std::runtime_error&) {}
            arm_hash(-1);

            const auto present = [&](int k) { return cache.get({k}).has_value(); };
            int held = 0;
            for (int k = 1; k <= 8; ++k)
                held += present(k) ? 1 : 0;
            EXPECT_TRUE(held == 0 || held == 8) << held << " of keys 1-8 held";
            EXPECT_EQ(present(9), went_through);
            if (went_through)
                continue;

            // Fill the cache with keys 1 to cap. An orphaned node would be evicted on the way,
            // and take the live entry of its key with it.
            for (int k = 1; k <= cap; ++k)
                cache.put({k}, k);
            int missing = 0;
            for (int k = 1; k <= cap; ++k)
                missing += cache.get({k}) == k ? 0 : 1;
            EXPECT_EQ(missing, 0);

            // Still a cache of cap: one more key evicts the least recently used, key 1.
            cache.put({cap + 1}, 0);
            EXPECT_FALSE(present(1));
            EXPECT_TRUE(present(2));
        }
        EXPECT_TRUE(went_through);
    }
}

// A full cache evicts, and the MSVC STL's erase by key calls == under a noexcept that only looks
// at the hash: an == throwing there used to end the process instead of reaching the rollback.
// The eviction now finds the item first and erases it by iterator. Whichever comparison throws,
// the new key is not left in and the capacity holds.
template <typename Key, typename Arm>
static void put_into_a_full_cache_failing_each_comparison(Arm arm_key)
{
    for (const bool use_put : {true, false})
    {
        bool went_through = false;
        for (int n = 1; !went_through && n <= 100; ++n)
        {
            SCOPED_TRACE(std::string(use_put ? "put" : "try_put") + ", comparison #" + std::to_string(n));
            lru_cache<Key, int, 2> cache;
            cache.put({1}, 10);
            cache.put({2}, 20);

            arm_key(n);
            try
            {
                if (use_put)
                    cache.put({3}, 30);
                else
                    (void)cache.try_put({3}, 30);
                went_through = true;
            }
            catch (const std::runtime_error&) {}
            arm_key(-1);

            const auto present = [&](int k) { return cache.get({k}).has_value() ? 1 : 0; };
            EXPECT_EQ(present(3), went_through ? 1 : 0);
            EXPECT_LE(present(1) + present(2) + present(3), 2);

            // Still a working cache of two.
            cache.put({4}, 40);
            cache.put({5}, 50);
            EXPECT_EQ(present(1) + present(2) + present(3) + present(4) + present(5), 2);
            EXPECT_EQ(cache.get({5}).value_or(-1), 50);
        }
        EXPECT_TRUE(went_through);
    }
}

TEST_F(LruCacheFaultInjection, AnEqualityThrowingWhileFullIsRolledBack)
{
    put_into_a_full_cache_failing_each_comparison<EqThrowingKey>([](int n) { arm_eq(n); });
}

TEST_F(LruCacheFaultInjection, AConversionThrowingWhileFullIsRolledBack)
{
    put_into_a_full_cache_failing_each_comparison<ConvThrowingKey>([](int n) { arm_conv(n); });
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
    // A key whose hash, and a value whose copy, call a hook once when one is set.
    struct hooked_key
    {
        int val;
        static inline std::function<void()> on_hash;
        bool operator==(const hooked_key&) const = default;
    };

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

template <>
struct std::hash<hooked_key>
{
    std::size_t operator()(const hooked_key& k) const
    {
        if (const auto call = std::exchange(hooked_key::on_hash, nullptr))
            call();
        return hash<int>{}(k.val);
    }
};

// A call into the cache from user code one of its calls runs would find it half changed. It is
// refused with std::logic_error before it changes anything, and the outer call fails with it.
TEST(LruCacheBusy, ACallFromTheHashIsRefused)
{
    lru_cache<hooked_key, int, 4> cache;
    cache.put(hooked_key{1}, 10);

    bool refused = false;
    hooked_key::on_hash = [&] {
        try { (void)cache.get(hooked_key{1}); }
        catch (const std::logic_error&) { refused = true; throw; }
    };
    EXPECT_THROW(cache.put(hooked_key{2}, 20), std::logic_error);
    EXPECT_TRUE(refused);
    hooked_key::on_hash = nullptr;

    EXPECT_EQ(cache.get(hooked_key{1}).value_or(-1), 10);
    EXPECT_FALSE(cache.get(hooked_key{2}).has_value());
    cache.put(hooked_key{2}, 20);   // and the cache is not left busy
    EXPECT_EQ(cache.get(hooked_key{2}).value_or(-1), 20);
}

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
    std::size_t operator()(const calling_key& k) const noexcept { return hash<int>{}(k.v); }
};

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
#endif
