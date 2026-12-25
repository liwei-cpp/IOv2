# 审查命令使用说明

这份文件是给人看的，命令运行时不会读它。

## 安装

    bash notes/review-install.sh

装完重启 `claude`，输入 `/review-` 就能看到四个命令。

## 该用哪个命令

| 情况 | 用什么 |
|---|---|
| 第一次审新代码 | `/review-full` |
| 审完并修复后，想知道下一步 | `/review-decide` |
| 修了 bug，或做了小改动 | `/review-diff` |
| 引入了大功能，或大改了已审过的代码 | 先 `/review-rework <大改前的 commit>`，再运行它给出的命令 |
| 底层模块的契约变了，检查上层是否受影响 | `/review-diff <上层文件> 契约变更：<底层模块>` |
| 不确定改动算大还是小 | `/review-decide` |

## 标准流程

每一步都新开会话，尤其是 `/review-decide`，免得它偏向自己刚得出的结论。

    1. /review-full include/IOv2/cvt/*.h
    2. 按 notes/rules.md 的“修复规则”，修复 issues.md 中 cvt 的 P0/P1
    3. /review-decide include/IOv2/cvt/*.h

没有需要修的问题时，跳过第 2 步。然后按第 3 步的结论走：

| 结论 | 含义 | 下一步 |
|---|---|---|
| 先修复 | 还有没修的 P0/P1 | 回到第 2 步 |
| FULL | 需要再审全量 | 运行它给出的命令，再回到第 2 步 |
| DIFF | 只需审改动 | 运行它给出的命令；有 P0/P1 回到第 2 步，没有就回到第 3 步 |
| HOLD | 继续审没有意义，需要你决定 | 把裁决写进 `state.md`，再回到第 3 步 |
| STOP | 可以停止 | 结束；以后代码有改动再重新判断 |

## 引入大功能之后

    1. 提交代码
    2. /review-rework <大改前的 commit>
    3. 回答它列出的存疑条目，查看并提交 notes/review/
    4. 从底层模块开始，逐个运行它给出的 /review-full 和 /review-diff
    5. 每个模块各自按标准流程走：修复 → decide → 按结论继续

## 四个命令

### /review-full：审全量

    /review-full a.h b.h
    /review-full include/IOv2/cvt/*.h
    /review-full include/IOv2/cvt/a.h 只审读写切换

三轮的视角不同：第 1 轮逐函数看代码，第 2 轮按用户操作走完整路径，第 3 轮做差分测试和故障注入。
轮数由 AI 从 `state.md` 读取，不用自己指定。

### /review-diff：审改动

    /review-diff include/IOv2/cvt/*.h
    /review-diff include/IOv2/facet/*.h 契约变更：cvt

起点从 `state.md` 读取，不用写 commit。改动要先提交，它只看已提交的内容。

### /review-decide：判断下一步

    /review-decide include/IOv2/cvt/*.h

不找 bug，只判断下一步，并把处理完的问题归档。

### /review-rework：引入大功能或大改之后

    /review-rework 3f2a91c
    /review-rework 3f2a91c 新增异步读写，顺带把错误处理改为返回错误码

参数是**大改开始前的最后一个 commit**，AI 分析它之后到 HEAD 的全部改动，可以跨多个目录。
功能在分支上开发时，可以用 `git merge-base main HEAD` 得到它；已经合并的，用合并前主干上的那个 commit。

它会直接更新各模块的 `contracts.md` 和 `state.md`，把新文件和重写过的文件设为从第 1 轮审起，
并按模块给出接下来的命令。找不到依据的行为变化不会写进契约，而是列出来问你是有意还是意外。

更新后用 `git diff notes/review` 看一眼，再提交。补充说明可以不写，但 commit 信息简略时，写上会准得多。

## 怎么写文件参数

适用于 full、diff、decide。

- 可以写多个文件，也可以用通配符。后面可以跟一段补充说明。
- `*.h` 不包含子目录，要包含就写 `**/*.h`。
- 可以只写文件名；仓库里有重名时，AI 会先问。

## 中断了怎么办

运行 `claude -c`，然后输入“继续”。
恢复不了就新开会话，重新输入**同一条命令**，它会从磁盘上的进度接着做。

## 文件说明

| 文件 | 作用 | 提交 |
|---|---|---|
| `notes/rules.md` | 四个命令共用的规则：严重度、证据、落盘、记录格式、修复规则 | 是 |
| `notes/review-*.md` | 四个命令的内容，以及本说明 | 是 |
| `notes/review/<模块>/contracts.md` | 该模块对调用方的要求和保证，审上层模块时也会读 | 是 |
| `notes/review/<模块>/state.md` | 每个文件审过几轮、审到哪个 commit | 是 |
| `notes/review/<模块>/archive.md` | 处理完的问题，供检索 | 是 |
| `issues.md` | 还没处理的问题 | 自定 |
| `.review/` | 单次运行的进度与中间结果 | 否 |

`notes/review/` 下的文件由 AI 建立和更新，你可以随时查看和修改。

## 想调整标准

- 严重度、证据要求、修复规则：改 `notes/rules.md`，立即生效。
- 什么时候再审、什么时候停：改 `notes/review-decide.md`，改完重新运行 `review-install.sh`。

## 常见注意事项

- squash 或 rebase 之后，`state.md` 里记的 commit 可能找不到。把它改成主干上内容相同的那个 commit。
- 从底层模块往上审，因为上层要参考底层的 `contracts.md`。
