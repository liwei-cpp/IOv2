# LLVM libc++ — self-move-assigning an unordered container hands the bucket array back with a size of 0

- **Upstream tracker**: <https://github.com/llvm/llvm-project/issues/250386>
- **Upstream project / component**: LLVM / libc++, `<__hash_table>` (the unordered containers)
- **Bug ID**: Issue #250386
- **Reported**: 2026-12-08 23:12 UTC by liwei-cpp
- **Last modified upstream**: 2026-12-08 23:12 UTC (checked 2026-12-08)
- **Current status**: `Open` — just filed; no labels, assignee or comments yet.

[中文](#中文) | [English](#english)

---

## 中文

### 创建时间

2026-12-08 23:12 UTC。来源是第四轮 `common/` 审查的存疑 A S-2：`prefix_tree` 节点的移动赋值是默认生成的，自移动时会经 `std::unordered_map` 的移动赋值把子树清空。核实时读 libc++ 源码发现，`unordered_map` 自移动不只会清空内容，还会以大小 0 归还桶数组。提交前在 llvm-project 的 issue 里按 self-move、`__hash_table`、unordered_map 移动赋值等关键词查过，没有现成报告，只有总括性的 [#99971](https://github.com/llvm/llvm-project/issues/99971)（LWG2468，库类型的自移动赋值，未关闭）。

已在 GitHub Actions 上复现：`ubuntu-latest`（Ubuntu clang 21.1.8，`_LIBCPP_VERSION` 210108）与 `macos-latest`（Apple clang 21.0.0，`_LIBCPP_VERSION` 210106，arm64）。探针分支是 `probe/libcxx-self-move`，run 48181269426，跑完后已删除。也核对过上游 `main` 的代码没有变（`2df88737`，2026-12-08）。

### 当前状态

`Open`，刚提交，尚无标签、指派人或评论（2026-12-08 核对）。后续以上游链接为准：<https://github.com/llvm/llvm-project/issues/250386>。

### Bug 描述

[[res.container]](https://eel.is/c++draft/res.container)、[LWG2468](https://cplusplus.github.io/LWG/issue2468)：容器自移动赋值后处于"有效但未指定"的状态，所以内容被清空是合规的。但 [[allocator.requirements.general]](https://eel.is/c++draft/allocator.requirements.general) 要求 `a.deallocate(p, n)` 中的 `n` 等于分配 `p` 时传给 `allocate` 的值。libc++ 的 unordered 容器自移动后违反了这一条。

位置是 `__hash_table` 的 `__move_assign(__u, true_type)`（[`2df88737` L1320–L1339](https://github.com/llvm/llvm-project/blob/2df8873749d4f7076e55ba8e560604aee7e0d607/libcxx/include/__hash_table#L1320)）。它不检查 `this == &__u`，依次做了下面这些事：

1. `clear()` 销毁全部节点。
2. 从 `__u` 取出桶数组指针，交给自己。自移动时取出和交回的是同一个指针，所以这一步什么也不归还。
3. 把 `__u` 的桶数组大小抄给自己。
4. 把 `__u` 的桶数组大小置 0。自移动时 `__u` 就是自己，所以自己记录的大小也变成了 0。

此后容器仍持有原来那块桶数组，记录的大小却是 0，`bucket_count()` 返回 0。容器析构或下一次 rehash 时，桶数组经 `__bucket_list_deallocator`（[L521](https://github.com/llvm/llvm-project/blob/2df8873749d4f7076e55ba8e560604aee7e0d607/libcxx/include/__hash_table#L521)）以 `deallocate(p, 0)` 归还，而它分配时的大小是非零的。

`operator=(__hash_table&&)`（[L1366–L1373](https://github.com/llvm/llvm-project/blob/2df8873749d4f7076e55ba8e560604aee7e0d607/libcxx/include/__hash_table#L1366)）在分配器 propagate 时直接走这一分支；不 propagate 时走 `false_type` 分支，但自己的分配器总和自己相等，于是也转到这里。所以任何分配器都会触发。用 `std::allocator` 时 `operator delete` 不看大小，问题看不出来；分配器按 `n` 分池，或开了 sized deallocation 的检查，就会出错。

复现：用一个检查分配器，记录每次 `allocate` 的 `n`，并在 `deallocate` 时比对。往 `unordered_map` 放 100 个元素，再经引用做一次自移动赋值。

| 实现 | 自移动前 | 自移动后 | 归还桶数组 |
|---|---|---|---|
| libc++ 21.1.8（Ubuntu，x86_64） | size 100，bucket_count 197 | size 0，bucket_count 0 | `deallocate(p, 0)`，分配时 n = 197 |
| libc++ 21.1.6（Apple，arm64） | size 100，bucket_count 197 | size 0，bucket_count 0 | `deallocate(p, 0)`，分配时 n = 197 |
| libstdc++（gcc，对照） | size 100，bucket_count 127 | 不变 | 大小一致 |

建议的修法：在 `__move_assign(__u, true_type)`（或 `operator=`）开头判断 `this != std::addressof(__u)`，相等就直接返回。这样也顺带保留了内容，和 libstdc++ 的 `unordered_map` 一致。复现程序（自行编写，只用标准头文件）见下方英文部分，也附在上游 issue 里。

### IOv2 的处理

**已规避，用户不受影响**（分支 `fix/self-move-keeps-state`，A S-2）。

- 受影响的是 `prefix_tree`：节点用 `std::unordered_map` 存子节点，默认生成的移动赋值在 libc++ 上自移动会清空整棵树，并以大小 0 归还桶数组。
- 规避：节点的移动赋值改为手写，先判断自赋值，再逐个成员移动，所以 `unordered_map` 的自移动赋值走不到。这是 IOv2 统一约定"自移动不改变对象"的一部分，对其它 11 个类型也做了同样的修改。
- 上游修复后规避仍应保留：标准对自移动只要求"有效但未指定"，IOv2 的约定比标准严格。

---

## English

### Created at

2026-12-08 23:12 UTC. Found through doubt A S-2 of the fourth `common/` review round: the move assignment of `prefix_tree`'s node was defaulted, so a self-move went through `std::unordered_map`'s move assignment and emptied the subtree. Reading the libc++ source while checking this showed that a self-moved `unordered_map` does more than lose its contents: it also hands its bucket array back with a size of 0. Before filing, the llvm-project issues were searched for self-move, `__hash_table`, and unordered_map move assignment, with no existing report beyond the umbrella issue [#99971](https://github.com/llvm/llvm-project/issues/99971) (LWG2468, self-move-assignment of library types, open).

The bug was reproduced on the GitHub Actions `ubuntu-latest` runner (Ubuntu clang 21.1.8, `_LIBCPP_VERSION` 210108) and `macos-latest` runner (Apple clang 21.0.0, `_LIBCPP_VERSION` 210106, arm64), through probe branch `probe/libcxx-self-move`, run 48181269426, deleted afterwards. The code on upstream `main` was checked to be unchanged (`2df88737`, 2026-12-08).

### Current status

`Open`, just filed; no labels, assignee or comments yet (checked 2026-12-08). The upstream link is authoritative from here on: <https://github.com/llvm/llvm-project/issues/250386>.

### Bug description

Under [[res.container]](https://eel.is/c++draft/res.container) and [LWG2468](https://cplusplus.github.io/LWG/issue2468), a container left by self-move-assignment is valid but unspecified, so losing the contents conforms. But [[allocator.requirements.general]](https://eel.is/c++draft/allocator.requirements.general) requires the `n` of `a.deallocate(p, n)` to equal the value passed to `allocate` when `p` was obtained, and libc++'s unordered containers break that after a self-move.

The cause is `__hash_table`'s `__move_assign(__u, true_type)` ([`2df88737` L1320–L1339](https://github.com/llvm/llvm-project/blob/2df8873749d4f7076e55ba8e560604aee7e0d607/libcxx/include/__hash_table#L1320)). It does not check for `this == &__u`, and does the following in turn:

1. `clear()` destroys every node.
2. It takes the bucket array pointer out of `__u` and gives it to itself. On a self-move the pointer taken out and the one put back are the same, so this step hands nothing back.
3. It copies `__u`'s bucket array size to itself.
4. It sets `__u`'s bucket array size to 0. On a self-move `__u` is the container itself, so its own recorded size becomes 0 as well.

The container then still holds the original bucket array, but records its size as 0, and `bucket_count()` returns 0. When the container is destroyed or next rehashes, `__bucket_list_deallocator` ([L521](https://github.com/llvm/llvm-project/blob/2df8873749d4f7076e55ba8e560604aee7e0d607/libcxx/include/__hash_table#L521)) hands the array back with `deallocate(p, 0)`, although it was allocated with a nonzero size.

`operator=(__hash_table&&)` ([L1366–L1373](https://github.com/llvm/llvm-project/blob/2df8873749d4f7076e55ba8e560604aee7e0d607/libcxx/include/__hash_table#L1366)) takes this branch directly when the allocator propagates. When it does not, the `false_type` branch runs, but a container's allocator always compares equal to itself, so that branch forwards here too. So every allocator is affected. With `std::allocator` nothing shows, because `operator delete` ignores the size; it goes wrong with an allocator that pools by `n`, or under sized-deallocation checking.

| Implementation | Before the self-move | After | The bucket array handed back |
|---|---|---|---|
| libc++ 21.1.8 (Ubuntu, x86_64) | size 100, bucket_count 197 | size 0, bucket_count 0 | `deallocate(p, 0)`, allocated with n = 197 |
| libc++ 21.1.6 (Apple, arm64) | size 100, bucket_count 197 | size 0, bucket_count 0 | `deallocate(p, 0)`, allocated with n = 197 |
| libstdc++ (gcc, for comparison) | size 100, bucket_count 127 | unchanged | sizes match |

The suggested fix: return early from `__move_assign(__u, true_type)` (or from `operator=`) when `this == std::addressof(__u)`. That also keeps the contents, as libstdc++'s `unordered_map` does.

Reproducer (written for the report, standard headers only):

```cpp
// Self-move-assigning a std::unordered_map hands its bucket array back to the allocator with
// a size of 0, although it was allocated with a size of N: a violation of
// [allocator.requirements] (deallocate(p, n): n shall equal the value passed to allocate).
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <unordered_map>
#include <utility>

static std::map<void*, std::size_t> g_live;   // pointer -> n it was allocated with
static int g_bad = 0;

template <class T>
struct checking_allocator
{
    using value_type = T;
    checking_allocator() = default;
    template <class U> checking_allocator(const checking_allocator<U>&) noexcept {}

    T* allocate(std::size_t n)
    {
        T* p = std::allocator<T>{}.allocate(n);
        g_live[p] = n;
        return p;
    }
    void deallocate(T* p, std::size_t n)
    {
        auto it = g_live.find(p);
        if (it == g_live.end() || it->second != n)
        {
            std::printf("deallocate(%p, %zu): allocated with n = %zu\n", static_cast<void*>(p), n,
                        it == g_live.end() ? std::size_t(0) : it->second);
            ++g_bad;
        }
        if (it != g_live.end())
        {
            std::allocator<T>{}.deallocate(p, it->second);
            g_live.erase(it);
        }
    }
    template <class U> bool operator==(const checking_allocator<U>&) const noexcept { return true; }
};

int main()
{
    {
        std::unordered_map<int, int, std::hash<int>, std::equal_to<int>,
                           checking_allocator<std::pair<const int, int>>> m;
        for (int i = 0; i < 100; ++i)
            m.emplace(i, i);
        std::printf("before: size %zu, bucket_count %zu\n", m.size(), m.bucket_count());
        auto& alias = m;
        m = std::move(alias);   // self-move-assignment
        std::printf("after:  size %zu, bucket_count %zu\n", m.size(), m.bucket_count());
    }   // the bucket array is handed back here
    std::printf("mismatched deallocations: %d\n", g_bad);
    return g_bad == 0 ? 0 : 1;
}
```

Built with `clang++ -std=c++20 -stdlib=libc++`, it prints on both runners:

```
before: size 100, bucket_count 197
after:  size 0, bucket_count 0
deallocate(0x..., 0): allocated with n = 197
mismatched deallocations: 1
```

### What IOv2 does

**Worked around; users are not affected** (branch `fix/self-move-keeps-state`, A S-2).

- `prefix_tree` was affected: its node keeps its children in a `std::unordered_map`, and the defaulted move assignment, on a self-move under libc++, emptied the whole tree and handed the bucket array back with a size of 0.
- The workaround: the node's move assignment is now hand-written, checks for self-assignment, and moves member by member, so the `unordered_map`'s self-move-assignment is never reached. This is part of IOv2's convention that a self-move changes nothing, applied to 11 other types as well.
- The workaround stays after an upstream fix: the standard asks only for valid but unspecified on a self-move, and IOv2's convention is stricter.
