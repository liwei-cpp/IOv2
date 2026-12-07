# Microsoft STL — `erase(key)` on a container of unique keys is `noexcept` when `key_eq` can throw, so a throwing `key_eq` calls `terminate()`

- **Upstream tracker**: <https://github.com/microsoft/STL/issues/6601>
- **Upstream project / component**: Microsoft STL, `<xhash>` (the unordered containers)
- **Bug ID**: Issue #6601
- **Reported**: 2026-12-07 16:48 UTC by liwei-cpp
- **Last modified upstream**: 2026-12-07 16:48 UTC (checked 2026-12-07)
- **Current status**: `Open` — just filed; no labels, assignee or comments yet.

[中文](#中文) | [English](#english)

---

## 中文

### 创建时间

2026-12-07 16:48 UTC。第四轮 `common/` 审查的问题 2（`lru_cache` 驱逐时 `==` 抛出即进程终止，`notes/checked-epoch-02.md` 条目 70）里，审查员发现 MSVC STL 的 `erase(key)` 对唯一键容器只按 hash 判 noexcept；报告的存疑 E S-1 认为值得报上游。提交前在 microsoft/STL 的 issue 与 PR 里按 `_Noexcept_heterogeneous_erasure`、erase 加 noexcept、key_eq 加 terminate 等关键词查过，没有现成报告；在 GitHub Actions 的 `windows-latest`（cl 19.52.37029，`_MSVC_STL_UPDATE` 202609）与 `windows-2022`（cl 19.44.35230，202503）上复现（探针分支 `probe/msvc-erase-noexcept`，run 47870406018，报告后删除），并核对 `main` 上的代码未变（`e1ed3026`）。

### 当前状态

`Open`，刚提交，尚无标签、指派人或评论（2026-12-07 核对）。后续以上游链接为准：<https://github.com/microsoft/STL/issues/6601>。

### Bug 描述

[[unord.req.except]/1](https://eel.is/c++draft/unord.req.except#1)：`erase(k)` 不抛异常，除非异常来自容器的 `Hash` 或 `Pred` 对象。也就是说，`key_eq` 抛出的异常可以从 `erase(k)` 传出。

MSVC STL 给 `erase(const key_type&)` 与 C++23 的异构 `erase(K&&)` 加了"加强"的 noexcept，条件是内部 `_Erase` 的 noexcept；`_Erase` 的条件对唯一键容器只要求 hash 不抛，对多键容器才另外要求 `key_eq` 不抛（提交 `e1ed3026` 的 [`xhash` L1026–L1029](https://github.com/microsoft/STL/blob/e1ed302683e5e822f663fbb0f44cee7e9ddc6af0/stl/inc/xhash#L1026)、[L1065](https://github.com/microsoft/STL/blob/e1ed302683e5e822f663fbb0f44cee7e9ddc6af0/stl/inc/xhash#L1065)、[L1072](https://github.com/microsoft/STL/blob/e1ed302683e5e822f663fbb0f44cee7e9ddc6af0/stl/inc/xhash#L1072)）。可唯一键分支查找元素时经 `_Find_last` 调用 `key_eq`（[L1039](https://github.com/microsoft/STL/blob/e1ed302683e5e822f663fbb0f44cee7e9ddc6af0/stl/inc/xhash#L1039)、[L1506](https://github.com/microsoft/STL/blob/e1ed302683e5e822f663fbb0f44cee7e9ddc6af0/stl/inc/xhash#L1506)），`_Find_last` 本身也不带 noexcept。于是 hash 为 noexcept、`key_eq` 可能抛出的 `unordered_set`、`unordered_map`，`erase(key)` 是 noexcept，`key_eq` 在里面抛出即 `std::terminate()`。同文件里其它加强的 noexcept 都按实际调用来定：按迭代器的 `erase` 只调 hash、只要求 hash；多键分支用的 `_Equal_range` 本身按 `key_eq` 判 noexcept（[L1211–L1212](https://github.com/microsoft/STL/blob/e1ed302683e5e822f663fbb0f44cee7e9ddc6af0/stl/inc/xhash#L1211)）。只有唯一键分支漏掉了。

复现：hash 为 noexcept、`operator==` 抛出，对 `unordered_multiset` 与 `unordered_set` 各调一次 `erase(key)`。

| 实现 | `noexcept(s.erase(key))`（multiset / set） | `operator==` 抛出时 |
|---|---|---|
| MSVC STL（cl 19.52、19.44；默认、`/MD`） | 0 / 1 | multiset 正常捕获；set 进程终止（0xC0000409） |
| MSVC STL（`/MTd`） | 0 / 1 | set 弹出调试 CRT 的 "abort() has been called" 对话框 |
| libstdc++ | 0 / 0 | 两者都正常捕获，size 不变 |
| libc++ | 未标 noexcept（读源码） | 未实跑 |

建议的修法：唯一键也要求 `_Nothrow_compare`，即去掉条件里的 `!_Multi ||`。复现程序（自行编写，只用标准头文件）见上游 issue，未纳入本仓库。

### IOv2 的处理

**已规避，用户不受影响**（提交 7d94a7c5）。

- 受影响的是 `lru_cache`：驱逐用 `erase(key)`，键的 hash 为 noexcept、`==` 可能抛出时，驱逐里 `==` 抛出即进程终止，回滚执行不到，违反 `try_put`/`put` 的 @note。库内两个实例的 `==` 都是 noexcept，触发不了。
- 规避：驱逐先 `find` 再按迭代器 `erase`（`evict_lru()`）。`find` 不是 noexcept，`==` 在里面抛出即进入回滚；按迭代器的 `erase` 不调 `==`，MSVC 在改动之前先算 hash。
- 用例 `LruCacheFaultInjection.AnEqualityThrowingWhileFullIsRolledBack` 与 `AConversionThrowingWhileFullIsRolledBack` 在 MSVC 上锁住这一点（"驱逐改回按键 erase"的突变两条都终止进程）。
- 上游修复后规避仍应保留：它对任何实现都成立，代价只是驱逐时多一次查找。

---

## English

### Created at

2026-12-07 16:48 UTC. Found through issue 2 of the fourth `common/` review round (`lru_cache` ending the process when `==` throws during an eviction, entry 70 of `notes/checked-epoch-02.md`): the reviewer found that the MSVC STL judges `erase(key)` `noexcept` on the hash alone for containers of unique keys, and the report's doubt E S-1 found it worth reporting. Before filing, the microsoft/STL issues and pull requests were searched for `_Noexcept_heterogeneous_erasure`, erase plus noexcept, and key_eq plus terminate, with no existing report. The bug was reproduced with cl.exe on the GitHub Actions `windows-latest` (cl 19.52.37029, `_MSVC_STL_UPDATE` 202609) and `windows-2022` (cl 19.44.35230, 202503) runners (probe branch `probe/msvc-erase-noexcept`, run 47870406018, deleted after filing), and the code on `main` was checked to be unchanged (`e1ed3026`).

### Current status

`Open`, just filed; no labels, assignee or comments yet (checked 2026-12-07). The upstream link is authoritative from here on: <https://github.com/microsoft/STL/issues/6601>.

### Bug description

[[unord.req.except]/1](https://eel.is/c++draft/unord.req.except#1): `erase(k)` does not throw an exception unless that exception is thrown by the container's `Hash` or `Pred` object. So an exception thrown by `key_eq` may leave `erase(k)`.

The MSVC STL gives `erase(const key_type&)` and the C++23 heterogeneous `erase(K&&)` a strengthened `noexcept`, that of the internal `_Erase`; for containers of unique keys, `_Erase`'s condition requires only a non-throwing hash function, and only for containers of equivalent keys does it also require a non-throwing `key_eq` (commit `e1ed3026`, [`xhash` L1026–L1029](https://github.com/microsoft/STL/blob/e1ed302683e5e822f663fbb0f44cee7e9ddc6af0/stl/inc/xhash#L1026), [L1065](https://github.com/microsoft/STL/blob/e1ed302683e5e822f663fbb0f44cee7e9ddc6af0/stl/inc/xhash#L1065), [L1072](https://github.com/microsoft/STL/blob/e1ed302683e5e822f663fbb0f44cee7e9ddc6af0/stl/inc/xhash#L1072)). Yet the unique-key branch finds the element through `_Find_last`, which calls `key_eq` ([L1039](https://github.com/microsoft/STL/blob/e1ed302683e5e822f663fbb0f44cee7e9ddc6af0/stl/inc/xhash#L1039), [L1506](https://github.com/microsoft/STL/blob/e1ed302683e5e822f663fbb0f44cee7e9ddc6af0/stl/inc/xhash#L1506)) and is not `noexcept` itself. So for an `unordered_set` or `unordered_map` whose hash function is `noexcept` and whose `key_eq` is not, `erase(key)` is `noexcept`, and a `key_eq` throwing there calls `std::terminate()`. Elsewhere in the file the strengthened `noexcept` follows what the function calls: erase by iterator calls only the hash function and requires only that, and the multi-key branch's `_Equal_range` is itself `noexcept` only when `key_eq` is ([L1211–L1212](https://github.com/microsoft/STL/blob/e1ed302683e5e822f663fbb0f44cee7e9ddc6af0/stl/inc/xhash#L1211)). Only the unique-key branch leaves it out.

Reproducer: the hash function is `noexcept` and `operator==` throws; `erase(key)` is called once on an `unordered_multiset` and once on an `unordered_set`.

| Implementation | `noexcept(s.erase(key))` (multiset / set) | When `operator==` throws |
|---|---|---|
| MSVC STL (cl 19.52, 19.44; default, `/MD`) | 0 / 1 | multiset: caught; set: the process ends (0xC0000409) |
| MSVC STL (`/MTd`) | 0 / 1 | set: the debug CRT's "abort() has been called" dialog |
| libstdc++ | 0 / 0 | both caught, size unchanged |
| libc++ | not marked `noexcept` (from the source) | not run |

The suggested fix: require `_Nothrow_compare` for unique keys too, that is, drop the `!_Multi ||`. The reproducer (written for the report, standard headers only) is in the upstream issue and is not kept in this repository.

### What IOv2 does

**Worked around; users are not affected** (commit 7d94a7c5).

- `lru_cache` was affected: it evicted with `erase(key)`, so with a key whose hash is `noexcept` and whose `==` may throw, an `==` throwing during an eviction ended the process before the rollback could run, against the @note of `try_put` and `put`. The library's own two instances have a `noexcept` `==`, and cannot reach it.
- The workaround: the eviction finds the item first and erases it by iterator (`evict_lru()`). `find` is not `noexcept`, so an `==` throwing there reaches the rollback; erase by iterator calls no `==`, and the MSVC STL hashes there before it changes anything.
- The cases `LruCacheFaultInjection.AnEqualityThrowingWhileFullIsRolledBack` and `AConversionThrowingWhileFullIsRolledBack` lock this in on the MSVC STL (with the eviction put back to erase by key, both end the process).
- The workaround should stay even once upstream is fixed: it holds on any implementation, at the cost of one lookup per eviction.
