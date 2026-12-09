# Upstream Bugs

[中文](#中文) | [English](#english)

---

## 中文

### 简介

在 **IOv2** 的开发过程中,我们陆续在所依赖或与之交互的开源项目里发现了一些 bug,并向上游进行了报告。本目录用于集中追踪这些已上报的 bug,方便日后查阅、回溯与跟进上游进展。

### 内容组织

每一个上报的 bug 在本目录下对应一个独立的 `.md` 文件,文件命名建议采用 `<上游项目>-<简短主题>.md` 的形式(例如 `gcc-num_get-grouped-overflow.md`)。每个 `.md` 文件中通常包含:

- **上游链接 (Upstream tracker)**: 指向 GCC Bugzilla、LLVM Issue Tracker 等上游缺陷追踪系统的 URL,以及对应的 bug 编号。
- **关键时间点 (Timestamps)**: 创建时间、上游最近一次修改时间。
- **当前状态 (Current status)**: 上游标记的 Status / Resolution(如 `UNCONFIRMED` / `NEW` / `RESOLVED FIXED` 等),以及目前是否已经被 assignee 接手、是否已有补丁。
- **Bug 描述 (Description)**: 触发条件、根因分析、最小复现说明;必要时引用相关标准条款(如 LWG 缺陷编号、ISO C++ 段落)。
- **IOv2 的处理 (What IOv2 does)**: IOv2 内部是否已经做了对应修复或规避,如果没有则说明原因(例如这是编译器优化缺陷,IOv2 无法在库代码层规避)。

### 上游源码说明

缺陷分析不直接收录上游实现的逐字源码。需要解释实现细节时，应使用项目自行撰写的文字或语言无关的伪代码，并提供指向不可变 commit 与具体文件/行号的上游链接，供读者核验。最小复现器和 IOv2 自身的修复代码不受此规则影响，但必须明确其来源，避免与上游实现混淆。

### 已上报 bug 列表

| 上游项目 | 编号 | 主题 | 状态 |
|---|---|---|---|
| GCC / 优化器 (IPA) | [PR 121814](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=121814) | [`-O2/-O3` 误编译指针 round-trip(IPA escape 分析丢失等价性)](gcc-pointer-roundtrip-escape.md) | `NEW` |
| GCC / libstdc++ | [PR 125499](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=125499) | [`num_get` 在带分组的溢出输入下返回 0,违反 LWG 23](gcc-num_get-grouped-overflow.md) | `UNCONFIRMED` |
| GCC / libstdc++ | [PR 125500](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=125500) | [`num_put::do_put(const void*)` / `num_get::do_get(void*&)` 在内部 iterator 抛异常时泄漏 fmtflags](gcc-num_put-num_get-void_ptr-flags-leak.md) | `NEW` |
| GCC / libstdc++ | [PR 125505](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=125505) | [`num_put` 在 `std::fixed`/`std::scientific` + 近 `INT_MAX` 精度下崩溃(SIGSEGV),根因是 `_M_insert_float` 未检查 `__convert_from_v` 的负返回](gcc-num_put-float-precision-overflow.md) | `NEW` |
| GCC / libstdc++ | [PR 125554](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=125554) | [`money_get` 把每组位数截断成 `char`,导致单组 256·k+g 位的畸形分组被误判为合法](gcc-money_get-group-count-truncation.md) | `NEW` |
| GCC / tree-optimization | [PR 126408](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=126408)(重复于 [PR 122197](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=122197)) | [推测性去虚化把两目标虚调用中走不到的一路内联进来,`-Warray-bounds` 对其误报(GCC 16 回归)](gcc-devirt-speculative-array-bounds.md) | `RESOLVED DUPLICATE` |
| GCC / libstdc++ | [PR 127815](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=127815) | [`time_zone::get_info` 对早于 `year::min()` 的时刻抛异常,当区的第一段引用规则集时(tzdata 2026d 起的 `CST6CDT` 等)](gcc-tzdb-get_info-before-year-min.md) | `ASSIGNED`(已修复于 master 与 gcc-16 分支,随 16.3 发布) |
| GCC / tree-optimization | [PR 128679](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=128679) | [`std::vector<char>::resize(1)` 在 `-O3` 下报 `-Warray-bounds` 误报(`_M_default_append` 重新分配分支,GCC 16 回归)](gcc-vector-resize-array-bounds.md) | `ASSIGNED`(已修复于 master,多半不回移 gcc-16) |
| LLVM / Clang | [Issue #230610](https://github.com/llvm/llvm-project/issues/230610) | [经私有基类用限定名调用显式对象成员函数（deducing this）不报错,违反 [class.access.base]/6](llvm-clang-explicit-object-private-base-access.md) | `Open` |
| LLVM / libc++ | [Issue #250386](https://github.com/llvm/llvm-project/issues/250386) | [unordered 容器自移动赋值后以 `deallocate(p, 0)` 归还桶数组,违反 [allocator.requirements]](llvm-libcxx-hash-table-self-move-deallocate.md) | `Open` |
| Apple / libc | `FB25523856`(Feedback Assistant,不公开) | [`_IONBF` 流上 `ungetc` 回退 N 字节后,`fread` 读 2..N 字节返回 0 并置 EOF](apple-libc-fread-unbuffered-ungetc.md) | `Reported` |
| Microsoft / UCRT（Windows） | `VULN-290082`（MSRC，不公开） | [复合 locale 名里同一类别设两次、两次都改变它时，`setlocale` 等函数使进程崩溃](msrc-ucrt-compound-locale-duplicate-category.md) | `Reported` |
| Microsoft / STL | [Issue #6596](https://github.com/microsoft/STL/issues/6596) | [插入引发 rehash 时 `key_eq` 抛出,无序容器被整个清空,违反 [unord.req.except]/2](msvc-stl-rehash-key-eq-clears.md) | `Open` |
| Microsoft / STL | [Issue #6597](https://github.com/microsoft/STL/issues/6597)(相关:[#1035](https://github.com/microsoft/STL/issues/1035)) | [调试模式下构造无序容器时容器代理分配失败,调用 `terminate()` 而非抛 `bad_alloc`](msvc-stl-debug-unordered-proxy-terminate.md) | `Open` |
| Microsoft / STL | [Issue #6601](https://github.com/microsoft/STL/issues/6601) | [唯一键无序容器的 `erase(key)` 在 `key_eq` 可能抛出时仍为 `noexcept`,`key_eq` 抛出即 `terminate()`](msvc-stl-unique-erase-noexcept-key-eq.md) | `Open` |

> 表格中的"编号"指上游缺陷追踪系统分配的 ID(如 GCC PR 号、LLVM Issue 号)。状态字段建议使用 `Reported` / `Confirmed` / `Fixed` / `WontFix` 等简短标记。

---

## English

### Introduction

During the development of **IOv2**, we have occasionally found bugs in the open-source systems we depend on or interact with, and reported them upstream. This directory centralizes the tracking of those reported bugs so they remain easy to find, revisit, and follow up on as upstream progresses.

### Layout

Each reported bug is tracked in a single `.md` file under this directory. Suggested filename: `<upstream-project>-<short-topic>.md` (e.g. `gcc-num_get-grouped-overflow.md`). A typical bug `.md` file contains:

- **Upstream tracker**: the URL to the upstream issue (GCC Bugzilla, LLVM Issue Tracker, etc.) and the assigned bug ID.
- **Timestamps**: the creation time and the most recent upstream-modified time.
- **Current status**: the upstream `Status` / `Resolution` (e.g. `UNCONFIRMED`, `NEW`, `RESOLVED FIXED`), whether an assignee has picked it up, and whether a patch exists.
- **Description**: trigger conditions, root-cause analysis, and a minimal reproducer summary; relevant standard clauses (LWG defect numbers, ISO C++ paragraph references) where applicable.
- **What IOv2 does**: whether IOv2 has fixed or worked around the issue internally, and if not, why (e.g. the bug lives in the compiler optimizer and cannot be addressed at the library level).

### Describing upstream source

Bug reports do not reproduce upstream implementation source verbatim. When implementation details matter, use independently written prose or language-neutral pseudocode and provide an upstream link pinned to an immutable commit and the relevant file/lines for verification. Minimal reproducers and IOv2's own fixes are outside this rule, but their origin must remain explicit so they cannot be confused with upstream implementation code.

### Reported bugs

| Upstream project | ID | Title | Status |
|---|---|---|---|
| GCC / optimizer (IPA) | [PR 121814](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=121814) | [`-O2/-O3` miscompiles pointer round-trip (IPA escape analysis loses the equality)](gcc-pointer-roundtrip-escape.md) | `NEW` |
| GCC / libstdc++ | [PR 125499](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=125499) | [`num_get` returns 0 on grouped overflow, violating LWG 23](gcc-num_get-grouped-overflow.md) | `UNCONFIRMED` |
| GCC / libstdc++ | [PR 125500](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=125500) | [`num_put::do_put(const void*)` / `num_get::do_get(void*&)` leak fmtflags when inner iterator throws](gcc-num_put-num_get-void_ptr-flags-leak.md) | `NEW` |
| GCC / libstdc++ | [PR 125505](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=125505) | [`num_put` crashes (SIGSEGV) on `std::fixed`/`std::scientific` with a near-`INT_MAX` precision (unchecked negative `__convert_from_v` return in `_M_insert_float`)](gcc-num_put-float-precision-overflow.md) | `NEW` |
| GCC / libstdc++ | [PR 125554](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=125554) | [`money_get` truncates each group's digit count to `char`, so a single 256·k+g-digit malformed group is accepted as valid](gcc-money_get-group-count-truncation.md) | `NEW` |
| GCC / tree-optimization | [PR 126408](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=126408) (duplicate of [PR 122197](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=122197)) | [Speculative devirtualization inlines the unreachable target of a two-target virtual call and `-Warray-bounds` reports it (GCC 16 regression)](gcc-devirt-speculative-array-bounds.md) | `RESOLVED DUPLICATE` |
| GCC / libstdc++ | [PR 127815](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=127815) | [`time_zone::get_info` throws for an instant before `year::min()` when the zone's first period follows a rule set (`CST6CDT` and co. since tzdata 2026d)](gcc-tzdb-get_info-before-year-min.md) | `ASSIGNED` (fixed on master and gcc-16, ships in 16.3) |
| GCC / tree-optimization | [PR 128679](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=128679) | [Bogus `-Warray-bounds` in `std::vector<char>::resize(1)` at `-O3` (reallocation branch of `_M_default_append`, GCC 16 regression)](gcc-vector-resize-array-bounds.md) | `ASSIGNED` (fixed on master; a gcc-16 backport is unlikely) |
| LLVM / Clang | [Issue #230610](https://github.com/llvm/llvm-project/issues/230610) | [A qualified call to an explicit object member function (deducing this) through a private base is accepted, violating [class.access.base]/6](llvm-clang-explicit-object-private-base-access.md) | `Open` |
| LLVM / libc++ | [Issue #250386](https://github.com/llvm/llvm-project/issues/250386) | [Self-move-assigning an unordered container hands the bucket array back with `deallocate(p, 0)`, violating [allocator.requirements]](llvm-libcxx-hash-table-self-move-deallocate.md) | `Open` |
| Apple / libc | `FB25523856` (Feedback Assistant, private) | [On an `_IONBF` stream, `fread` of 2..N bytes after N bytes were pushed back with `ungetc` returns 0 and sets EOF](apple-libc-fread-unbuffered-ungetc.md) | `Reported` |
| Microsoft / UCRT (Windows) | `VULN-290082` (MSRC, not public) | [A compound locale name that sets one category twice, both settings changing it, crashes `setlocale` and related functions](msrc-ucrt-compound-locale-duplicate-category.md) | `Reported` |
| Microsoft / STL | [Issue #6596](https://github.com/microsoft/STL/issues/6596) | [An insertion that rehashes clears an unordered container when `key_eq` throws, violating [unord.req.except]/2](msvc-stl-rehash-key-eq-clears.md) | `Open` |
| Microsoft / STL | [Issue #6597](https://github.com/microsoft/STL/issues/6597) (related: [#1035](https://github.com/microsoft/STL/issues/1035)) | [In debug mode, constructing an unordered container calls `terminate()` instead of throwing `bad_alloc` when the container proxy cannot be allocated](msvc-stl-debug-unordered-proxy-terminate.md) | `Open` |
| Microsoft / STL | [Issue #6601](https://github.com/microsoft/STL/issues/6601) | [`erase(key)` on a container of unique keys is `noexcept` when `key_eq` can throw, so a throwing `key_eq` calls `terminate()`](msvc-stl-unique-erase-noexcept-key-eq.md) | `Open` |

> The `ID` column refers to the identifier assigned by the upstream tracker (e.g. GCC PR number, LLVM Issue number). Recommended status values: `Reported` / `Confirmed` / `Fixed` / `WontFix`.
