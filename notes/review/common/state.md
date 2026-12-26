# common/ 的审查状态

2026-12-25 由 `/review-decide` 从 `notes/checked-epoch-02.md`、第十四轮的 `issues.md` 与 git 记录重建；
同日审完 `4ad7b395..844b94a6` 之后再次判断（`20261225-1640-review-decide-common`），各单元都可以终止。

## 单元

| 单元 | 文件 | 风险 | 当前结论（2026-12-25，`c9efb04c`） |
|---|---|---|---|
| clocale | `clocale_wrapper.h`，`platform/` 下的 `clocale_backend.h`、`env_backend.h`（入口、`posix/`、`windows/` 各一份） | 高 | **STOP** |
| fork 与模块钉住 | `copyable_mutex.h`、`iov2_export.h`，`platform/` 下的 `fork_backend.h`（入口、`posix/`、`windows/` 各一份） | 高 | **STOP**。曾为 HOLD（190），已裁决收紧契约 |
| lru_cache | `lru_cache.h` | 高 | **STOP** |
| prefix_tree | `prefix_tree.h` | 高 | **STOP** |
| stamp | `stamp_input_iterator.h` | 高 | **STOP** |
| sing_temp | `sing_temp.h` | 高 | **STOP** |
| 基础定义 | `defs.h`、`metafunctions.h`、`iochannel_defs.h`、`copyable_atomic.h` | 低 | **STOP** |

`src/iov2_objects.cpp` 与"fork 与模块钉住"共用机制，但不属于本模块的目录；第十四轮后只改了注释。

## 文件

| 文件（`include/IOv2/common/` 下） | 全量轮数 | 已审到（commit） |
|---|---|---|
| `clocale_wrapper.h` | 14 | `844b94a6` |
| `platform/clocale_backend.h` | 14 | `4ad7b395` |
| `platform/posix/clocale_backend.h` | 14 | `4ad7b395` |
| `platform/windows/clocale_backend.h` | 2（重写后；重写前 12） | `844b94a6` |
| `platform/env_backend.h`、`platform/posix/env_backend.h`、`platform/windows/env_backend.h` | 13（第五轮没看） | `4ad7b395` |
| `copyable_mutex.h` | 14 | `844b94a6` |
| `iov2_export.h` | 14 | `844b94a6` |
| `platform/fork_backend.h`、`platform/posix/fork_backend.h` | 12（第三轮起才有） | `844b94a6` |
| `platform/windows/fork_backend.h` | 12（第三轮起才有） | `4ad7b395` |
| `lru_cache.h` | 14 | `4ad7b395` |
| `prefix_tree.h` | 14 | `4ad7b395` |
| `stamp_input_iterator.h` | 14 | `4ad7b395` |
| `sing_temp.h` | 14 | `4ad7b395` |
| `defs.h` | 14 | `4ad7b395` |
| `metafunctions.h` | 14 | `4ad7b395` |
| `iochannel_defs.h` | 14 | `4ad7b395` |
| `copyable_atomic.h` | 14 | `4ad7b395` |

- `4ad7b395` 之后的代码改动只有 `windows/clocale_backend.h` 23 行、`posix/fork_backend.h` 3 行。`clocale_wrapper.h`、`copyable_mutex.h`、
  `iov2_export.h`、`platform/fork_backend.h`、`prefix_tree.h`、`stamp_input_iterator.h` 只改了注释，其余文件没有改动。
  这 26 行代码已由 `20261225-1456-review-diff-common` 审完；还停在 `4ad7b395` 的文件，到 `c9efb04c` 为止代码没有变化。
- `844b94a6` 之后处理该次审查的 P3（PR #675，到 `c9efb04c`）：头文件只改注释，另有 `windows/clocale_backend.h` 一处折行，没有代码要审。
  已用预处理器去掉注释后逐文件比较，全部相同。
- `windows/clocale_backend.h` 在第十二、十三轮之间重写（175，697 行代码改了 381 行），按规则从那时起重新计数。

## 轮次记录

第一至十二轮没有按现在的级别分类，只列确认的条数，不重新定级。

| 运行编号 | 类型 | 文件或单元 | commit | P0 | P1 | P2 | 其中：原有遗漏/修复引入/修复不完整（只计 P0、P1） |
|---|---|---|---|---|---|---|---|
| 第一轮 2026-11-29 | 全量 | 全部 | `ff6ed1b2` | 未定级，已修 4 | | | 未知 |
| 第二轮 2026-11-30 | 全量 | 全部 | `53a5076d` | 未定级，已修 18 | | | 未知 |
| 第三轮 2026-12-02 | 全量 | 全部 | `e4998230` | 未定级，确认 6 | | | 未知 |
| 第四轮 2026-12-05 | 全量 | 全部 | `6114b0df`（已找不到） | 未定级，确认 11 | | | 未知 |
| 第五轮 2026-12-09 | 全量 | 全部，除 env 后端 | `fc7edb4a` | 未定级，确认 5 | | | 未知 |
| 第六轮 2026-12-12 | 全量 | 全部 | `d305b01c`（已找不到） | 未定级，确认 7 | | | 未知 |
| 第七轮 2026-12-13 | 全量 | 全部 | `e7f53943` | 未定级，确认 2 | | | 未知 |
| 第八轮 2026-12-14 | 全量 | 全部 | `c13b223d` | 未定级，确认 4 | | | 未知 |
| 第九轮 2026-12-15 | 全量（按视角） | 全部 | `31c47b36` | 未定级，确认 6 | | | 未知 |
| 第十轮 2026-12-16 | 全量 | 全部 | `36ca0fa7`（已找不到） | 未定级，确认 6 | | | 未知 |
| 第十一轮 2026-12-19 | 全量 | 全部 | `4b248fbf` | 未定级，确认 13 | | | 未知 |
| 第十二轮 2026-12-20 | 全量 | 全部 | `447c936a` | 未定级，确认 5 | | | 未知 |
| 第十三轮 2026-12-22 | 全量 | 全部 | `292bda17` | 0 | 1（178，clocale） | 6 | 0/1/0 |
| 第十四轮 2026-12-24 | 全量 | 全部 | `4ad7b395` | 1（190，fork） | 1（187，clocale） | 6 | 1/1/0 |
| 20261225-1456-review-diff-common | diff | `windows/clocale_backend.h`、`clocale_wrapper.h`、`posix/fork_backend.h`、`platform/fork_backend.h`、`copyable_mutex.h`、`iov2_export.h`；`4ad7b395..844b94a6` | `844b94a6` | 0 | 0 | 0 | 0/0/0 |

## 覆盖表

依据是第十二至十四轮与 `20261225-1456-review-diff-common`（下称 1456）的记录；"运行"指已运行验证。

| 单元 | 检查项 | 状态 |
|---|---|---|
| clocale | 分配失败、中途抛出 | 运行：`crt_alloc_failure` 与三点注入；1456 补了首次构造时的 288 点（该套件到不了布局自检里的分配点） |
| | 并发首次使用 | 运行：真机 2 × 150 个进程，各 16 线程同时首次构造；自检从"不符"变为"相符"时 8 线程并发。原子标志用 relaxed 足够：仅读码，因为它不发布别的数据 |
| | 加载器锁、静态初始化与析构、卸载 | 运行：`io.objects.loader_lock`、`threadlocale` 套件；1456 对照了首个线程停在自检里时，`DllMain` 与 `ExitProcess` 途中的构造。cl.exe 下标志没有守卫：仅读码，可以接受，因为 `constinit` 保证常量初始化，CI 的 cl.exe 上 `AThreadStoppedInTheLayoutCheckBlocksNoOther` 也通过 |
| | `fork` | 运行（Linux 镜像）；macOS 真机只跑用例，接受风险（169） |
| | 名字与格式的边界值 | 运行：真机枚举全部用户缺省区域，Server 2022（871 个）、2025（927 个）拒绝数都是 0；系统代码页换成 65001、932、936、1251、1256、874、1258 也是 0，名字都交得回，用户区域改变后代码页不变（1456）。系统级的 UTF-8 设置在 Server 2022、2025 的容器里也是 0（212） |
| | 平台 | 运行：glibc 2.31、2.44，macOS，Server 2022、2025，x86；Windows 10/11 客户端接受风险，因为自检不符时只会抛异常 |
| | 重入 | 不适用：不调用用户代码 |
| fork 与模块钉住 | 分配失败、`TMutex` 构造抛出 | 运行；析构里再次抛出已接受（202） |
| | 回调里再加锁、再 `fork` | 运行：glibc 19 组；macOS 接受风险（204） |
| | 并发与内存序 | 运行：TSan、GenMC |
| | 静态析构、卸载 | 运行：15 种装载方式，`fork_unload` 套件；`iov2.dll` 仅读码，因为源码里没有进程级登记。`libiov2` 钉住自己（1456）：glibc 2.31、2.35、2.36、2.44 上改前卸载、改后留下，另有删除、改名、`chroot`、memfd 等情形；macOS 只有 CI 上一种情形，改前失败没有对照；库文件改名、删除后仍钉得住仅读码，可以接受，因为钉不住时只是退回原来的行为（209） |
| | 边界值（嵌套 fork 计数、进程号相同） | 运行（71、140） |
| | 平台 | 运行：glibc 2.31–2.44，macOS，4K/16K/64K 页内核 |
| lru_cache | 分配失败；重入；移动与自移动；容量边界；三种标准库 | 运行 |
| | 并发 | 运行：`ori_facet_buf` 持锁使用，TSan |
| | `fork`、静态析构、卸载 | 不适用：没有静态状态 |
| prefix_tree | 分配失败；移动与自移动；边界值；三种标准库 | 运行 |
| | 并发只读 | 仅读码，可以接受：`max_match` 是 `const`，没有 `mutable` 成员 |
| | 重入；`fork`、静态析构、卸载 | 不适用 |
| stamp | 分配失败与中途抛出；计数与分段边界；移动与自移动；三种标准库 | 运行 |
| | 并发；重入；`fork`、卸载 | 不适用 |
| sing_temp | 构造抛出、钩子抛出、钩子里再 init | 运行 |
| | 并发 | 运行：TSan |
| | 退出次序、卸载 | 运行；首建单例的模块先卸载，接受风险（203） |
| | 计数回绕 | 仅读码，可以接受：要同时存活 2^64 个 init |

## 修复记录

只列第十三轮以来的；更早的见 `checked-epoch-02.md` 的编号条目。

| 问题 | 单元 | 机制（一句话） | commit | 该机制第几次修复 |
|---|---|---|---|---|
| 178 | clocale | UCRT 布局自检 | `15eeb5e0` | 1 |
| 183 | clocale | UCRT 布局自检 | `77202baa` | 2 |
| 188、189 | clocale | UCRT 布局自检 | `919ef5b1` | 3 |
| 187 | clocale | 选一个能交回的 `LC_CTYPE` 名字 | `b7471a00`、`024e121f` | 6（前五次：40、77、113 与 114、116、122） |
| 190 | fork 与模块钉住 | 登记 fork 回调的模块不得卸载 | `1e46e18d` | 5（前四次：38、55、56、110） |
| 179、184 | fork 与模块钉住 | 包装 `TMutex` 的接口 | `6357db9d`、`cb905374`、`77202baa` | — |
| 193 | fork 与模块钉住 | 早登记的子进程回调 | `d075fc60`（只改文档） | 之前修过 4 次：44、71、140、147 |
| 180 | lru_cache | 值类型约束 | `6357db9d` | 2（前一次：148） |
| 191 | prefix_tree | 回退步数的类型 | `d075fc60`（只改文档） | 1 |
| 181 | stamp | 回滚的计数 | `6357db9d`、`cb905374` | 2（前一次：170） |
| 192、194 | stamp | 自移动；回滚重试的前提 | `d075fc60`（只改文档） | — |

"UCRT 布局自检""选名字""模块钉住""早登记的回调"都已修过 2 次以上，**再出现 P0/P1 就直接 HOLD**，不再打补丁。
"选名字"在 175 的重写中原样保留，所以次数没有清零。

## 待办

| 内容 | 用户影响 | 何时做 |
|---|---|---|
| 用新的 clang-cl 复跑条目 158 的程序 | 同一翻译单元里静态对象先于 inline 变量初始化，会用到没建好的单例 | clang-cl 升级到含 llvm#229174 的版本时 |

## 维护者裁决

| 日期 | 单元 | 裁决 |
|---|---|---|
| 2026-12-21 前后 | clocale | 删除公开类 `clocale_user`；Windows 后端不切换、不起线程，读 UCRT 内部数据，自检不符时抛 `io_error`，不设后备（175） |
| 2026-12-24 | prefix_tree | 不为没有 `char_traits` 的字符类型改代码，只写文档（185） |
| 2026-12-25 | 全部 | 审查改按 `notes/rules.md` 进行，`checked-epoch-02.md` 停用 |
| 2026-12-25 | fork 与模块钉住 | 解除第十四轮 E-1（190）引起的 HOLD：收紧契约为"登记 fork 回调之前必须已经钉住"，不改设计；审完 `1e46e18d` 的 3 行即可判断终止 |
| 2026-12-25 | clocale、fork 与模块钉住、lru_cache、sing_temp | 接受 200–204 五条为已知风险，代码不改 |
| 2026-12-25 | fork 与模块钉住 | 钉住失败时不报错、照样登记 fork 回调，代码不改，写进契约（20261225-1456-review-diff-common-G1） |
| 2026-12-25 | clocale | 系统级 UTF-8 设置在 Windows 容器里验证一次：抛出则 HOLD，设置不生效则接受为已知风险。结果是生效且没有抛出（212），维持 STOP |
