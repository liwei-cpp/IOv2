# Microsoft STL — in debug mode, constructing an unordered container calls `terminate()` when the container proxy cannot be allocated

- **Upstream tracker**: <https://github.com/microsoft/STL/issues/6597>
- **Upstream project / component**: Microsoft STL, `<xhash>` (the unordered containers), iterator debugging
- **Bug ID**: Issue #6597 (related: [#1035](https://github.com/microsoft/STL/issues/1035))
- **Reported**: 2026-12-04 17:49 UTC by liwei-cpp
- **Last modified upstream**: 2026-12-04 17:49 UTC (checked 2026-12-05)
- **Current status**: `Open` — just filed; no labels, assignee or comments yet.

[中文](#中文) | [English](#english)

---

## 中文

### 创建时间

2026-12-04 17:49 UTC。第三轮 `common/` 审查在 MSVC 调试构建下做分配失败测试时顺带发现：进程终止在 `unordered_map` 分配容器代理的地方，而不是抛出 `bad_alloc`。提交前在 microsoft/STL 查重，找到同根的 [#1035](https://github.com/microsoft/STL/issues/1035)（见下文「与 #1035 的关系」）。在 GitHub Actions 的 `windows-latest`（cl 19.52.37029，`_MSVC_STL_UPDATE` 202609）与 `windows-2022`（cl 19.44.35230，202503）上复现，并核对 `main` 上的代码未变。

### 当前状态

`Open`，刚提交，尚无标签、指派人或评论（2026-12-05 核对）。后续以上游链接为准：<https://github.com/microsoft/STL/issues/6597>。

### Bug 描述

`_ITERATOR_DEBUG_LEVEL` 不为 0 时，MSVC STL 的容器在构造时分配一个「容器代理」，供迭代器调试使用。无序容器内部的 `_Hash_vec` 带分配器的构造函数在这里分配代理，却标了 `noexcept`（提交 `0cabaf3c` 的 [`xhash` L197–L201](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L197-L201)，分配在 [`xmemory` L1233–L1238](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xmemory#L1233-L1238)）。`_Hash` 的各个构造函数都经过它（[L308](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L308)、[L319](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L319)、[L332](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L332)、[L354](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L354)），所以这次分配失败时，构造四种无序容器中的任何一种都会调用 `terminate()`，而不是抛出 `bad_alloc`。

复现：默认构造容器时让第 k 次分配失败，k 从 1 递增直到构造成功，先 `std::map` 后 `std::unordered_map`。

| 构建 | `std::map` | `std::unordered_map` |
|---|---|---|
| `/MTd`、`/MDd`（cl 19.52、19.44） | 第 1、2 次失败抛 `bad_alloc`，第 3 次时构造成功 | 第 1、2 次失败抛 `bad_alloc`，第 3 次（`_Hash_vec` 的代理）失败调用 `terminate()` |
| `/MT` | 第 1 次失败抛 `bad_alloc`，第 2 次时构造成功 | 第 1、2 次失败抛 `bad_alloc`，第 3 次时构造成功 |

复现程序（自行编写，只用标准头文件）见上游 issue，未纳入本仓库。

### 与 #1035 的关系

[#1035](https://github.com/microsoft/STL/issues/1035)（2020 年提交，`bug`、`vNext`，至今 open）报的是同一根因：调试模式在 `noexcept` 的构造函数里分配代理，分配失败即 `terminate()`。但它涉及的 `vector`、`basic_string`、`forward_list`，`noexcept` 写在公开构造函数上（前两者是标准要求，后者是 MSVC 自己加强的），要改只能等 vNext 里重写迭代器调试、取消代理对象。

无序容器的 `noexcept` 只在内部的 `_Hash_vec` 上：标准与 MSVC STL 都没有把任何无序容器的构造函数标为 `noexcept`（如 [`unordered_map` L98](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/unordered_map#L98)、[L245](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/unordered_map#L245)）。去掉这一处 `noexcept` 就能让 `bad_alloc` 正常抛出，不改变任何公开的 `noexcept` 规格，不必等 vNext。同样在非 `noexcept` 构造里分配代理的 `std::map` 就能正常抛出。这一点在上游 issue 里写明了。

### IOv2 的处理

**未规避；只影响调试构建。**

- 受影响的是库里所有的无序容器：`locale` 的 facet 表、`ori_facet_buf` 的 facet 缓存、`messages` 的词典与 domain 目录表、`prefix_tree` 节点的 `children`、`lru_cache` 的哈希表等。在 `_ITERATOR_DEBUG_LEVEL` 不为 0 的构建里，构造或移动它们时代理分配失败，进程终止而非抛出 `bad_alloc`。release 构建不分配代理，不受影响。这件事只记在这里，各处代码的注释不再逐一写明。
- 只要用 `unordered_map` 就绕不开，库里不做规避。
- 用例 `LruCacheAllocFailure.AFailedMoveConstructionLeavesTheSourceIntact` 在迭代器调试下跳过，原因即此。上游修复后，可在带修复的版本上去掉跳过。

---

## English

### Created at

2026-12-04 17:49 UTC. Found in passing during the third `common/` review round, while running allocation-failure tests in MSVC debug builds: the process ended where `unordered_map` allocates its container proxy, instead of seeing `bad_alloc`. The duplicate search on microsoft/STL found [#1035](https://github.com/microsoft/STL/issues/1035), which has the same cause (see "How it relates to #1035" below). The bug was reproduced with cl.exe on the GitHub Actions `windows-latest` (cl 19.52.37029, `_MSVC_STL_UPDATE` 202609) and `windows-2022` (cl 19.44.35230, 202503) runners, and the code on `main` was checked to be unchanged.

### Current status

`Open`, just filed; no labels, assignee or comments yet (checked 2026-12-05). The upstream link is authoritative from here on: <https://github.com/microsoft/STL/issues/6597>.

### Bug description

When `_ITERATOR_DEBUG_LEVEL` is not 0, the MSVC STL's containers allocate a "container proxy" for iterator debugging when they are constructed. For the unordered containers, the internal `_Hash_vec`'s allocator constructor allocates it, yet is marked `noexcept` (commit `0cabaf3c`, [`xhash` L197–L201](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L197-L201), the allocation in [`xmemory` L1233–L1238](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xmemory#L1233-L1238)). Every `_Hash` constructor goes through it ([L308](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L308), [L319](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L319), [L332](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L332), [L354](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/xhash#L354)), so when that allocation fails, constructing any of the four unordered containers calls `terminate()` instead of throwing `bad_alloc`.

Reproducer: the k-th allocation fails while a container is default-constructed, for k = 1, 2, ... until the construction goes through, first for `std::map`, then for `std::unordered_map`.

| Build | `std::map` | `std::unordered_map` |
|---|---|---|
| `/MTd`, `/MDd` (cl 19.52, 19.44) | failures #1 and #2 throw `bad_alloc`; constructed at #3 | failures #1 and #2 throw `bad_alloc`; failure #3 (`_Hash_vec`'s proxy) calls `terminate()` |
| `/MT` | failure #1 throws `bad_alloc`; constructed at #2 | failures #1 and #2 throw `bad_alloc`; constructed at #3 |

The reproducer (written for the report, standard headers only) is in the upstream issue and is not kept in this repository.

### How it relates to #1035

[#1035](https://github.com/microsoft/STL/issues/1035) (filed in 2020, `bug` and `vNext`, still open) has the same cause: debug mode allocates the proxy inside `noexcept` constructors, and a failed allocation calls `terminate()`. But for the containers it covers, `vector`, `basic_string` and `forward_list`, the `noexcept` is on the public constructors (required by the Standard for the first two, strengthened by the MSVC STL for the third), so only the vNext rework of iterator debugging, which drops the proxy object, can change them.

For the unordered containers the `noexcept` is only on the internal `_Hash_vec`: neither the Standard nor the MSVC STL makes any unordered container constructor `noexcept` (for example [`unordered_map` L98](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/unordered_map#L98) and [L245](https://github.com/microsoft/STL/blob/0cabaf3c7e0a73fe3040aabce40cd8833e80392b/stl/inc/unordered_map#L245)). Dropping that one `noexcept` lets `bad_alloc` propagate without changing any public `noexcept` specification and without waiting for vNext. `std::map`, which allocates its proxy in a constructor that is not `noexcept`, throws as it should. The upstream issue says so.

### What IOv2 does

**Not worked around; only debug builds are affected.**

- Affected is every unordered container in the library: the facet tables of `locale`, the facet caches of `ori_facet_buf`, the dictionaries and domain directory table of `messages`, the `children` of a `prefix_tree` node, the map of an `lru_cache`, and so on. In a build whose `_ITERATOR_DEBUG_LEVEL` is not 0, constructing or moving them ends the process when the proxy allocation fails, instead of throwing `bad_alloc`. Release builds allocate no proxy and are not affected. This is recorded here only; the comments at each use do not repeat it.
- Anything using `unordered_map` runs into it, so the library does not work around it.
- The case `LruCacheAllocFailure.AFailedMoveConstructionLeavesTheSourceIntact` is skipped under iterator debugging for this reason. Once upstream is fixed, the skip can go for the versions with the fix.
