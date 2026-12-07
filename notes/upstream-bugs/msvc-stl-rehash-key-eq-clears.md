# Microsoft STL — an insertion that rehashes an unordered container clears it when `key_eq` throws during the rehash

- **Upstream tracker**: <https://github.com/microsoft/STL/issues/6596>
- **Upstream project / component**: Microsoft STL, `<xhash>` (the unordered containers)
- **Bug ID**: Issue #6596
- **Reported**: 2026-12-04 17:28 UTC by liwei-cpp
- **Last modified upstream**: 2026-12-04 17:28 UTC (checked 2026-12-04)
- **Current status**: `Open` — just filed; no labels, assignee or comments yet.

[中文](#中文) | [English](#english)

---

## 中文

### 创建时间

2026-12-04 17:28 UTC。第三轮 `common/` 审查的问题 5（`lru_cache` 的 rehash，`notes/checked-epoch-02.md` 条目 54）里，审查员的探针显示 MSVC STL 在 rehash 时 hash 或 `==` 抛出会清空哈希表；对照标准后确认 `==` 那一半违反 [unord.req.except]/2。提交前在 microsoft/STL 的 issue 里按 rehash、`_Clear_guard`、unordered 加异常等关键词查过，没有现成报告；在 GitHub Actions 的 `windows-latest`（cl 19.52.37029，`_MSVC_STL_UPDATE` 202609）与 `windows-2022`（cl 19.44.35230，202503）上复现，并核对 `main` 上的代码未变。

### 当前状态

`Open`，刚提交，尚无标签、指派人或评论（2026-12-04 核对）。后续以上游链接为准：<https://github.com/microsoft/STL/issues/6596>。

### Bug 描述

[[unord.req.except]/2](https://eel.is/c++draft/unord.req.except#2)：插入单个元素的 `insert` 或 `emplace` 里，容器的 hash 函数以外的任何操作抛出异常时，插入没有效果。

MSVC STL 的无序容器不缓存哈希值。插入使负载因子超过上限时，`_Forced_rehash` 把每个元素重新放进桶里：先用 hash 算出桶号，桶里已有元素时再用 `key_eq` 与它们比较，以便把等价元素放在一起（提交 `0cabaf3c` 的 [`xhash` L1658](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L1658)、[L1674](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L1674)、[L1697](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L1697)）。整段处在一个守卫之下（[L1649](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L1649)–[L1708](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L1708)），中途抛出时守卫清空容器。于是 `key_eq` 在这里抛出时，抛出异常的那次插入删掉了容器原有的全部元素。hash 函数抛出不在这一段的保证之内，所以只有 `key_eq` 一半是缺陷。

复现：所有键的 hash 都是 0，容器装到负载上限，再插入一个键，并让 `operator==` 第 n 次调用时抛出，n 从 1 递增直到插入成功。

| 实现 | rehash | 抛出后容器被改变的次数 |
|---|---|---|
| MSVC STL（cl 19.52、19.44；默认、`/MTd`、`/MD`） | 8 → 64 桶 | 28 次（rehash 里的 28 次比较），每次都从 8 个元素变成 0 个 |
| libstdc++ | 13 → 29 桶 | 0 |
| libc++ | 2 → 5 桶 | 0 |

libstdc++ 与 libc++ 在节点里缓存哈希值，rehash 时既不调 hash 也不调 `key_eq`。复现程序（自行编写，只用标准头文件）见上游 issue，未纳入本仓库。

### IOv2 的处理

**已规避，用户基本不受影响**（PR #607；大容量缓存的例外见下）。

- 受影响的是 `lru_cache`：它的回滚只撤掉链表里的新项，哈希表被清空后链表 N 项、哈希表 0 项，违反它的 @note（抛出时最多丢掉最久未使用的一项）。库内两个实例的 hash 与 `==` 都是 noexcept，触发不了。
- 规避：键的 hash 或 `==` 可能抛出时，`put`/`try_put` 在改动之前、哈希表为空时先 `reserve(Capacity)`。空表 rehash 两者都不调，之后哈希表也不再 rehash。标准允许的 hash 一半也一并避开。
- 用例 `LruCacheFaultInjection.AHashThrowingInARehashLosesNoKey` 与 `AnEqualityThrowingInARehashLosesNoKey` 在 MSVC 上锁住这一点（改前的头文件上都失败）。
- 2026-12-07 起（`notes/checked-epoch-02.md` 条目 68）只在 `Capacity <= 65536` 时预留：容量更大时预留会按容量占内存或每次插入都分配失败，`SIZE_MAX` 时标准库内还有未定义行为。这类大缓存照旧按需增长，在 MSVC 上仍可能遇到本 bug；回滚发现哈希表被清空时把链表一并清空，缓存丢掉全部内容，但保持一致、可用。`@note` 写明了这个例外，用例 `ALargeCacheStaysConsistentWhenARehashThrows`。
- 上游修复后规避仍应保留：hash 抛出的情形标准本就允许清空，而规避对任何实现都成立，代价只落在 hash 或 `==` 可能抛出的键类型上。

---

## English

### Created at

2026-12-04 17:28 UTC. Found through issue 5 of the third `common/` review round (`lru_cache` and rehashing, entry 54 of `notes/checked-epoch-02.md`): the reviewer's probes showed that on the MSVC STL a hash or `==` throwing during a rehash empties the map, and the `==` half violates [unord.req.except]/2. Before filing, the microsoft/STL issues were searched for rehash, `_Clear_guard`, and unordered plus exceptions, with no existing report. The bug was reproduced with cl.exe on the GitHub Actions `windows-latest` (cl 19.52.37029, `_MSVC_STL_UPDATE` 202609) and `windows-2022` (cl 19.44.35230, 202503) runners, and the code on `main` was checked to be unchanged.

### Current status

`Open`, just filed; no labels, assignee or comments yet (checked 2026-12-04). The upstream link is authoritative from here on: <https://github.com/microsoft/STL/issues/6596>.

### Bug description

[[unord.req.except]/2](https://eel.is/c++draft/unord.req.except#2): if an exception is thrown by any operation other than the container's hash function from within an `insert` or `emplace` function inserting a single element, the insertion has no effect.

The MSVC STL's unordered containers cache no hash codes. When an insertion pushes the load factor past its maximum, `_Forced_rehash` places every element again: the hash gives its bucket, and if the bucket already holds elements, `key_eq` compares it with them, to keep equivalent elements together (commit `0cabaf3c`, [`xhash` L1658](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L1658), [L1674](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L1674), [L1697](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L1697)). All of it runs under a guard ([L1649](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L1649)–[L1708](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L1708)) that clears the container should anything throw. So when `key_eq` throws there, the insertion that threw has removed every element the container held. A throwing hash function falls outside the guarantee, so only the `key_eq` half is a defect.

Reproducer: every key hashes to 0, the container is filled up to its maximum load factor, and one more key is inserted with the n-th call of `operator==` throwing, for n = 1, 2, ... until the insertion goes through.

| Implementation | Rehash | Insertions that threw and changed the container |
|---|---|---|
| MSVC STL (cl 19.52, 19.44; default, `/MTd`, `/MD`) | 8 → 64 buckets | 28 (the 28 comparisons inside the rehash), each from 8 elements to 0 |
| libstdc++ | 13 → 29 buckets | 0 |
| libc++ | 2 → 5 buckets | 0 |

libstdc++ and libc++ cache the hash code in each node, and call neither the hash nor `key_eq` during a rehash. The reproducer (written for the report, standard headers only) is in the upstream issue and is not kept in this repository.

### What IOv2 does

**Worked around; users are mostly unaffected** (PR #607; for the exception of large caches see below).

- `lru_cache` was affected: its rollback takes only the new node off the list, so once the map was cleared the list held N items and the map none, against its @note (a throw loses at most the least recently used item). The library's own two instances have `noexcept` hash and `==`, and cannot reach it.
- The workaround: when the key's hash or `==` may throw, `put`/`try_put` reserve `Capacity` buckets while the map is empty, before changing anything. An empty map rehashes without calling either, and the map never rehashes after that. The hash half, which the Standard allows, is avoided too.
- The cases `LruCacheFaultInjection.AHashThrowingInARehashLosesNoKey` and `AnEqualityThrowingInARehashLosesNoKey` lock this in on the MSVC STL (both fail with the header from before).
- Since 2026-12-07 (entry 68 of `notes/checked-epoch-02.md`) the reservation is made only for `Capacity <= 65536`: past that it took memory in proportion to the capacity or failed on every insert, and at `SIZE_MAX` the standard libraries' `reserve` is undefined. Such a large cache grows as it fills and can still meet this bug on the MSVC STL; should the rollback find the map cleared, it clears the list as well, and the cache loses its contents but stays consistent and usable. The `@note` states the exception; the case `ALargeCacheStaysConsistentWhenARehashThrows` covers it.
- The workaround should stay even once upstream is fixed: the Standard allows clearing when the hash throws, and the workaround holds on any implementation, at a cost only to key types whose hash or `==` may throw.
