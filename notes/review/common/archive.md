# common/ 归档

处理完的条目，只追加，不通读。编号接着 `notes/checked-epoch-02.md` 的 186 往下排，两处不会重号：条目 1–186 在那里检索。
Windows、Wine、libc++、GenMC 的探针做法见该文件的「方法提示」。

## 第十四轮（2026-12-24，全量，基于 `4ad7b395`），修复见 PR #672

### 已修复

187. **Windows：用户缺省 locale 的代码页与系统的不同时，`clocale_wrapper("")` 抛 `io_error`，初始 locale 悄悄变成 `"C"`**（C-2，P1，修复引入 `32a71a47`）
     - 根因：真机上 `""` 得到用户区域加**系统**的 ANSI 代码页；读回名（`Russian_Russia.1252`）解析成中性的 `ru`，`ru-RU` 又得到自己的 1251，候选名都对不上。
     - 范围：系统代码页 1252 时，Server 2025 上 927 个区域中 223 个，2022 上 871 个中 211 个，含 ru-RU、ja-JP、ko-KR、pl-PL。
     - 修法：以 `""` 构造时最后试只写代码页的名字（`".1252"`）；复合名里给 `LC_CTYPE` 的名字也放在最后试。`b7471a00`、`024e121f`。
     - 放弃：`b7471a00` 第一版让没有 ANSI 代码页的也试 BCP-47 写法，只在本机有效，真机上无效，已撤掉。本机链接的是 2015 年的 UCRT，
       它对 `""` 用 locale 自己的代码页；起初误以为是 Wine 的缘故。
     - 测试：`AUserDefaultWithTheSystemsCodePageIsBuilt`；CI 把用户区域切到 quc-Latn-GT、hi-IN、ru-RU、ja-JP 各跑一遍，`/MD` 的普通步骤里它是跳过的。
     - 修后真机枚举（`20261225-1456-review-diff-common`）：Server 2022 的 871 个、2025 的 927 个区域，拒绝数都是 0。
     - 没有仓库用例：系统代码页为 65001 时报 `".utf8"`，只有上面那次真机探针证明。改 `clocale_pick_ctype_name` 时要重跑。
188. **Windows：布局自检放在函数内 `static` 的初始化里，与持有加载器锁的线程互等而死锁**（C-1，P2，修复引入 `e0daa756`）
     - 根因：初始化期间 UCRT 惰性解析 NLS 函数，要拿加载器锁；持锁的另一线程进入同一模块的自检，等初始化完成。
     - 修法：改为原子标志，自检通过才记下，几个线程同时算无害。`919ef5b1`。测试 `AThreadStoppedInTheLayoutCheckBlocksNoOther`。
     - 定 P2：要 `/MT`、本模块此前没建过有名字的 locale、约 1 ms 内恰有线程持加载器锁进入本模块。修前的死锁只在 Wine 上复现过。
189. **Windows：自检途中用户改了 en-US 的格式，"不符"被缓存到模块卸载**（存疑 C-D1，P2，修复引入 `15eeb5e0`）：随 188 了结，现在只记"相符"。`919ef5b1`。
     测试 `ALayoutCheckThatFailedIsAskedAgain`（diff 审查后补）。
190. **共享库模式下 `libiov2` 登记了 fork 回调却没有钉住自己**（E-1，P0，原有遗漏，2.0.0 起就有）
     - 正常用法：macOS 上的插件只包含 `device/` 或 `cvt/` 的头文件，链接 `libiov2`；宿主 `dlclose` 它之后调用 `fork`。
     - 后果：`libiov2` 随插件卸载，子进程执行已解除映射的代码。glibc 上要 `dlclose` 与 `fork` 重叠；g++ 编的库因 `STB_GNU_UNIQUE` 不受影响。
     - 修法：`posix/fork_backend.h` 的三处条件加上 `defined(IOV2_EXPORTS)`，库登记回调前先钉住自己。`1e46e18d`。
     - 测试：`ForkUnload.TheLibraryStaysLoadedAfterAnUnpinnedPlugin`（只在 installed-shared 配置）。**只有 macOS 的 CI 能查出回退**：Linux 的 CI 用 g++
       建库，本来就不会卸载，修前也通过。改 `posix/fork_backend.h` 的 `__GLIBC__` 一支时，要用 clang++ 建库手工跑一遍。
191. **`prefix_tree::max_match` 把回退步数截成 `difference_type`**（A-1，P2，原有遗漏）：只有差值为 `signed char`、`short` 的自定义迭代器配超长键才走得到。
     只写文档，写明不支持；`facet_helper.h` 的 `step_back` 同样写明。`d075fc60`。放弃分段后退：为没有人用的迭代器加分支不值得。
192. **`stamp_input_iterator` 的 steppable_back 特化不防自移动赋值**（D-1，P2，修复引入 `9e1a5c87`）：库内唯一的使用者 timeio 不触发。
     只写文档，README 列为例外。`d075fc60`。
193. **musl：比 IOv2 早登记的子进程回调里再 `fork`，此后子进程不再重建锁**（B-1，P2，修复引入 `c45185e7`）：musl 不在支持平台表里，`clocale_wrapper.h` 直接
     `#error`。只写文档，写明不支持。`d075fc60`。将来若要支持：parent 回调开头先调 `copyable_mutex_catch_up_fork()`，已在 alpine 上验证有效。
194. **`stamp_input_iterator::rollback()` 抛出后重试的说明缺前提**（D-2，P2，修复引入 `cb905374`）：抛出的那一步若已移动底层迭代器（如 `views::filter` 的谓词抛出），
     再调用会越过起点。只改注释。`d075fc60`。代码改不动：包装器无从知道底层是否已移动。

### 已裁决：接受为已知风险（2026-12-25，维护者），代码不改

200. **en-US 的格式串达到 16 个字符时，有名字的 locale 全部抛 `io_error`**（C-D2，clocale，P2，修复引入 `15eeb5e0`）
     - `windows/clocale_backend.h:648` 的缓冲区是 16 个 `wchar_t`，装不下时得空串，自检误判。Windows 给的上限是 4 与 13，只有直接改注册表才可能。
     - 证据：`.review/tmp/coord/cd/d2.cpp`（Wine；真机没有试过）。若要改：装不下时按所需长度再取一次。
201. **`lru_cache::put()` 约需 `2 * sizeof(TV)` 的栈**（A-S1，lru_cache，P2，修复引入 `edcc764b`）
     - `lru_cache.h:372–373`，栈上两份 `std::optional<TV>`。5 MiB 的值、8 MB 的栈，g++ `-O0` 下崩溃，`-O2` 与 `try_put()` 正常。库内的值都是 `shared_ptr`。
     - 证据：`.review/tmp/coord/as1.cpp`。若要改：写进说明，或替换分支改用单节点链表中转。
202. **子进程里重建锁时 `TMutex()` 连续两次抛出，析构作用在没有构造成的对象上**（B-S1，fork 与模块钉住，P2，原有遗漏）
     - `copyable_mutex.h:484`、`:566`。形式上是未定义行为，只有构造会抛出的自定义 `TMutex` 走得到。第二轮记过，当时也决定不改。
     - 证据：`.review/tmp/B/rebuild/rebuild_throw.cpp`。若要改：把 `m_mutex` 放进匿名 union。
203. **单例由插件首建、插件先卸载时，最后一个 init 析构执行已解除映射的代码**（E-S1，sing_temp，P2，契约缺口）
     - `sing_temp.h:285`、`:292`、`:358–360`。要以 `-fvisibility-inlines-hidden`（Xcode 的默认设置）构建。IOv2 自己的标准流走不到，只影响用户自己写的单例。
     - 证据：`.review/tmp/E/hookmod/`（Linux，rc=139；macOS 没有跑）。代码改不动，只能要求首建单例的模块留到最后一个 init 析构。
204. **macOS 上在早登记的子进程回调里再 `fork`，没有验证过**（fork 与模块钉住，契约缺口）
     - glibc 上正常（196），musl 上不支持（193），取决于系统在嵌套 fork 时是否执行全部 prepare 回调。没有找到真实程序这样用。

### 确认无误（commit `4ad7b395`；没有注明的都是运行验证）

195. `lru_cache.h`、`prefix_tree.h`
     - `ori_facet_buf` 的缓存都在锁下使用：TSan 0 条，去掉锁的对照立即报竞争。
     - timeio 不给树加空键或异值的重复键：892 个 locale × 4 种字符类型。
     - 大缓存扩容时分配失败：libstdc++、libc++、clang-cl `/MT` 各约 85 万个注入点，链表与映射一致。
     - 移动后的指针、拷贝抛出、被驱逐的值在析构里清空缓存，三种标准库都正常；数组、函数、抽象类在约束处被拒。
196. `copyable_mutex.h`、`copyable_atomic.h`、fork 后端
     - 早登记的子进程回调里加锁、再 fork、析构、构造等 19 组：glibc 2.36、2.44，有无标记页都通过。
     - 限时加锁与标准锁、`condition_variable_any` 的配合：g++、clang++、libc++、clang-cl 都正常。
     - 标记页在 4K、16K、64K 页内核上都正常（qemu-system-aarch64）；4.9 内核退回比较进程号。
     - 内存序由 TSan 与 GenMC（RC11、IMM、ARMv8）变异对照，第十二轮做过。改 `catch_up_fork` 或 prepare 的写序时要复跑，做法见
       `checked-epoch-02.md` 第十二轮「确认无误」B。
197. `clocale_wrapper.h`、clocale 与 env 后端
     - 1184 个用户缺省 locale 下，errno 判别分配失败没有误报；de-DE、ja-JP 与两套自定义格式下注入正常。都只在 Wine `/MT` 上。
     - `threadlocale.obj` 变体下流与完整 facet 的输出逐字相同，调用线程的 locale 不变。
     - POSIX 名字与环境边界：glibc 2.44、2.31 一致。`clocale_lconv` 去掉 `noexcept` 后两个调用方不泄漏（仅读码）。
198. `stamp_input_iterator.h`、`metafunctions.h`、`iochannel_defs.h`
     - ichannel 特化与参考模型的随机操作比对，含约 2.36 万次分配失败注入，四套工具链都正常。分段回滚在三种标准库上一致。
     - `metafunctions.h` 约 130 项判定表、`iochannel_defs.h` 五个前向声明与定义一致。
199. `sing_temp.h`、`iov2_export.h`、`defs.h`、模块钉住
     - `sing_temp` 的 10 种情形（钩子抛出、钩子里再 init、首次构造与 `~init` 交错等）在四个编译器上 ASan/UBSan 通过。TSan 在本机缺一格，是 TSan 自身的限制。
     - 模块钉住 15 种装载方式：glibc 2.31、2.35、2.36、2.44 都正常；钉住失败时退回没有钉住的行为。
     - 支持下限 GCC 15.3、Clang 19.1.7 + libstdc++ 15.3 跑 `test/common/`，各 166 条通过。
     - Windows 上 `iov2.dll` 随未钉住的插件卸载：源码里没有进程级登记、线程或 `thread_local`，不会留下悬空回调（仅读码，2026-12-25 检索）。
