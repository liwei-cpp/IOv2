# Notes

[中文](#中文) | [English](#english)

---

## 中文

本目录存放 IOv2 开发过程中的记录，**不属于库本身**：

- 构建、测试、文档生成都不读取这里的任何文件；
- `cmake --install` 不安装它；
- 仓库根目录的 `.gitattributes` 将其标为 `export-ignore`，因此 `git archive`
  与 GitHub 生成的源码包中也不包含它。

打包 IOv2 的发行版时，不应包含本目录。

也因为没有谁读取它，只改本目录的 PR 不跑构建与测试：CI 的 `changes` job 看出改动全在
`notes/` 下，就由 `notes-only` job 以 main 规则要求的各项检查名报告通过，几十秒即可合入。
改动里只要有一个文件在本目录之外，CI 照常全部运行。

### `checked-epoch-*.md`

审查的**工作记录**：列出已经审查过的检查项——结论为"当前代码在这一点上是正确的"，或发现
问题并已修复的——供后续审查跳过，避免重复劳动。

按"期"分文件，每一期是一次从头开始的审查，轮次各自编号：

- `checked-epoch-01.md`（原 `checked.md`）：2026-08 至 10 月，`io/` 流的各头文件，第一至第三十四轮；
- `checked-epoch-02.md`：2026-11-29 起，从 `common/` 开始。

它们是写给审查者的底稿，而不是面向使用者的文档：结论对应写作时的代码，条目中的行号
会随代码改动漂移，引用的探针源码也不一定保留。每个文件开头说明了它的范围与读法。

### `rules.md` 与 `review-*`

**审查流程**：供 Claude Code 使用的四个审查命令（`review-full.md`、`review-diff.md`、
`review-decide.md`、`review-rework.md`）和它们共用的规则 `rules.md`，用来判断代码是否已经
可以停止审查。`review-install.sh` 把命令装进本地的 `.claude/commands/`；用法见
`review-usage.md`。各模块的契约与审查状态由这些命令写入 `review/<模块>/`。

### `upstream-bugs/`

**跟踪相关系统的状态**：IOv2 在所依赖或与之交互的项目（GCC、LLVM 等）中发现并上报
的缺陷，以及它们在上游的处理进展和 IOv2 这边的应对。详见该目录下的 `README.md`。

---

## English

This directory holds records kept while developing IOv2. **It is not part of the
library**:

- nothing here is read by the build, the tests or the documentation;
- `cmake --install` does not install it;
- the repository's `.gitattributes` marks it `export-ignore`, so `git archive`
  and the source archives GitHub generates leave it out as well.

A distribution package of IOv2 should not include this directory.

For the same reason, a pull request that changes only this directory runs no
build or tests: CI's `changes` job sees that every change is under `notes/`, and
the `notes-only` job then reports each check main's ruleset requires as passed,
so the pull request can be merged within a minute. A single file outside this
directory is enough for CI to run in full.

### `checked-epoch-*.md`

A **working record** of review: the checks already carried out, whether the
conclusion was "the current code is correct on this point" or a problem that has
since been fixed, so later reviews can skip them instead of repeating the work.
They are written in Chinese.

There is one file per epoch, each epoch a review started afresh, with its rounds
numbered on their own:

- `checked-epoch-01.md` (formerly `checked.md`): August to October 2026, the
  headers of the `io/` streams, rounds one to thirty-four;
- `checked-epoch-02.md`: from 2026-11-29, starting with `common/`.

They are reviewers' worksheets, not user documentation: each conclusion refers to
the code as it was when written, line numbers drift as the code changes, and the
probe sources they mention are not necessarily kept. Each file's opening section
explains its scope and how to read it.

### `rules.md` and `review-*`

The **review process**: four review commands for Claude Code (`review-full.md`,
`review-diff.md`, `review-decide.md`, `review-rework.md`) and the rules they
share, `rules.md`, for judging whether the code has reached the point where
review can stop. `review-install.sh` installs the commands into the local
`.claude/commands/`; `review-usage.md` explains how to use them. The commands
write each module's contracts and review state to `review/<module>/`. They are
written in Chinese.

### `upstream-bugs/`

**Tracks the state of related systems**: defects IOv2 found and reported in
projects it depends on or interacts with (GCC, LLVM and others), how upstream is
handling them, and what IOv2 does in the meantime. See the `README.md` in that
directory.
