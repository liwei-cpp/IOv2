# 已核查清单（第二期）

第二期审查的工作记录：已经审查过的检查项，供后续审查跳过，不必复查。结论为"代码正确"的直接列出；
发现问题并已修复的列在"已修复"下，附回归用例与提交。第一期见 `checked-epoch-01.md`。

每轮一节，按时间追加在末尾；条目编号整期连续；行号以写作时为准，会漂移。每轮的完整报告先写在
仓库根目录的 `issues.md`，并入本清单后删除。

**第十四轮之后停用，只供检索**（2026-12-25）：审查改按 `rules.md` 与 `review-*.md` 的流程进行，第十四轮的确认问题、存疑与"确认无误"由
`/review-decide` 归档到 `notes/review/common/`，不再编号写进本清单；以后各轮也写在 `notes/review/<模块>/`。

---

## 第一轮（2026-11-29，基于 `ff6ed1b2`）：`common/`

范围：`include/IOv2/common/` 全部头文件及 `platform/` 下的后端；只看内存安全、UB、边界条件、
明显逻辑 bug。Windows 的结论经 Wine 与 CI 探针分支 `probe/clocale-restore`（Server 2025 / 2022）
确认。

### 已修复

1. **Windows 后端以窄名字保存、恢复线程 locale。** 较新的 Windows 把 quc 的英文名写成 `Kʼicheʼ`
   （U+02BC），窄名字成了读不回的 `"K'iche'_Guatemala.1252"`，线程处于 per-thread 模式时被留在
   别的 locale 上。改为用 `_wsetlocale` 存宽名字；另改正"撇号挡住解析器"的注释，#579 的用例不再
   写死 `"quc"`（Server 2022 上长名字能读回）。用例 `ClocaleWrapperWindows.ALocaleTheCrtCannotNameBackIsPutBack`；
   PR #596。
2. **`clocale_user` 以临时 wrapper 构造会立即悬空**（POSIX 上线程直接用 wrapper 的 `locale_t`）。
   加 `clocale_user(const clocale_wrapper&&) = delete`，文档写明 wrapper 须比守卫活得久。用例
   `ClocaleWrapper.ClocaleUserRefusesATemporary`；PR #597。
3. **`sing_temp` 的退出钩子每次计数归零都执行**，析构单例的钩子会二次析构。改为只执行一次，文档
   规定钩子不得析构单例。用例 `SingTemp.AnInitAfterTheHookOnlyMovesTheCount`；PR #597。
4. **`prefix_tree::max_match` 对别的字符类型用往返检查**，结果随 `char` 有无符号而变，"Ã©"、
   U+FFC3 U+FFA9 会错配 UTF-8 键 "é"。改为只比对 ASCII；channel 重载改为存原始字符再放回。用例
   `PrefixTree.*IsComparedInAsciiOnly`；PR #597。

### 确认无误

5. Windows 后端：线程原在全局模式时恢复失败无害（关掉 per-thread 模式后跟随全局 locale）；
   `_configthreadlocale` 交回的旧模式总是合法。
6. Windows `get_env`：两次调用之间值变长按"未设置"处理，变短时 `resize(len - 1)` 正确。
7. `clocale_wrapper`：拷贝与拷贝赋值满足强异常保证；POSIX 上 `uselocale` 失败无害，
   `clocale_ctype_name` 不返回空指针。
8. `sing_temp`：首次构造与 `~init` 并发由文档排除；对象经 placement-new 产出的规范指针访问，
   无需 `std::launder`。
9. `prefix_tree`：回退步数 `depth - found_depth` 正确；`add` 中途抛出不泄漏，空的中间节点不影响
   匹配。
10. `copyable_mutex`：fork 后 `construct_at` 不先析构为 [basic.life]/5 所允许；代数检查的内存序
    正确。
11. `copyable_atomic`：拷贝、移动以一次原子读取搬运当前值，均为 `noexcept`。
12. `lru_cache`：移动后 list 迭代器仍有效；插入失败会回滚，驱逐不会赶走刚插入的项。
13. `stamp_input_iterator` 双向特化的 `default_sentinel` 构造：配 `counted_iterator` 时比较正确。

### 未覆盖

- Windows CI 只跑 `windows-latest`，依赖 NLS 数据的行为在旧版 Windows 上测不到。
- 刻意不做：宽字符输入命中字节键树里的非 ASCII 条目（需要转码；现有唯一用法时区树的键全是
  ASCII）。

---

## 第二轮（2026-11-30，基于 `53a5076d`）：`common/`

范围：`include/IOv2/common/*.h`，调用链追进 `platform/` 后端与 `io/`、`facet/`、`locale/`；只看内存安全、
UB、边界条件、明显逻辑 bug。五名审查员分文件并行，每条结论都有运行证据与阳性对照（ASan/UBSan/LSan、
clang 的 TSan、valgrind；Windows 用 clang-cl + xwin 的真实静态 UCRT 在 Wine 下运行）。Windows 上与 locale
名字有关的结论经探针分支 `probe/quc-user-default` 在 windows-latest（Server 2025）与 windows-2022 上确认，
`/MD`、`/MT` 都跑。确认问题的修复都在 PR #598；五项存疑与调研中、审查中的范围外发现确认后修在
PR #599–#602（条目 33–39）；「仍需真机」的远程探针又发现两处，修在 PR #603、#604（条目 40、41），探针的结论见本节
末尾的「真机核实」，未做完的方向见「未覆盖」。macOS 真机探针在分支 `probe/macos-atfork`（run 46563336851）。

### 已修复

14. **`stamp_input_iterator` 双向特化把 `default_sentinel` 换成值初始化的 `TIter{}`**，推翻条目 13。timeio
    解析 `%EY` 时据此判断末尾：自己记着末尾、在末尾与 `default_sentinel` 相等的迭代器越界读（ASan
    heap-buffer-overflow）；`counted_iterator` 违反比较的前置条件，MSVC 调试迭代器在第一次比较时断言。两个
    特化加转发给底层迭代器的哨兵比较，timeio 直接传原哨兵；`default_sentinel_t` 构造留待 3.0 删除。用例
    `StampInputIterator.ASentinelIsJudgedByTheWrappedIterator`、`TimeioChar.AnEraYearStopsAtTheSentinelItWasGiven`。
15. **双向特化的 `rollback()` 用按 C++17 类别分派的 `std::advance`**：C++20 概念为双向、C++17 类别只是
    input 的迭代器（按值返回的 `views::transform` 等）原地不动，开标准库断言时 abort；MSVC STL 按概念分派，
    不受影响。改用 `std::ranges::advance`。用例 `StampInputIterator.RollbackStepsBackAViewIteratorReturningByValue`、
    `TimeioChar.AFailedEraFormatRollsBackAViewIteratorToo`。
16. **channel 特化的后置 `++`/`--` 返回的副本读到步进后的字符**：所有副本共用一个通道，`*it++` 取到下一个
    字符，在最后一个字符上抛 `eof_error`。库内只有 timeio `%z` 的 `*rp++` 经纪元格式走到。`stamp_input_iterator`
    注明供库内部使用；channel 特化的后置 `++` 改为返回 `void`，删去后置 `--`，不再声明 `iterator_category`
    （只满足 C++20 的 `std::input_iterator`）；timeio 不再用后置 `++`。用例 `StampInputIterator.CategoryConsistency`、
    `TimeioChar.AnEraFormatReadsAnOffsetFromAStreamToo`。
17. **`lru_cache` 自移动赋值**：默认生成的移动赋值在 libstdc++ 上清空链表、保留哈希表，哈希表里的迭代器
    指向已释放的节点，之后查找原有的键即释放后使用。移动赋值改为先查自赋值。用例
    `LruCache.SelfMoveAssignmentKeepsContents`、`LruCache.MoveAssignmentOverAFilledCacheLeavesBothUsable`。
18. **`lru_cache` 移动构造中途分配失败（仅 MSVC STL）**：MSVC 的 list 与 unordered_map 移动构造先分配后交换，
    失败时源对象的哈希表指向已释放的节点。移动构造改为成员默认构造后与源交换；两个移动操作的 noexcept 条件
    写明，libstdc++/libc++ 上仍是 noexcept。分配失败的路径本轮只有探针（xwin + Wine），第三轮补了用例
    `LruCacheAllocFailure.AFailedMoveConstructionLeavesTheSourceIntact`（见第三轮「补上的用例」）。
19. **`lru_cache` 驱逐时键的 hash 或 `==` 抛出**：驱逐在新项加入之后、回滚范围之外，调用方收到异常时新项
    已插入，缓存从此比容量多一项。驱逐挪进回滚范围、在新项加入哈希表之前；新项仍先拷进链表，参数引用将被
    驱逐的项时也安全。用例 `LruCacheFaultInjection.AHashThrowingWhileFullKeepsTheCapacity`。
20. **Windows：窄 `_create_locale` 拒绝长于 130 个字符的名字**，CRT 自己报出的复合名字建不成 wrapper（如
    `setlocale(LC_ALL, ""); setlocale(LC_NUMERIC, "C")` 之后的名字，en_US 下 160 字符）。真机与 Wine 一致。
    改为以宽名字创建、复制、切换 locale。用例 `ClocaleWrapperWindows.ALongCompositeNameBuilds`。
21. **Windows：用户缺省 locale 的窄名字读不回时，以 `""` 构造的 wrapper 的 `name()` 报 `""`**，拷贝与守卫按
    届时的用户缺省重新解析；同源的 `clocale_native_name` 返回读不回的名字，`ori_facet_buf` 把各类别的初始
    locale 悄悄降成 `"C"`。Server 2025 上 quc 的窄名字是 `"K'iche' (Latin)_Guatemala.1252"`，真机确认；
    windows-2022 上是 ASCII，不受影响。`name()` 按三条规则选 CRT 读得回的写法（CRT 的窄名字 → 调用方给的
    名字 → BCP-47 名字，代码页 65001 时加 `.utf8`），每个候选都要读回成同一 locale、同一代码页；
    `clocale_native_name` 用同一套规则。用例 `ClocaleWrapper.TheNativeNameBuildsALocale`；CI 的 windows-msvc
    作业在 `Set-Culture quc-Latn-GT` 之后重跑 `ClocaleWrapper*` 与 `LocaleChar.InitialLocaleNames*`（`Set-Culture`
    对之后启动的进程立即生效，真机确认）。
22. **Windows：缺类别或含不认得类别的复合名字被接受**（探针中发现）。UCRT 的 `setlocale(LC_ALL, 复合名)`
    只要一个类别认得就成功，其余类别沿用线程原来的 locale：quc 机器上 CRT 报出的复合名被悄悄建成 `"C"`，
    `"LC_CTYPE=C"` 的结果随调用线程而变。后端自己校验五个类别各给一次、每个都认得，否则拒绝，与 glibc 一致。
    quc 机器上 CRT 报出的复合名各类别都是读不回的窄名字，现在明确拒绝。用例
    `ClocaleWrapperWindows.ACompositeNameGivesEveryCategoryOnce`。

以下两条本轮先列为存疑，调研确认后修复，在 PR #599：

33. **`prefix_tree` 超长键使析构递归爆栈**：`add`、`max_match` 是循环，`node` 的析构却按键长逐层递归。`timeio` 的
    星期名、月份名、纪元名等都存在这种树里，派生 `timeio_conf` 给出很长的名字即可触发（端到端探针）：Linux 8 MB
    栈 `-O0` 在 1 万–4 万字符之间崩、`-O2` 在 4 万–20 万之间；Windows 1 MB 栈 `/Od` 在 1000–1500 之间。真实
    locale 的数据远到不了。`node` 改为用工作表循环释放，工作表扩容失败时剩下的退回递归（073dbb46 起改为单链表拆树，
    拆树不再分配，也就没有退回递归一说，见条目 80）。用例
    `PrefixTree.ALongKeyIsTakenApartWithoutDeepRecursion`（子进程里、256 KB 栈的线程中，经移动赋值与析构拆两条
    5 万字符的分支；为此 `support/platform.h` 加了 `run_with_stack`）。
34. **`clocale_user` 守卫非 LIFO 结束时，线程落在已释放的 locale 上**：守卫只记构造时线程所处的状态。外层守卫先
    结束、外层 wrapper 随后销毁时，内层守卫结束把线程放回已释放的 `locale_t`（POSIX 上 valgrind 实测）；Windows
    上线程停在外层的 locale 与 per-thread 模式里。属于契约缺口，库内用法都是嵌套的，不触发。类注释补"同一线程上的
    守卫须按构造的逆序结束"。

以下三条是存疑调研中的发现与范围外发现，修复在 PR #600：

35. **`zlib_cvt` 报告的末尾不准：流尾的最后一个数被丢掉，截断的流悄悄少读**（存疑 2 调研中发现）。`is_eof()` 原是
    `m_stream_ended || BT::is_eof()`：前者要等 `inflate` 处理完流尾才置位，而 `get_main` 每次只喂一个字节、输出满即停，
    交出最后一个字符时流尾往往还在下层；后者只看下层还有没有字节。于是完整的流读完仍报未到末尾：`istream >> int`
    读以 `"123"` 结尾的压缩流得不到值、只置 eofbit，`ichannel_iterator` 在不存在的字符上抛 `eof_error` 并解绑（存疑 2
    的 rollback 失败即由此而来）；下层读空时又报到达末尾，截断的流读到中途悄悄结束。`code_cvt`、`newline_cvt`、
    vigenere 没有这个问题。改为 `is_eof_impl()` 往前解压一个字符暂存，遇到的错误也暂存，下一次 `get` 先交出；
    `stamp_input_iterator` 里"putbackc() 永不失败"的注释补上"解绑之后不能回退"。用例 `ZlibCvt.IsEofIsTrueRightAfterTheLastCharacter`、
    `ZlibCvt.IsEofIsFalseOnATruncatedStream`、`ChannelChar.TheLastNumberOfAZlibStreamIsRead` 等五个，拷贝与移动用例
    改为带着暂存的字符复制。
36. **`%EY` 对单趟、但能后退一步的迭代器编译不过**（范围外发现）：`timeio::get` 的约束是 `steppable_back` 或
    `ichannel_iterator`，`stamp_input_iterator` 却只有双向与 `ichannel_iterator` 两个特化，上下文含日期时纪元分支报
    不完整类型。只解析时间的上下文不实例化这一支、今天能编译，所以不收窄约束，而是加第三个特化：单趟语义（后置
    `++` 不返回值、无后置 `--`、只声明 `iterator_concept`），回滚逐步调 `--`（`std::ranges::advance` 只对双向迭代器
    接受负数）。用例 `StampInputIterator.RollbackStepsBackASinglePassIterator`、
    `TimeioChar.AnEraYearIsReadThroughASinglePassIteratorThatStepsBack`。
37. **`timeio_details.h` 的注释过时**（范围外发现，文档）：四处仍按 d743cf73 之前的"往返检查"描述 `max_match`，改为
    "只比对 ASCII 字符"；"只有 ASCII 条目能命中"的结论不变。

以下一条是存疑 4，经 macOS 真机确认后修复，在 PR #601：

38. **macOS 上卸载的 header-only 模块留下悬空的 `pthread_atfork` 回调**：Apple 的 libpthread 把回调追加进进程级数组，
    不记来源映像、也不能删除，dyld 却在 `dlclose` 时真正卸载 dylib 与 bundle。宿主（自己不必用 IOv2）载入、卸载过
    以 header-only 方式包含 IOv2 的插件后，此后每次 `fork` 的子进程都 SIGSEGV（macOS 26.7.2 真机，探针分支
    `probe/macos-atfork`）；glibc 的 `pthread_atfork` 带 `__dso_handle`，卸载时注销，Linux 不受影响。登记挪进新的
    `platform/fork_backend.h`，POSIX 后端在 macOS、header-only 模式下先钉住回调所在的映像。`dladdr`、`RTLD_NODELETE`
    在 `_POSIX_C_SOURCE` 下看不见（IOv2 的 CMake 包就这样传给使用者），改用 `<mach-o/dyld.h>` 逐个映像比对 `__TEXT`
    段，再以 POSIX 的 `dlopen` 打开一次、不关闭。用例 `ForkUnload.AForkAfterAPluginIsUnloadedGivesAHealthyChild`（插件
    不定义 `_DARWIN_C_SOURCE`）；阳性对照在 glibc 上以不带映像句柄的 `__register_atfork` 模拟 Apple 的行为，子进程同样
    死于 SIGSEGV。

以下一条是存疑 5，经 macOS 真机确认后修复，在 PR #602：

39. **`sing_temp` 的每类型状态可见性分家**：单例指针 `s_instance`（069da699 起）与退出钩子是静态数据成员，计数、
    `hook_ran` 与存储却是内联函数里的静态量。后者的可见性跟着内联函数走，在 `-fvisibility-inlines-hidden`（Xcode 的默认
    设置）下每个模块各一份，前者不受影响：主程序与插件共用单例指针而各有计数，插件里的 init 析构时以为自己是最后一个，
    析构主程序还在用的单例并把指针置空（macOS 真机只加这个开关就 SIGSEGV；Linux 上 clang 还要
    `-fvisibility-inlines-hidden-static-local-var`，gcc 不复现）。五样状态全改为静态数据成员，存储借成员模板
    `storage_of<T>` 推迟到 `T` 完整时实例化，于是链接时按同一套规则解析：要么全进程一份，要么每个模块一份。用例
    `SingTempModules.APluginsInitLeavesTheProgramsSingletonAlone`（主程序与插件都以上述开关构建）；阳性对照用旧头文件，
    插件的 init 走后主程序的 `get()` 成了空指针，随后段错误。

以下一条由「仍需真机」的远程探针发现，修复在 PR #603：

40. **Windows：含非 ASCII 字符的 locale 名换个线程就读不回，甚至让 CRT 终止进程**：CRT 报出的长名字可能含非 ASCII
    字符（nb-NO 的 `Norwegian Bokmål_Norway`，Server 2025 上 quc 的 `Kʼicheʼ (Latin)_Guatemala`），窄名字的字节随代码页
    而异，CRT 又按调用线程的代码页解读窄名字（`"C"` 下逐字节）。`clocale_readable_ctype_name` 在被命名的 locale 自己的
    代码页下判断能否读回，总能通过：进程 ANSI 代码页为 UTF-8 时（用清单的 `activeCodePage` 模拟系统的 UTF-8 Beta 选项），
    `""` 与初始 locale 的名字是 UTF-8 字节，在 `"C"`、1252、932 线程里构造即抛异常；1252 拼写的名字在 `.utf8` 线程里构造，
    被 CRT 当作无效参数，以 0xC0000409 终止进程；BCP-47 加 `.utf8` 那一支从未走到。改为只接受纯 ASCII 的候选名（于是报
    `nb-NO`、`quc-Latn-GT.utf8` 等）；用户传入的窄名字先照 CRT 的读法加 `MB_ERR_INVALID_CHARS` 转成宽字符，不合法抛
    `io_error`，此后只用宽名字。顺带把 `name()` 改名 `ctype_name()`（旧名 `[[deprecated]]`，3.0 删除）。用例
    `ClocaleWrapperWindows.ANameWithNonAsciiCharactersIsReportedInAscii`、`ANarrowNameTheThreadsCodePageForbidsIsRefused`；
    修后在真机上重跑探针（Server 2025 与 2022，`/MT` 与 `/MD`，en-US、quc、nb-NO 三种用户缺省，代码页 1252 与 UTF-8），
    24 次运行全部通过，每个名字在五种线程 locale 下都读得回。

以下一条由 macOS 的远程探针发现，修复在 PR #604：

41. **macOS：`"C"` 与 `"POSIX"` 的名字是一块共享、可变的缓冲区**：Apple 的 libc 里 `__setrunelocale` 让两者共用静态的
    `_DefaultRuneXLocale`，`_modifylocale` 随后以 `strlcpy` 把名字写进组件（与组件现有的名字不同时才写），`querylocale`
    返回的正是这块缓冲区（apple-oss-distributions/Libc 的 `setrunelocale.c`、`xlocale.c`）。于是持有的 `"C"` 在别处建过
    `"POSIX"` 之后报 `"POSIX"`；多线程混用两者时读到写了一半的 `"COSIX"`、`"P"`，交回构造即抛异常（探针 M5，run
    46769592096：8 线程混用各 2 万轮，原件与拷贝的名字 1944 轮不同；主线程读 20 万次，四种名字都出现）。`facet/numeric.h`
    每次浮点输出都建 `"C"`，进程里只要有地方建 `"POSIX"` 就会触发。别的名字不共享：其他组件要么新载入，要么复用按名字全等
    匹配的缓存。名字改为构造时确定、由 `clocale_wrapper` 保存；后端的 `clocale_ctype_name` 多收构造时给的名字，macOS 上
    不再问 `querylocale`，而按 `newlocale` 的规则得出（给的名字；`""` 取 `LC_ALL`、`LC_CTYPE`、`LANG` 中第一个非空的，都
    没有时为 `"C"`），于是 `ctype_name()` 文档里"macOS 上 `"POSIX"` 仍报 `"POSIX"`"从此总成立。除名字外，共用的组件上只有
    原子的引用计数会变（初值 1、析构函数为空，不会释放），分类表与转换函数只读；libc 内部按这个名字做的判断（`_modifylocale`
    的 `strcmp`、`wcstod` 一族用的 `__numeric_ctype`）读错了，也只是多写一次名字或多建一个同样是 C 的辅助 locale。剩下的竞争
    在 libc 内部：`ctype_name()` 不再读那块缓冲区；`is_utf8()` 经 `nl_langinfo_l(CODESET)` 仍会间接读到，但缓冲区只会是
    "C" 或 "POSIX"，CODESET 只可能是 US-ASCII 或空串，判为 false 正是两者的答案（第三轮枚举了全部 204 种混合状态）。本机以
    `-D__APPLE__` 在 glibc 上编出 macOS 分支，查环境得出的名字与 glibc 自己解析
    `""` 的结果逐项一致。修后在真机上重跑（run 46929991311）：M5 的 8 线程混用只见 `"C"`、`"POSIX"` 两种名字，原件与拷贝
    0 轮不同，持有的 `"POSIX"` 读 20 万次都是 `"POSIX"`（plain 与 ASan/UBSan）；新探针 M6（下面两个 macOS 用例的独立版）
    全过，以 main 的头文件编译则 C/POSIX 四项全错（阳性对照），`""` 的解析两边都与 `querylocale` 一致；M2 的 wrapper 多线程
    拷贝、移动、赋值、守卫在 plain、ASan/UBSan、TSan 下都无异常。用例 `ClocaleWrapperMacos.CAndPosixKeepTheirNames`（单线程、确定性：持有 `"C"` 再建 `"POSIX"`，
    反之亦然）、`ClocaleWrapperMacosEnv.TheEmptyNameIsResolvedAsNewlocaleResolvesIt`（与 `querylocale` 对照）、
    `ClocaleWrapperMock.NameFailureFreesTheLocale`（取名字时抛出，构造函数自己释放 locale；去掉释放为阳性对照）。

### 确认无误

23. `prefix_tree`：d743cf73 的 ASCII 守卫与"存原始字符再放回"正确、完整——差分模糊（5 种键类型 × 7 种
    输入类型 × 7 种迭代器形态，gcc 默认与 `-funsigned-char`、clang、libc++、clang-cl + MSVC STL），以修复前的
    头文件为阳性对照；回退步数（少退一步的突变为阳性对照）；`add` 中途抛出（`bad_alloc`、值拷贝、hash 逐次
    注入，LSan 干净，故意泄漏的突变为阳性对照）；向量构造的 nullptr、上界、空向量；并发 const 查找 TSan 干净
    （并发 `add` 为阳性对照）。实测。
24. `iochannel_defs.h`：五个前向声明与定义处的模板头、requires 子句逐字一致；单独包含能编译。
25. `stamp_input_iterator` 的其余 stamp/rollback 语义（默认构造、拷贝各自记账、净步数为负、嵌套包装、移动后
    的源、channel 走到末尾后 rollback）：探针 `bad=0`，libstdc++ 断言、libc++ hardening、MSVC 调试迭代器下都跑。
26. `metafunctions.h` 全部概念与特征：约 70 条 static_assert，在 g++、clang（libstdc++ 与 libc++）、macOS
    模拟、clang-cl、Linux clang `-fshort-wchar` 下都成立，有阳性对照。
27. `copyable_mutex`：多线程加锁与"手动加代数后并发首次加锁"TSan 干净（去掉 refresh 锁、改 relaxed、去掉锁内
    复查三个阳性对照都报）；真 fork 下子进程、孙进程多线程并发首次加锁不死锁、计数精确（去掉重建、裸
    `std::mutex` 为阴性对照）；共享库模式下 fork 记录全进程一份，非 PIE 走 COPY 重定位时也是。TSan 在多线程
    进程 fork 出的子进程里抑制一切报告，fork 子进程内的并发只能以手动加代数模拟。
28. `copyable_atomic`：并发全操作与对活对象拷贝、移动、赋值 TSan 干净，拷贝构造那一次读能与 store 同步
    （relaxed 对照报竞争）；六种 T 下全部特殊成员与操作 nothrow（static_assert）。
29. `sing_temp`：02059df2 正确，并且顺带排除了"钩子内构造 init 无限递归"（修复前 ASan stack-overflow）；
    注释允许的并发模式下 TSan 干净（钩子标志、计数改成非原子，以及修复前的头文件，都是阳性对照）。
30. `clocale_wrapper`：e7da984a 删除的右值重载挡住全部临时量形式（18 种实参，gcc 与 clang），经左值引用
    "洗白"的临时量属契约范围；拷贝与拷贝赋值强异常保证，`newlocale`/`duplocale`/`uselocale` 失败无泄漏
    （`--wrap` 注入 + LSan，阳性对照）；本机 890 个 locale 全量往返；多线程共享同一 wrapper TSan 干净；
    3ed0d3cc 逐行审 + Wine。
31. `lru_cache`：插入阶段各抛点完整回滚（1680×4 例，加 rehash 800 例）；参数别名 5 种（get 拿到的指针被驱逐
    后再读为阳性对照）；Capacity 边界；库内用法加锁、不移动、hash 与 `==` 不抛。涉及 `std::list` 的 TSan
    探针必须用 libc++：libstdc++ 的链表指针改写在未插桩的 .so 里，阳性对照在 libstdc++ 上 0 警告。
32. `defs.h`：`IOV2_HAS_CHRONO_TZDB` 在 libstdc++（含旧 ABI）、libc++ 21、MSVC STL 上与 tzdb 实际可用性
    一致；`IOV2_NO_UNIQUE_ADDRESS` 在 clang-cl 上确实压缩空成员；异常类型的拷贝、移动都 nothrow，`what()`
    的生命周期没有问题。实测。（第四轮更正：nothrow 一项只在 libstdc++ 新 ABI 及 libc++、MSVC STL 上成立；libstdc++ 旧 ABI
    下不成立，由标准库的声明所致，不是 IOv2 的问题。）

### 第一轮条目复核

第一轮的条目 5–13 只有结论、没写验证方式，本轮全部用运行验证复核：

- 条目 5、6（Wine + 真实静态 UCRT，`/MT` 与 `/MTd`）、7（故障注入 + LSan）、9（见 23）、11（见 28）：成立。
- 条目 8：前提确实承重（越出前提即 TSan 报竞争、单例被析构两次），成立；launder 一半仍是读码。
- 条目 10：内存序成立（见 27）；[basic.life] 一半在 macOS 真机上核实，libc++ 上各 mutex 的析构没有对象之外的副作用
  （见「真机核实」）。
- 条目 12：只对插入阶段与非自移动成立，见 17–19。
- 条目 13：推翻，见 14。
- `checked-epoch-01.md` 的 #54–#55、#126 仍写 `istreambuf_iterator`/`sputbackc`，现在是
  `ichannel_iterator`/`putbackc`，结论不变。

### 真机核实（2026-12-01，探针分支 `probe/real-machine`）

- **cl.exe**：审查员 D 在 Wine 下跑的 w1、w4、w5（条目 5、6 与 N5 的依据）改用 cl.exe 编译，在 Server 2025（VC 14.52）
  与 Server 2022（VC 14.44）上 `/MT`、`/MTd`、`/MD` 全部 `failures=0`，与 Wine 下的结论一致。
- **Windows 的 UTF-8 ANSI 代码页**与**窄名字含高位字节（`Norwegian Bokmål`）**：托管 runner 不能重启，用清单的
  `activeCodePage` 让进程代码页为 65001，以 `Set-Culture` 换用户缺省（en-US、quc-Latn-GT、nb-NO）。发现条目 40，已修。
  原先的 w3 遍历 BCP-47 语言代码，CRT 按输入的写法报回名字，永远是 ASCII，碰不到长名字；长名字要经 `""` 取得。
- **macOS**（26.7.2，arm64，Apple clang 21，`macos-latest`；探针在 `probe/mac/`）：
  - `querylocale` 的返回值（M1，run 46768927603）：`locale -a` 列出的 288 个 locale 全部建得出来，报回的名字与给的一致、
    都能读回，`is_utf8` 前后一致，没有空名字；`""` 按 `LC_ALL`、`LC_CTYPE`、`LANG` 正确解析；单独的 `"UTF-8"` 被
    `newlocale(LC_ALL_MASK, …)` 拒绝；环境里是不存在的 locale 时以 `""` 构造抛异常（`ori_facet_buf` 退回 `"C"`）。
    例外只有 `"C"` 与 `"POSIX"`，发现条目 41，已修。
  - Apple 的 `newlocale(LC_ALL_MASK, "C", NULL)` 不共享对象（M2，run 46769236211）：每次返回新对象，`freelocale`、拷贝、
    移动、赋值、守卫在 8 线程下混用，plain、ASan/UBSan、TSan 都没有内存错误。共享的只是条目 41 的名字缓冲区。
  - libc++ 各 mutex 的析构（M3，run 46768927603）：`std::mutex`、`recursive_mutex` 的析构只改对象自身 4 个字节，
    `shared_mutex` 改 12 个；在加了锁的对象上不调析构、重建 100 万次，堆用量不变。条目 10 的 [basic.life]/5 一半成立。
  - `refresh_after_fork` 重建 `recursive_mutex` 时抛 `system_error`（M4，interposer 让 `pthread_mutex_init` 失败一次）：
    正常情况下 100 万次构造一次都没抛；注入失败后第一次 `lock()` 抛 `system_error`，第二次成功。若在重试成功之前析构，
    `~TMutex` 作用在没有对象的存储上，属于 UB（实测无害，`pthread_mutex_destroy` 作用在旧的字节上）。三个平台都走不到：
    Apple 的 `pthread_mutex_init` 不分配内存，glibc 的 `recursive_mutex` 构造不抛，Windows 没有 `fork`。不改代码，记录在此。

### 未覆盖

**Windows 后端**

- quc 机器上 CRT 报出的复合名字各类别都是读不回的窄名字，条目 22 之后明确拒绝。若要接受，接口得收宽名字。

**io / facet 层（未验证）**

- 其它设备与转换器是否也有条目 35（`zlib_cvt`）那样的末尾误报：本轮查过 `code_cvt`、`newline_cvt`、vigenere、zlib；
  `code_cvt_stdio`、`runtime_cvt` 包装后的组合、`std_device`（管道、终端）没查。
- io 层的稳健性（条目 35 调研时提出，未做）：数值等提取在 `!= end` 之后解引用遇到 `eof_error` 时，按"输入结束"收尾，
  而不是丢弃已解析的值。`zlib_cvt` 修好后库内已无此触发路径，只防转换器报错末尾的情形。

**其它**

- 方法提示：涉及 `std::list`（可能还有 `std::map`/`set`）的 TSan 探针必须 `clang++ -stdlib=libc++`；TSan 在多线程进程
  fork 出的子进程里抑制一切报告；GCC 15 在 `-O0` 时默认打开 libstdc++ 断言，要看"不开断言"的行为须加
  `-D_GLIBCXX_NO_ASSERTIONS`；Wine 只在 wineserver 启动时读 `LANG`，且本机 glibc 没有 `quc_GT.UTF-8`，quc 用户缺省
  只能在真机上用 `Set-Culture` 造；macOS 上的动态库行为（atfork、可见性）用分支 `probe/macos-atfork` 那样的
  macos-latest 作业验证；本机没有的 SDK 头文件，假头文件要照真头文件逐字抄（条目 38 第一轮 CI 即因凭记忆写错名字而漏检）；
  Windows 上进程的 UTF-8 代码页可用清单的 `activeCodePage` 模拟，探针输出非 ASCII 名字时不要用 `printf` 的 `%ls`（转换失败
  会把整行截断），并把标准输出设成无缓冲，否则进程被终止时什么也看不到。
- locale 名的接口改用宽字符（2026-12-01 维护者提出）：Windows 上能从根本上避开代码页问题（内部的 `all_name` 本来就是宽的），
  但牵涉 `clocale_wrapper`、locale 与 facet 的构造、`code_cvt::code()` 等公开接口，POSIX 上又天然是窄的，属破坏性改动，
  留待 3.0 讨论；2.x 里可先加宽字符的重载（如 `clocale_wrapper(std::wstring_view)`、`ctype_wname()`）。

---

## 第三轮（2026-12-02，基于 `e4998230`）：`common/`

六名审查员分文件并行，方法同第二轮；Windows 的结论用 clang-cl + xwin 的真实静态 UCRT 与 MSVC STL 在 Wine 下运行，
macOS 的结论来自 Apple 开源代码（Libc、dyld、xnu）逐行核对与本机编出的 macOS 分支。确认问题 6 条、存疑 8 条，报告在仓库
根目录 `issues.md`，已处理的移入本节后即从报告中删去，全部处理完后报告随之删除。问题 1、6 修在 PR #605（条目 42、43），同一 PR 补了两条测试缺口的
用例；问题 2、3 见条目 44、45，问题 4、5 见条目 53、54；存疑 8、7、4 见条目 55–57，存疑 1 见条目 58，存疑 2、3 见条目
59、60，存疑 5、6 见条目 61、62。「顺带看到」里 macOS `"UTF-8"` 的两条见条目 63，NOMINMAX 一条见条目 64，`timeio.h`
一条见条目 65，MSVC STL 一条见条目 66，Windows 中性名一条见条目 67。确认无误的部分见条目 46–52。

### 已修复

42. **Windows：复合名里某类别的值达 131 个字符时 CRT 终止进程**：单类别的 `_wsetlocale` 接受任意长的值（`,` 之后当修饰符
    整体忽略，`.代码页` 只取前 15 个字符），UCRT 的复合名解析器却把每个值拷进 131 个宽字符的内部缓冲区（`MAX_LC_LEN`，不在
    公开头文件里），放不下即以无效参数 fast-fail（0xC0000409），`catch`、SEH、无效参数处理器都拦不住。`clocale_create` 逐类别
    校验复合名后又把它整个交给 `_wsetlocale(LC_ALL, …)`，于是这样的名字让构造 `clocale_wrapper` 的程序直接退出；`LC_ALL` 等
    环境变量是这种名字时，只包含 `objects.h` 的程序在静态初始化期间就退出。校验本已逐类别设好线程的 locale，复合名通过后不再
    交给复合名解析器，直接读回 CRT 报出的名字。顺带：类别值为空（如末尾的 `LC_TIME=`）的复合名此前抛 `io_error`，现在该类别
    取用户缺省，与单类别 `setlocale` 一致；第三轮 C2 的 26 个畸形名里只有这两个结果改变。Wine（`/MT`）下 130、131、200、10 万
    字符的两种变体都能构造，同一程序里的裸 CRT 在 131 处照样终止（对照），设环境变量的子进程退出 0；改后新走到的 CRT 调用遇到
    长输入都返回 NULL，不终止。用例 `ClocaleWrapperWindows.ACompositeNameWithALongValueBuilds`（改动前的头文件上进程终止）。
43. **`stamp_input_iterator` 双向特化能从 `std::default_sentinel` 隐式构造**：条目 14 把哨兵比较交给底层迭代器，但以
    `default_sentinel_t` 构造的构造函数不是 `explicit`。底层迭代器（`std::vector` 的迭代器、指针）不接受 `default_sentinel`
    时，`it == std::default_sentinel` 经隐式转换照样编译，比较的却是值初始化的迭代器（未定义行为，调试迭代器断言）；
    `std::sentinel_for` 因此误判为真，`std::ranges::find(it, std::default_sentinel, x)` 越过末尾读（ASan heap-buffer-overflow）。
    构造改为 `explicit`，这样的写法编译不过；直接初始化不受影响，库里没有用到这个转换（timeio、prefix_tree 及其用例在 g++、
    clang、clang-cl 下照常编译）。依赖隐式转换的代码本来就是未定义行为，所以算缺陷修复进 2.x；构造本身仍留待 3.0 删除。用例
    `StampInputIterator.ASentinelIsJudgedByTheWrappedIterator` 加两条 `static_assert`（改动前的头文件上正好这两条失败）。
44. **比 IOv2 早登记的 `pthread_atfork` 子进程回调里加 `copyable_mutex`，子进程永久阻塞**：glibc 按登记顺序执行子进程回调，
    header-only 模式下 IOv2 的回调在第一个包含 `copyable_mutex.h` 的翻译单元初始化时才登记。排在前面的回调（带优先级的构造
    函数、依赖库，或只靠链接顺序：不含 IOv2 头文件、链接在前的源文件的静态初始化）执行时代数还没加一，`refresh_after_fork`
    当作没 fork 过，去等子进程里不存在的持有者。同根变体：多线程的子进程再 fork 时它的别的线程正持有 `refresh`，孙进程里这样
    的回调加一把过期的锁，卡在 `refresh` 上。共享库模式下 libiov2 先于依赖它的模块初始化，实测不触发。改为另登记 prepare 与
    parent 回调：prepare 记下 `getpid()`、`forking` 加一，parent 减一（用计数而非标志：glibc 2.42 实测两个线程可同时处在
    prepare 阶段，标志会被另一次 fork 的 parent 回调清掉）。加锁的快路径多查 `forking`，不为零且进程号不同，即是 IOv2 的子进程
    回调还没跑的子进程，先补做子进程回调的事（代数加一、重建 `refresh`、计数清零）；子进程回调见计数已为零就不再加代数。先查
    计数再比代数，孙进程变体（锁的代数已过期，会直接去抢 `refresh`）才一并覆盖；审查报告里"代数相等时才查标志"的草案漏掉它。
    慢路径拆成单独的成员函数，否则 clang 不再内联 `lock()`，无竞争的一对 lock/unlock 慢约 1 ns；拆开后 gcc、clang 上与改前
    相差 0.3–0.4 ns（9 种代码对齐取中位数，基数约 10–11 ns），在布局噪声之内。父进程一侧：4 个线程加锁、2 个线程并发各 fork
    200 次、早登记的 prepare 回调也加锁，父进程代数始终为 0、计数归 0，子进程全部通过，ASan/UBSan 与 clang TSan 都干净。
    用例 `CopyableMutex.AChildHandlerRegisteredBeforeIOv2sTakesALockAnotherThreadHeld` 与
    `CopyableMutex.AnEarlyChildHandlerInAGrandchildGetsPastARebuildUnderWayAtFork`（优先级 101 的构造函数登记，只在 Linux
    glibc 的 header-only 模式下做，共享库模式下 libiov2 总是先登记；先断言早登记的回调确实先于 IOv2 的执行）：补做改成空
    操作时两例都失败，照草案只在代数相等时补做时孙进程一例失败。
45. **Windows：`_wsetlocale(…, nullptr)` 返回 NULL 时赋给 `std::wstring`**：UCRT 的 `_wsetlocale` 即使只是查询也要分配
    （为本次调用复制一份 locale 数据，LC_ALL 还要拼复合名），失败时返回 NULL。`clocale_enter_thread_mode` 与
    `clocale_create` 读 LC_TIME 名字的两处直接把它赋给 `std::wstring`，在 MSVC STL 上就是 `wcslen(nullptr)`：访问冲突，
    `catch (...)` 拦不住；而库对分配失败的约定是抛 `std::bad_alloc`，同文件其余查询都判了空。两处改为判空后抛
    `bad_alloc`，由已有的 catch 恢复线程的 locale 与模式。在 xwin `/MT` + Wine 下顶替 libucrt.lib 的分配函数、逐次注入
    失败：构造 `clocale_wrapper`、`clocale_user`、解析初始 locale 时改前崩溃的注入点都变为抛 `bad_alloc`，线程状态全部
    复原。注入要在链接时顶替静态 UCRT 的分配函数，没有写成用例。
53. **MSVC 迭代器调试构建下，析构 `prefix_tree` 时任一次分配失败即终止进程**：条目 33 的修复用 `std::vector` 做工作表拆树，
    而 MSVC STL 在 `_ITERATOR_DEBUG_LEVEL != 0` 时连 `vector` 的默认构造（noexcept）也要分配容器代理，失败即 `std::terminate`，
    放进 `try` 也接不到。于是每个节点（叶子、空树的根也算）析构都要分配一次；`add` 抛 `bad_alloc` 后栈展开销毁树时，本可由
    流转成失败位的异常变成进程终止。别的标准库上工作表扩容失败会退回递归，长键照样可能爆栈。改为把待拆的节点穿成单链表，
    链指针 `next_pending` 放在节点自身（每个节点多 8 字节），拆树不再分配，`try`/`catch` 与递归退路一并删去。不加成员的
    指针反转（Deutsch–Schorr–Waite）要靠"总从第一个非空槽位下行"认回反转的指针，度数大的节点还会退化成平方，没有采用。
    xwin `/MTd`、`/MT` 下，三种析构情形在所有分配都失败时都存活，析构中 0 次分配；逐点注入扫描（构造、`add`、移动三类入口，
    一次失败与持续失败）与 53a5076d 逐行相同，只有节点大小 96 B → 104 B 不同：改前 58 次终止，改后 12 次，其中 10 次在
    MSVC STL 自己的 `unordered_map` 代理分配里，2 次是演示 `try` 接不住的对照。用例
    `PrefixTreeAllocFailure.TakingATreeApartAllocatesNothing` 数全局 `operator new` 的调用：空树、分叉的树、千字符的长链
    析构时都是 0 次；改前的头文件上 libstdc++ 分别多 0、3、1 次，`/MTd` 下多 1、8、1002 次。它不随迭代器调试跳过，CI 的
    windows-msvc-debug（cl.exe `/MDd`）照常运行。替换 `operator new` 的代码随之从 lru 的用例移到
    `test/common/alloc_failure/` 下共用的 `replaced_new.cpp`。
54. **MSVC STL：插入引发 rehash 时 hash 或 `==` 抛出，`lru_cache` 的哈希表被整个清空**：MSVC 的 `unordered_map` 不缓存
    哈希值，rehash 时对每个键重算 hash，落到非空桶还调 `==`，中途抛出即由守卫清空整张表。`lru_cache` 的回滚只撤掉链表里的
    新项，于是链表 N 项、哈希表 0 项：旧键全部取不中，再放这些键时链表里出现重复键的节点，驱逐可能删错哈希表项，直到孤儿
    节点被逐个挤出才自愈。04764124 的 @note（抛出时最多丢掉最久未使用的一项）因此在 MSVC 上不成立；容量 ≥9 才可能触发，
    库内两个实例的 hash 与 `==` 都是 noexcept，触发不了。改为：hash 或 `==` 可能抛出时，`put`/`try_put` 在改动之前、哈希表
    为空时先 `reserve(Capacity)`。空表 rehash 两者都不调；之后哈希表最多 `Capacity` 项（先驱逐再插入），桶数只增不减（erase
    不 rehash，移动时随元素转移，`reserve` 只增，均对 MSVC 14.44 的 `xhash` 核对过），不再 rehash；被移走的对象哈希表变空，
    下次插入重新 reserve。代价是这类键的缓存第一次插入就按容量分配桶。@note 不改，CHANGELOG 不记（04764124 未发布）。用例
    `LruCacheFaultInjection.AHashThrowingInARehashLosesNoKey`、`AnEqualityThrowingInARehashLosesNoKey`：容量 16 的缓存放
    8 项，放第 9 项时 hash（或 `==`，此时 hash 恒为 0）逐次抛出，put、try_put 各分新建与被移走两种。xwin `/MTd` 下改前的
    头文件在 hash 第 3–10 次、`==` 第 17–44 次抛出时丢键，与读码预测的 rehash 内 8 次 hash、28 次 `==` 吻合，四种组合都
    失败；改后 `/MTd`、`/MT` 都通过。libstdc++、libc++ 的 rehash 两者都不调，改前即通过。
55. **macOS arm64e：传给 `pin_image_of` 的函数指针带 PAC 签名，钉住静默失效**（存疑 8）：arm64e 上函数指针的高位是指针
    认证的签名，`reinterpret_cast` 不剥掉它，条目 38 的钉住拿它比对各映像 `__TEXT` 段的区间，一个也落不进（真机上带签名的
    `0x865c800104aec510` 找不到映像，剥掉后的 `0x104aec510` 找到插件），于是什么都没钉、也不报错。插件卸载后宿主再 fork，
    libpthread 先在父进程里调 prepare 回调（条目 44 加的），宿主自己 SIGSEGV；条目 38 那时只有子进程回调，崩的是子进程。
    arm64、Linux 与共享库模式不受影响。审查时以为第三方 arm64e 程序要加启动参数才能运行，只拿到 IR 证据；macOS 26 的托管机
    其实直接运行，端到端探针（宿主不用 IOv2，插件 header-only）在 arm64e 上：改前卸载后不驻留、宿主退出码 139，剥签名后仍
    驻留、fork 正常。改为定义了 `__arm64e__` 时先 `__builtin_ptrauth_strip`（密钥 0，即函数指针用的 IA）。没用
    `__has_feature(ptrauth_calls)`：要分两层 `#if`，否则没有 `__has_feature` 的编译器在预处理时就报错（`&&` 不短路）；
    `__PTRAUTH__` 恰在内建函数可用时定义，但没核实 Apple clang 是否定义它。本机以 `arm64e-apple-macos14` 为目标编出
    macOS 分支：`pin_image_of` 收到 `ptrauth (ptr @…, i32 0)` 并调 `llvm.ptrauth.strip`，arm64 目标上没有。用例
    `ForkUnload.AnArm64ePluginIsPinnedToo`：arm64 进程载入不了 arm64e 模块，套件以 `posix_spawn` 启动按 arm64e 编的宿主
    `helpers/test_fork_host.cpp`，由它载入按 arm64e 再编一份的插件，流程同条目 38 的用例。配置时试跑一个 arm64e 程序成功
    才编这一对；sanitizer 模式不编（运行库没在 arm64e 上试过）；其余情形跳过并写明原因。
56. **macOS：钉住用的 `dlopen` 不带 `RTLD_LOCAL`，把宿主以 `RTLD_LOCAL` 载入的插件改为全局**（存疑 7，连同「顺带看到」
    第 3 条）：macOS 的 `dlopen` 两个标志都不写时按全局处理；dyld-1378（`DyldAPIs.cpp:1430–1432`）对已载入、隐藏的映像
    这样调用时把它去隐藏，而且在 `RTLD_NOLOAD` 提前返回之前。条目 38 的钉住（`dlopen(name, RTLD_LAZY)`）与共享库模式的
    `pin_module_of`（`RTLD_LAZY | RTLD_NOLOAD | RTLD_NODELETE`，v2.0.0 起就有）都在插件自己的静态初始化里执行，宿主的
    `dlopen(plugin, RTLD_LOCAL)` 还没返回，插件已是全局：`dlsym(RTLD_DEFAULT, …)` 找得到它的符号，之后载入的映像合并弱
    定义时不再跳过它（`Loader.cpp:3005–3007`），并记进进程级的 `weakDefMap`。macos-latest 真机：插件 P、Q 各有一份
    `inline int skew_var`（1 与 2），Q 以 `RTLD_LOCAL` 后载入；P 包含 IOv2 时 Q 读到 1，P 不包含或钉住带 `RTLD_LOCAL`
    时读到 2，P 以 `RTLD_GLOBAL` 载入时读到 1（对照）。glibc 的 `RTLD_LOCAL` 为 0，`RTLD_NOLOAD` 只在带 `RTLD_GLOBAL` 时
    提升，Linux 不受影响。两处都加 `RTLD_LOCAL`：dyld 只在新载入时按它设隐藏，对已载入的映像只会去隐藏
    （`JustInTimeLoader::hiddenFromFlat` 只有清除的分支），宿主以全局方式载入的插件照旧是全局；`RTLD_LOCAL` 不在 Apple
    `dlfcn.h` 的 Darwin 扩展块里，只定义 `_POSIX_C_SOURCE` 的 header-only 插件也看得见。测试辅助 `plugin::resident()` 的
    `dlopen(…, RTLD_NOLOAD)` 同样会去隐藏，一并加上。用例 `ForkUnload.APluginLoadedLocallyStaysHidden`（header-only）与
    `PluginUnload.APluginLoadedLocallyStaysHidden`（installed-shared），只在 macOS 上做：在新进程里以 `RTLD_LOCAL` 载入
    插件，查 `dlsym(RTLD_DEFAULT, …)` 找不到它导出的函数；再以 `RTLD_GLOBAL` 打开一次应找得到，作为用例自带的对照。共享库
    模式那一半在 v2.0.0 里，CHANGELOG 记一条。
57. **macOS：`is_utf8()` 按名字推出的 CODESET 判断，不带编码后缀的 UTF-8 locale 判为否**（存疑 4）：Apple Libc 的
    `nl_langinfo.c:54–65` 取名字里 `.` 之后的部分作 CODESET，没有 `.` 时只认 `C`/`POSIX`/`UTF-8`，其余为空串。macOS
    26.7.2 真机 288 个名字里数据是 UTF-8 的 166 个，判错 83 个：82 个不带后缀的名字（`en_US`、`zh_CN`……，LC_CTYPE 都链到
    `../C.UTF-8/LC_CTYPE`）与 `sr_RS.UTF-8@latin`（CODESET 报 `"UTF-8@latin"`）；没有反向误判。82 个名字其余类别里 IOv2
    会读的字符串全是合法 UTF-8（ISO8859 名字为阳性对照），所以当 UTF-8 locale 站得住。macOS 的 `wchar_t` 不算 Unicode，
    没有经宽字符转换的退路：用这些名字时 `numeric_conf`、`monetary_conf`、`timeio_conf` 与 `collate_conf`（经 posix 的
    `collate_is_utf8`）的 `char8_t` 版抛 `io_error`，`messages_conf<char>`、`<wchar_t>` 抛出或在 `throw_if_fail` 为假时
    悄悄得到空词典；审查报告只列了其中三处。改为 macOS 上两层都过才为真：名字不声明别的编码（CODESET 为 `"UTF-8"`、空串或
    以 `"UTF-8@"` 开头），且在该 locale 下 `mbrtowc` 把 U+00E9、U+4E2D、U+1F600（2、3、4 字节）解成这些码位；拿不准时为
    否，Linux 照旧看 CODESET。Apple Libc 的 `setrunelocale.c` 按 LC_CTYPE 文件的编码字段选解码器，14 个名字对应 11 种实现，
    逐个读码：NONE 吃一个字节，ASCII 对 0xC3 报 EILSEQ，EUC（含 -CN/-JP/-KR/-TW）、GBK、GB18030、GB2312、BIG5 把字节拼成
    `wchar_t`（`C3 A9` 存 0xC3A9，`E4 B8 AD` 只吃两个字节），MSKanji 把 0xC3 当单字节字符，都过不了；UTF2 是 `utf8.c` 改出的
    最多 3 字节的变体，前两项与 UTF-8 一致，第三项（4 字节）把它挡掉。只看名字的旧判法对"名为 `.UTF-8`、数据却不是"的
    locale 会误判为真，两层判法不会。本机以 `-D__APPLE__` 与空的 `xlocale` 假头文件在 glibc 上编出 macOS 分支（gcc、
    clang 各一遍）：13 个 locale 全部判对；去掉名字一层只留试解时，glibc 的 GBK、GB18030、EUC-JP、BIG5、KOI8-R、
    ISO-8859-1（`wchar_t` 都是真正的 Unicode 码位，比 Apple 更难）也都判否；调用前后线程的 locale 不变。用例：
    `ClocaleWrapper.IsUtf8TellsTheEncoding` 加 macOS 一段（`en_US`、`zh_CN`、`sr_RS.UTF-8@latin` 为真，`cs_CZ.ISO8859-2`
    为假）；`NumericChar8.AMacNameWithoutAnEncodingSuffixIsUtf8`（`numeric_conf<char8_t>("en_US")` 能构造，与
    `en_US.UTF-8` 读出的一致）。v2.0.0 起就有，CHANGELOG 记一条。
58. **放回之后仍报"已观察到输入结束"，流里还有字符却置 eofbit**（存疑 1，连同「顺带看到」第 4 条）：`ichannel_iterator`
    在 `operator*` 取不到字符或判等时 `is_eof()` 为真时置 `saw_eof`，`putbackc` 不复位，提取运算符据此置 eofbit。解析读过
    头碰到末尾、再把多读的字符放回时，流里还有字符，接下来的提取却被哨兵拒掉：channel 版 `max_match` 查时区树，
    `"EST5" >> get_time(&tm, "%Z")` 试 `EST5EDT` 后取 `EST`、放回 `'5'`，接着 `>> int` 失败。同型的有 timeio `%z` 读
    `"+08:"` 放回 `':'`，`facet_helper::step_back` 退回在末尾只对上一部分的多字符千位分隔符或小数点，以及
    `stamp_input_iterator<ichannel_iterator>` 的 `--`/`rollback()`（`%EY`）。注释写的是"任何观察到输入结束的时刻"置位，
    第一期条目 421 的判据"本次操作还需要一个字符而没有"也说得通；但本库流级 `putback()`、标准的 `unget` 都先清 eofbit，C 的
    `ungetc` 也清文件结束指示符，定为缺陷。`putbackc` 压回成功后复位报告位，它于是反映最后一次观察；四处放回都经过它，不必
    分别改。复位放在压回之后：通道的 `putbackc` 可能在 `switch_to_get()` 或扩容时抛出，那时通道不变，报告位也应不变。带缓存
    字符的迭代器第一次压回成功、第二次抛 `bad_alloc` 时报告位仍为真：只在用户拿后置 `++` 的旧副本放回且内存耗尽时发生，后果是
    eofbit 随 otherfailbit 一起置上，`clear()` 一并清掉，不处理。修好的情形之外唯一的行为变化：`"EST5"` 配格式 `"%Z5"`，
    `'5'` 被字面量读走，此前置 eofbit、现在不置，与 `putback()` 之后 `get()` 取走最后一个字符相同；gcc-debug 全量没有用例
    依赖现状。用例（撤掉复位即失败，确认重编过）：`IchannelIterator.PuttingACharacterBackWithdrawsTheEndOfInputReport`；
    `PrefixTree.BackingUpFromTheEndWithdrawsTheEndOfInputReport`（通道与 stamp 两种形态，恰好读到末尾的 `"EST"` 仍报末尾，
    作对照）；`NumericChar.ASeparatorCutShortAtTheEndLeavesTheInputNotAtItsEnd`；
    `TimeioChar.AColonPutBackAtTheEndLeavesTheInputNotAtItsEnd`；`IoBaseManipTime.WhatGetTimePutBackIsLeftForTheNextExtraction`
    （流级端到端，只在 `std::tm` 带得了时区或偏移的平台上做）。v1.0.0 起就有，CHANGELOG 记一条。
59. **逐个放回的途中内存耗尽，剩余输入出现缺口：只写文档，不修**（存疑 2，连同「顺带看到」里同型循环的一条）：
    channel 版 `max_match` 逐个 `putbackc` 放回多读的字符，通道的读缓冲区越过 SSO 容量扩容时可能抛 `bad_alloc`；此时最后读的几个已
    放回，更早读的随函数里的局部记录销毁，剩余输入既不在抛出点，也不连续（libstdc++ 上逐点注入复现，ASan/UBSan/LSan 干净）。
    同型的还有 `steppable_back` 版 `max_match` 经 `stamp_input_iterator<ichannel_iterator>` 的 `--`、`facet_helper::step_back`
    与 `stamp_input_iterator::rollback()`（后两处只读码）；只压回一个字符的地方（timeio `%z` 的 `':'`、流级 `putback()`）
    失败即一个没放回，不受影响。读的途中抛出时已读字符不退回，与第一期条目 117 的既定语义一致，按此结；放回阶段的缺口则不
    符合 117 的"停在抛出点、无丢失"。要修，得让通道在放回前一次性预留容量（`m_read_buf` 私有，iochannel 要加公开接口，
    `ichannel_iterator` 与 stamp 再转发），四处循环先预留、失败则一个都不放回，退化为 117；改成一次压回整段（`basic_string`
    的成员函数抛出时无副作用）同样要加公开接口。缺口只在内存耗尽时出现，流已置 otherfailbit，用户 `clear()` 后接着读才看得
    到；stamp 的 `--` 与 `rollback()` 都是压回成功才出记录，字符只丢在调用方随异常销毁的局部记录里。为此加公开接口不划算，
    定为只写文档：两个 `max_match`、`step_back` 与 `rollback()` 的注释写明放回途中抛出时剩余输入不连续，`max_match` 一并
    写下 117 的读途中语义。
60. **`steppable_back` 与第三特化的注释只说"能后退一步"，算法却可能连退多步：补文档**（存疑 3，连同「顺带看到」里
    timeio `@tparam TIter` 过时的一条）：`stamp_input_iterator` 第三特化的 `rollback()` 连退的步数等于净前进数，
    `steppable_back` 版 `max_match` 退 `depth - found_depth` 步，timeio `%EY` 换候选格式前整体回滚；概念只查语法，只保证
    退一步的单趟迭代器（以 `ungetc` 实现 `--` 的那种）也满足。以 `back_limit=1` 的共享位置迭代器实测，日文"令和元年"与
    改造过的纪元两例在三种标准库上都出错：`--` 抛出时调用方得到异常而不是解析失败，悄悄失败时下一个候选从错误的位置读起。
    在"`--` 可连续后退"的前提下代码正确，库内唯一非双向的 `steppable_back` 类型 `stamp<ichannel_iterator>` 的记录没有上限，
    只影响用户自定义的迭代器；这一能力编译期、运行期都查不出来，只能写进契约，代码不改。`steppable_back` 的说明改为"是否
    提供 `--`"，加 @note 写明语义要求与违反的后果；第三特化与文件开头的类注释去掉"一步"，第三特化写明回滚的要求；timeio
    三处 `@tparam TIter` 由"双向迭代器或 `ichannel_iterator`"改为与约束一致的 `steppable_back`（`--` 须能连退多步）或
    `ichannel_iterator`。
61. **Windows：CRT 只为简单名字设上部分类别，仍当作成功**（存疑 5）：UCRT 的 `setlocale(LC_ALL, 简单名)` 逐个类别设置，
    只要一个类别成功就报新名字，失败的类别沿用线程原值，读回成复合名。原以为只在内存耗尽时出现：`/MT` 静态 UCRT 上逐点
    注入，`clocale_create` 290 个注入点里 124 个正常返回但结果不同，`clocale_user` 守卫内 121 次处于混合 locale（两台真
    Windows 与 Wine 逐行一致）。扫描全部系统 locale 配 ANSI、OEM、`.utf8` 代码页，再加几个名字配全部已装代码页（约 5500
    个名字）：两台 runner（Server 2025、2022）的 `/MT`、`/MD` 四组一致，LC_CTYPE 不接受 14 个代码页（10001、50220、
    50221、50222、50225、50227、50229、52936、55000–55004、57006）而其余四类接受，`".10001"`、
    `"English_United States.50220"` 等 42 个名字不缺内存也只设上一部分（Wine 只装了 68 个代码页，只出 10001）；IOv2 照常
    构造，`ctype_name()` 报 `"C"`。改为：请求的是简单名而读回复合名，即当作 CRT 拒绝，`clocale_create` 返回空
    （`clocale_wrapper` 抛 `io_error`），`clocale_use` 恢复后抛 `io_error`；只看返回的名字，不多分配。报空而不抛
    `bad_alloc`：返回 NULL 本就分不清拒绝与内存耗尽、一律当拒绝，而不缺内存的部分成功只能算拒绝。注入下 `create_plain`
    的 124 次剩 3 次（名字对而 BCP-47 名缺失），`user` 的 121 次都改为 `io_error`、线程复原。查不出来的写进文档
    （`clocale_wrapper` 构造、`clocale_user` 析构）：复合名请求的 14 次（名字对、`time_cp` 等派生字段错）、上面那 3 次、
    `clocale_restore`（noexcept，在析构路径上）。`time_cp` 读不回 LC_TIME 的名字时退回 `ctype_cp` 不变：那是 #579 为 quc
    加的，返回值分不清读不回与内存耗尽。是否复合名的判断抽成 `clocale_is_composite`。`/MD` 的注入没做（ucrtbase.dll 的
    分配函数顶替不了，Application Verifier 的低资源模拟是随机的）。用例
    `ClocaleWrapperWindows.ASimpleNameSetForSomeCategoriesOnlyIsRefused`（改动前的头文件上两条 10001 的断言失败，确认
    重编过）。v2.0.0 起就有，CHANGELOG 记一条。
62. **Windows：复合名的判定比 CRT 严**（存疑 6，连同「顺带看到」里 POSIX 侧的宽松没写明的一条）：凡含 `=` 即按复合名
    检查，而 CRT 以 `LC_` 打头判定；末尾 `;` 之后的空段被当作不认得的类别。于是五类齐全、末尾带一个 `;` 的复合名（CRT 与
    glibc 都接受）和 `"English_United States.1252,a=b"`（CRT 当简单名，`,` 后是修饰符）都抛 `io_error`（两台真 Windows
    的 `/MT`、`/MD` 与 Wine 相同）。C 只说名字由实现定义，按"C 没说的跟实现走"放宽：存疑 5 抽出的
    `clocale_is_composite` 改为以 `LC_` 打头，检查器在末尾正好一个 `;` 时结束。静态 UCRT 的探针确认 CRT 的判定区分大小写：
    `lc_`、`Lc_`、`lC_` 打头的都当简单名拒绝，`lc_time=` 后跟 200 个字符也不终止进程（大写的同样名字终止，即条目 42），
    比较类别名也区分大小写。`LC_CTYPE` 这类不带 `=` 的名字（含后跟 200 个字符的）CRT 返回 NULL、不终止；IOv2 由自己的
    检查器拒绝，不交给 CRT 的复合名解析器。末尾 `;;` CRT 拒绝，IOv2 也拒绝。重复的类别 CRT 与 glibc 都接受、以后一个为准，
    IOv2 照旧拒绝：那是写明的契约，重复多半是写错。（第四轮更正：CRT"接受、以后一个为准"只在两次中有一次不改变该类别时成立；
    两次都改变该类别时，UCRT 的复合名解析器访问冲突或终止进程，Wine 与真 Windows Server 2022/2025 的 `/MT`、`/MD` 相同。
    IOv2 拒绝重复类别因此是承重的：将来若照 glibc 放宽，仍须由 IOv2 逐类别设置，不能把这样的名字交给 CRT。）glibc 另外接受末尾的多个 `;`（本机 glibc 2.42 实测）；这两处差别写进
    `clocale_wrapper` 构造函数的文档，「顺带看到」那一条随之了结。CHANGELOG 里尚未发布的复合名一条补上判定方式。用例：
    `ACompositeNameGivesEveryCategoryOnce` 加末尾 `;` 接受、`;;` 拒绝；新用例
    `ClocaleWrapperWindows.ANameNotStartingWithLcIsASimpleOne`（`a=b` 的短名与后跟 200 个字符的长名都能构造，小写复合名
    带长值抛 `io_error`、不终止进程）。改动前的头文件上，前者末尾 `;` 那条与后者都失败。
63. **macOS：只含 `LC_CTYPE` 类别的 locale 名（`"UTF-8"`）建不出 wrapper，初始 `LC_CTYPE` 退回 `"C"`**（「顺带看到」
    里 `code()` 文档与 `resolve_locale` 两条）：`clocale_create` 只用 `newlocale(LC_ALL_MASK, …)`，Apple 的 `UTF-8` locale 只有 `LC_CTYPE` 一个类别，
    于是被拒。`LC_CTYPE=UTF-8` 而 `LANG` 未设（macOS 终端与 ssh 会话常见）时，`resolve_locale` 校验失败、按文档退回
    `"C"`，宽字符标准流以 ASCII 起步，输出非 ASCII 字符即置 `cvtfailbit`；以 `""` 构造（`switch_code("")`）倒能得到
    `"UTF-8"`，换走后再交回 `switch_code()` 置 `cvtfailbit`，与 `code()` 文档"可再交给 `switch_code()`"不符。同一环境下
    C 程序 `setlocale(LC_ALL, "")` 与 libc++ 的 `std::locale("")` 都得到 UTF-8 的 `LC_CTYPE`，按"先遵照 C"定为缺陷。只改
    `resolve_locale` 不够：wcout/wcin、默认 locale 的 ctype、messages 都按这个名字再建 wrapper。改为：macOS 上
    `LC_ALL_MASK` 拒绝、名字又非空时，以 `LC_CTYPE_MASK` 再试，其余类别为 `"C"`，与 `""` 在该环境下所建相同；`""` 不走
    回退，环境指向不存在的 locale 时照旧失败（`switch_code` 的文档写明）。Apple 的 `newlocale` 对部分掩码、`base` 为空时
    以线程**当前**的 locale 为底（只有 `LC_ALL_MASK` 以 C 为底），且复制 `base` 而不接管（Libc-1752.120.2 的 `xlocale.c`，
    与 main 分支相同；POSIX 与 glibc 都是接管），所以先建 `"C"` 作 `base`、用后自行释放。glibc 没有只含部分类别的
    locale，不受影响。代价：macOS 上以 `"UTF-8"` 建 collate、numeric 等 facet 时得 C 的数据，比
    `setlocale(LC_ALL, "UTF-8")`（失败）宽。`code()` 的文档由此成立，不改；`clocale_wrapper` 构造函数补注记，
    `ctype_name()` 的 macOS 注记改写。用例：`ClocaleWrapperMacosEnv.ACtypeOnlyLocaleNameBuildsAWrapperWithTheRestC`
    （取代断言抛异常的 `ACtypeOnlyLocaleNameBuildsNoWrapper`；先把线程 locale 切到 `fr_FR.UTF-8` 再建，查小数点仍为
    `.`——按 Apple 源码，`base` 为空时它会随线程变成 `,`）；`LocaleChar.InitialLocaleNamesFollowTheEnvironment` 加 macOS
    的 `ctype-only` 子进程；`IoObjectsWchar.ACtypeOnlyLocaleNameRoundTripsThroughSwitchCode`（wcout、wcin）。三者只在
    macOS 上运行，本机只做了模拟编译。v2.0.0 起就有，CHANGELOG 记一条。
64. **Windows：先包含 `<windows.h>`（未定义 `NOMINMAX`）再包含 IOv2 的头文件，编译失败**（「顺带看到」里 NOMINMAX 一条）：
    `<windows.h>` 把 `min`、`max` 定义成函数式宏，头文件里 `std::min(a, b)`、`std::numeric_limits<T>::max()`、
    `year::min()` 这类写法都被展开。审查记的是 44 处，实为 23 个头文件里的 65 行（POSIX 后端另有 5 行，Windows 上不编译，
    没改）。库本来就刻意不包含 `<windows.h>`，免得把 `NOMINMAX` 这类宏强加给使用者（`win32_api.h`），与之一致的做法是
    不怕使用者的宏，所以改代码，不在 README 里要求定义 `NOMINMAX`：名字加括号，挡住函数式宏的展开，语义不变
    （`std_device_backend.h` 早有先例）。不用 `push_macro`/`#undef`：每个头文件都得加，还会动使用者的宏。注释里的
    同样写法不改。本机 clang-cl + xwin 把全部公开头文件（含 zlib、Botan 两类转换器）放在 `<windows.h>` 之后编译：改前
    117 个错误、落在 70 行，改后 0（x64、x86 相同）。CI 的 windows-msvc 加一步（矩阵字段 `windows_h`，仿 macOS 的
    `headers_alone`）：生成一个先 `#include <windows.h>`、再包含 `include/IOv2` 下全部非 `platform/` 头文件的翻译单元，
    用 cl.exe `-Zs` 编译，新头文件自动纳入；Git Bash 会把 `/` 开头的参数改写成路径，所以选项用 `-` 写。`<windows.h>`
    的其它宏（`small`、`ERROR`、`interface` 等）目前没有撞上，这一步也一并看着。v2.0.0 起就有，CHANGELOG 记一条。
65. **`%EY` 遇到调用方传入的 stamp 一律失败；每种迭代器都为包装多实例化一份解析代码**（「顺带看到」里 `timeio.h` 一条）：
    `do_get` 解析 `%EY` 要逐个试纪元格式，失败的得退回原处，于是把 `rp` 包进 `stamp_input_iterator` 再递归；`TIter`
    本身是 stamp 时判失败，靠 `if constexpr` 截断 `do_get<stamp<stamp<…>>>` 的无限实例化。经递归在运行期走不到这一支
    （纪元格式能回到 `%EY` 即成环，构造时 `validate_format_recursion` 就拒绝），只有调用方自己传 stamp 才走到，审查记作行为
    选择。直接复用传入的 stamp 不行：它的 `rollback()` 退回它被创建的位置，`%EY` 之前读过的会一并退掉；要复用得给三个特化
    加检查点接口，为一个内部类不划算。改法：双向迭代器在副本上试，失败就丢掉副本，递归仍是同一个 `do_get<TIter>`；单趟
    迭代器（`ichannel_iterator`、只满足 `steppable_back` 的）照旧包 stamp；单趟 stamp 传入时仍判失败（再包一层会无限实例化，
    副本共用一个位置，`rollback()` 会退过 `%EY` 的起点），补注释写明。判定用 `std::bidirectional_iterator`，与
    `facet_helper::step_back` 及 stamp 自己的特化划分一致；不能用 `std::forward_iterator`：`ichannel_iterator` 不声明迭代器
    标签，按 C++20 的规则 ITER_CONCEPT 取 random_access，它又有 `++`、`==` 与默认构造，gcc 15 与 clang 都判它满足
    `std::forward_iterator`，而它的副本共用一个通道。库里没有按 `std::forward_iterator` 分派的地方，IOv2 自身不受影响，
    外部的泛型代码（要求 `forward_range` 的 ranges 算法等）却会把它当多趟迭代器用；于是同一分支给 `ichannel_iterator`
    补上 `iterator_concept = std::input_iterator_tag`（stamp 的 ichannel 特化早已这样做），C++17 的 `iterator_category`
    本来就是 `input_iterator_tag`，不变；`IchannelIterator.ItSatisfiesInputIteratorForItsCharacterType` 三种实例各加
    `!std::forward_iterator` 断言，改动前的头文件上三条都失败。选纪元的一段改为几条路共用，原先写了两遍的读普通年份也
    合为一处。只含 `const char*` 与 `std::string` 迭代器两个 `get` 调用的测试单元里，`do_get` 的实例由 4 个减为 2 个；`-O2`
    目标代码 gcc 15 由 76260 减为 48495 字节（−36%），clang 由 62080 减为 37291（−40%）；编译时间 gcc 约 6.2→4.8 秒，
    clang 约 4.1→3.5 秒（各三次）。用例：`AnEraYearIsReadThroughABidirectionalStampPassedIn`（前缀 `ab` 之后的 `%EY`，
    第一个纪元格式读过 `TE` 才失败；解析完 stamp 仍能回滚到创建处）、`AnEraYearFailsThroughASinglePassStampPassedIn`
    （钉住单趟 stamp 抛 `stream_error`）；改动前的头文件上前者失败。两条原有用例的注释不再说所有迭代器都经包装。
    CHANGELOG 在「变更」记两条（`%EY` 与 `iterator_concept`）。
66. **MSVC STL 调试构建下，构造无序容器时代理分配失败即 `terminate()`**（「顺带看到」里 MSVC STL 一条；不是 IOv2 的问题）：
    已报 microsoft/STL#6597，记录在 `notes/upstream-bugs/msvc-stl-debug-unordered-proxy-terminate.md`。原先待定的是
    `lru_cache` 移动构造上方的注释（"MSVC STL 在默认构造里分配，失败时 val 不变"）要不要补一句"迭代器调试下这次分配失败
    会终止进程"。不补：用无序容器的不止 `lru_cache`，还有 `locale` 的 facet 表、`ori_facet_buf` 的 facet 缓存、`messages`
    的词典与 domain 目录表、`prefix_tree` 的节点，只在一处写既不全，也难维护。上游记录「IOv2 的处理」一节原先只列
    `prefix_tree` 与 `lru_cache`，改为库里所有的无序容器，并写明此事只记在那里。代码不改。
67. **Windows 把"语言_国家"名字解析成中性 locale，BCP-47 名随线程历史而变：无害，只补注释**（「顺带看到」里 Windows 中性
    名一条）：从未设过 locale 的线程 `_wsetlocale(LC_ALL, L"English_United States.1252")` 后，`___lc_locale_name_func()`
    报中性的 `en`，`German_Germany.1252`、`Japanese_Japan.932` 同样得 `de`、`ja`；线程先设过 `""`、且用户缺省展开成同一个
    名字时，命中 UCRT `_expandlocale` 的每线程缓存才报 `en-US`。原因是 UCRT 按 `EnumSystemLocalesEx` 的顺序取第一个英文
    语言名与英文国家名都对得上的 locale，中性的 `en` 排在 `en-US` 前，且报的国家也是 United States。Windows 后端把这三个
    名字存为 `ctype_bcp47`、`collate_bcp47`、`time_bcp47`，交给 `LCMapStringEx`、`CompareStringEx` 与 `GetLocaleInfoEx`，
    所以同一个 CRT 名字建出的 locale，名字会在 `en` 与 `en-US` 之间变。真机探针（windows-latest 与 windows-2022，`/MT`
    与 `/MD` 得到的名字逐个相同）：枚举所有特定 locale，拼成"英文语言名_英文国家名.ANSI 代码页"（分别为 606、575 个），
    在新线程里设置，有 262、250 个落到中性名；每个中性名与它所来自的特定 locale 比较 IOv2 实际做的调用：BMP 每个代码单元
    带 `LCMAP_LINGUISTIC_CASING` 的大小写映射、83137 个字符串（BMP 单字符、ASCII 二三字母组合与若干合成序列）的排序键与
    相邻两串的 `CompareStringEx`、timeio 读的 42 项 `GetLocaleInfoEx`，结果全部相同，中性名的调用也一次都没失败，
    `ResolveLocaleName` 换出的就是原来的特定 locale（下述 `Ewe-Togo` 除外）。道理是 UCRT 只在中性 locale 报的国家与所求
    相同时才选中它，即其默认地区就是所求的国家，而 NLS 给中性 locale 的正是其默认特定 locale 的数据。IOv2 存下的名字在
    所有 ASCII 名字上都与 CRT 报的相同（579、550 个）；`English_United States.1252` 在新线程得 `en`、先设过 `""` 的线程得
    `en-US`，CRT 与 IOv2 一致。结论：不改代码，Windows 后端在这三个成员前补注释。`ctype_name()` 报 CRT 的旧式名字，
    `clocale_readable_ctype_name` 在同一线程里重设后比较，都不受影响。审查记录 OK-5 里"真机是否同样"一项：同样。不报上游：
    没有违反任何文档。探针顺带看到 UCRT 自己的三处怪处，IOv2 照 CRT 行事、不改：英文语言名只有三个字母的
    （`Ewe_Ghana`、`Asu_Tanzania`、`Edo_Nigeria`、`Luo_Kenya`、`Rwa_Tanzania`）被拒，`Ewe_Togo.utf8` 却被接受、BCP-47 名报
    `Ewe-Togo`，NLS 把它当作自定义 locale，给的是英文星期名与 `MM/dd/yyyy` 之类的不变 locale 数据，CRT 自己的
    `strftime` 用的也是这份；国家名带 `.`、`,`、`&` 的（`St. Lucia`、`U.S. Virgin Islands` 等）被拒，只能用 BCP-47 名；
    `Invariant Language_Invariant Country.1252` 三个名字都报空串，IOv2 按 `"C"` 做大小写与排序、timeio 读不变 locale，
    没人这样用，不处理。条目里另记的 Wine 局限（Wine 11 的 `__std_tzdb_get_sys_info` 是未实现的桩，`/MD` 编的 iov2.dll
    在 Wine 下要 `-DIOV2_HAS_CHRONO_TZDB=0`）与 IOv2 无关，已有 Wine Bug 59226，不另报。

### 补上的用例

- 跨类型 channel 先部分匹配再放回（第二轮「未覆盖」的测试缺口，本轮实测路径无缺陷）：
  `PrefixTree.AChannelOfAnotherCharacterTypePutsBackWhatItWentPast`，12 组输入 × 两种形态（`ichannel_iterator` 与 stamp
  包装），查匹配值、剩余流的内容与顺序、返回迭代器的位置。少放回一个、反序放回、stamp 形态少退一步、去掉 ASCII 守卫四个
  突变都被抓到。
- 条目 18 的分配失败路径：`LruCacheAllocFailure.AFailedMoveConstructionLeavesTheSourceIntact`，在独立的可执行文件
  （`test/common/alloc_failure/`）里替换全局 `operator new`，依次让移动构造的每次分配失败，查源对象内容不变、能照常淘汰；
  最后断言"移动是否分配"与它的 noexcept 一致（MSVC STL 上分配，其余 0 次）。53a5076d 的头文件在第 2 次分配失败后访问违例
  （阳性对照）；`_ITERATOR_DEBUG_LEVEL != 0` 时跳过（见下面「其它」里 MSVC STL 的代理分配）。替换时要连同 nothrow、数组形式
  一起换（否则 ASan 自己的 nothrow 版配上我们的 `free`），并禁止内联（否则 valgrind 按名字换掉的 new 配上内联进来的 `free`，
  GCC -O2 也报 `-Wmismatched-new-delete`）。

### 确认无误

46. `prefix_tree`：跨字符类型 channel 先部分匹配再放回，值、返回迭代器、剩余流的内容与顺序都正确（见「补上的用例」）；
    bfc02f8d 的工作表析构在分配失败下不泄漏、不重复释放（libstdc++、libc++ 逐点注入，LSan 干净，三个突变为阳性对照；
    MSVC 迭代器调试构建例外，见条目 53）；MSVC STL 上移动构造会分配，抛出时两棵树都保持原样；条目 33 的修复对 10^6（Linux）、
    10^5（Windows `/Od`）字符的键有效。向量构造里重复的字符串会让 `add` 抛 "duplicate items"，不在 @throw 列表里（文档
    小缺口，库内没有调用）。（第四轮补记：073dbb46 把工作表换成单链表，拆树不再分配，"工作表析构在分配失败下"一项已无对象；
    10^6 一项在新代码上重测成立（条目 80），Windows `/Od` 10^5 一项未在新代码上重跑。@throw 的缺口第四轮已补上。）
47. `iochannel_defs.h`、`copyable_atomic.h`、`defs.h` 自 53a5076d 未改，条目 24、11、28、32 仍成立（重跑一致，有突变
    对照）。`defs.h:87`：libc++ 22.1.8、23.1.7 与 main 上 `_LIBCPP_HAS_EXPERIMENTAL_TZDB` 仍在、语义不变。
48. `stamp_input_iterator`：第三特化（9e1a5c87）的选择不二义，回滚记账在连续 rollback、净步数为负、`--` 中途抛出等边界下
    都对；`steppable_back` 不会误选（15 条选择断言，53a5076d 的头文件恰好 3 条失败）；5d788bea、aee7ea28 的修复有效；channel
    特化在底层 `*`、`++` 抛出时日志与通道一致。`stdin_root_cvt.h` 的 `std::distance` 遇到 C++17 类别为 input 的 C++20 双向
    迭代器只退化为 O(n)，结果正确；`facet_helper.h` 的 `std::next` 的迭代器固定为 `vector` 的。`%EY` 经 channel 读到一半
    设备抛错时已读字符丢失，与第一期 #117 的既定语义一致。第三特化移动后不把源的 `m_pos` 清零，被移走的对象没有承诺，
    记录不改。
49. `clocale_wrapper`（POSIX、macOS）：5f5d0d8e 加了名字成员后强异常保证仍成立（逐点注入加 `--wrap`，三个突变对照）；glibc
    上 `ctype_name()` 与旧 `name()` 在 890 个 locale × 5 种环境下逐项一致；macOS 的名字推导与 Apple Libc 的 `newlocale`
    逐行一致（216 种环境组合）；多线程读名字、拷贝 TSan 干净；macOS 的 `is_utf8()` 读到共享名字缓冲区也不会错（条目 41
    已据此改正）。glibc 上名字指针不为空（条目 7）有 glibc 2.42 源码佐证。
50. Windows 的 clocale/env 后端：共享库模式在编译期强制 `/MD`（`/MT` 触发 `#error`），`/MD` 下守卫跨模块生效；复合名
    判定对 26 个畸形名与裸 CRT 一致（值的长度例外，即条目 42；比 CRT 严的两例是末尾带 `;` 的复合名、含 `=` 的普通名，见条目 62）；
    `io_error` 之后线程的 locale 与模式恢复完整；`clocale_widen_name` 的长度与空名边界逐行核对正确；`env_backend.h` 未改，
    条目 6 仍成立。
51. `copyable_mutex`、`sing_temp`、fork 后端：`sing_temp` 的五个静态数据成员都是常量初始化，与跨 TU 的初始化顺序无关（两个
    突变对照）；`_Fork()`、裸 `clone` 不执行 atfork 回调，属契约外，`vfork`、`posix_spawn` 的子进程走不到加锁；
    `pin_image_of` 的映像遍历（本机编出的 macOS 分支 16 例，三个突变对照）与并发正确；`sing_temp` 单例在插件卸载后悬空在
    glibc 上不可触发（12 种组合）；条目 8 的 launder 一半逐个访问路径核对，不需要；M4 在三个平台上仍走不到；Windows 上
    `copyable_mutex_fork_watch` 是常量初始化。
52. `lru_cache`：条目 18 的修复在 MSVC STL 上成立（`/MT`、`/MTd` 逐点注入，53a5076d 的头文件为阳性对照），noexcept 条件
    与实际分配一致；04764124 之后 @note 逐字成立，只有 MSVC STL 上插入引发 rehash 时 hash 或 `==` 抛出例外（见条目 54）；有状态
    的 hash 随元素交换，被移走的对象可用。

### 未覆盖

**需真机**

- Windows 复合名里某类别的值 ≥131 字符时 UCRT 以无效参数终止进程、`_wsetlocale(…, nullptr)` 返回 NULL 时访问冲突、OOM 下
  `_wsetlocale(LC_ALL, 名字)` 部分成功：都只在 `/MT` 的静态 UCRT 上验证（注入靠顶替 libucrt.lib 的分配函数）；`/MD` 的
  ucrtbase.dll 无法这样顶替，真机可用 Application Verifier 的低资源模拟。三条都已处理（条目 42、45、61）：前两条修前修后
  都只在 Wine 上跑过，长值那一条不涉及分配，真机 `/MT`、`/MD` 各跑一次即可；第三条修前在两台真 Windows 的 `/MT` 上与
  Wine 逐行一致，修后只在 Wine 上跑过。条目 45 与条目 61 修后（经条目 72–75 改写）已在真机 `/MT`、`/MD` 上复跑，见第四轮
  「真机核实」；剩长值（条目 42）一条未上真机。
- `stamp_input_iterator` 第三特化的约束偏序在 cl.exe 前端上是否同样不二义。

**其它**

- UCRT 的复合名解析器对各类别的值是否还有第二种"单类别接受、复合解析器拒绝或终止"的形状：本轮只找到"值 ≥131 字符"一种，
  xwin 不带 UCRT 源码，需在有源码的环境逐一核对。
- `defs.h:87`：libc++ 22、23 与 main（2026-12-02）都没问题；LLVM 24 分支（预计 2027 年 7 月前后）出来时再查
  `_LIBCPP_HAS_EXPERIMENTAL_TZDB` 是否仍在。
- pthread 对象放在堆上的平台（FreeBSD libthr）上，`construct_at` 不先析构会泄漏旧对象，`recursive_mutex` 重建可因 ENOMEM
  抛出（第二轮 M4 的 UB 由此可达）；不在支持平台之列，若将来支持 BSD 再看。
- 第二轮「未覆盖」里 io/cvt 层的两项（其它设备与转换器的末尾误报、数值等提取遇 `eof_error` 时的稳健性）不在本轮范围，
  仍有效；其余各项本轮都有去向，已在第二轮「未覆盖」里删去或改写。
- 方法提示：Windows `/MT` 下要让 UCRT 内部的分配失败，可在探针里定义 `_malloc_base`/`_calloc_base`/`_realloc_base`，顶替
  libucrt.lib 中各自独立的同名成员；逐 k 扫描放在一个进程里（每个 k 一个新线程、`__try/__except` 接访问冲突），比逐进程快
  几倍。MSVC 调试构建（`/MTd`）在分配失败注入下会因 STL 自己的代理分配而终止，release 与调试要分开跑。Wine 11 的
  `msvcp140_atomic_wait.dll` 里 `__std_tzdb_*` 是未实现的桩，`/MD` 编的共享库要 `-DIOV2_HAS_CHRONO_TZDB=0` 才能在 Wine 下
  初始化；"语言_国家"名字的 BCP-47 名真机与 Wine 都可能是中性名、随线程先前设过的 locale 而变（条目 67），比较 `*_bcp47`
  的探针要在新线程里做。

---

## 第四轮（2026-12-05 至 12-06，基于 `6114b0df`）：`common/`

六名审查员分文件并行，方法同第三轮。确认问题 11 条、存疑 9 条，报告在仓库根目录 `issues.md`，已处理的移入本节后即从报告中
删去，全部处理完后报告随之删除。问题 1、11 见条目 68、69，问题 2 与存疑 E S-1 见条目 70，三者修在 PR #616；问题 3 见条目 71，修在 PR #617；问题 5–10 与存疑 C2 S-1 见条目 72–77，修在 PR #618。问题 4 与存疑 C1 S-1 见条目 78、79，修在 PR #619。确认无问题的 27 项见条目 80–85，「顺带看到」里两条不处理的上游行为见条目 90；「需真机」里结论为无问题的见本节「真机核实」；只改文档的几条见条目 86。存疑 B S-1、B S-2 见条目 87，修在 PR #621。存疑 A S-2 见条目 88，修在 PR #622。存疑 B S-3 回移 release/1.0，见条目 89，PR #623（release/1.0 的 CI 先由 PR #624 修好）。至此报告各项全部处理完，`issues.md` 已删除。

### 已修复

68. **`lru_cache` 的预留随 Capacity 无界：大容量时缓存永远是空的，`Capacity == SIZE_MAX` 时标准库内未定义行为**（问题 1）：
    条目 54 让 hash 或 `==` 可能抛出的缓存在哈希表为空时先 `reserve(Capacity)`，三种标准库都一次分配约 Capacity 个桶。分配
    不出（实测 2^40 起三库都失败）就抛，抛出时表仍为空，下一次插入再抛，缓存从此什么都存不进；`SIZE_MAX`（"不设上限"的常见
    写法）时三库的 `reserve` 把浮点 2^64 转成 `size_t`，越界即未定义行为（libstdc++ 碰巧得 2 个桶，libc++ 抛
    `bad_array_new_length`，MSVC 抛 `length_error`）。分配得出时也不对：libstdc++ 清零整个桶数组，容量 10^8 的缓存第一次插入
    就占约 800 MB。25726df7 未发布，v2.0.0 没有预留，所以这是相对已发布版本的回归。改为：只在 `Capacity <= 2^16`
    （`reserve_limit`，桶数组几百 KiB）时预留，更大的照旧按需增长；这类缓存在 MSVC 上仍可能遇到 rehash 中途抛出而清表，回滚
    （新的 `roll_back_insert()`）在撤掉新项后比较两边的项数，不等即说明表被清了，把链表也清空：缓存丢掉全部内容，但不留孤儿
    节点，不出现重复键，驱逐也不会删错活着的表项。别的抛出点（驱逐的 `erase`、`insert` 本身）抛出时表未变，撤掉新项后两边
    项数相等，不受影响。两个公开 @note 补一句例外：MSVC STL 上 Capacity 大于 65536、hash 或比较可能抛出时，表扩容中途抛出会
    清空整个缓存（缓存仍一致、可用）。报告的方案 1（夹到 `max_size()`、吞掉 `bad_alloc`）不采用：分配得出时的内存问题仍在。
    CHANGELOG 不记（条目 54 未发布，相对 v2.0.0 这类缓存在 MSVC 上由"留下孤儿节点"变为"清空"）。用例
    `LruCache.AVeryLargeCapacityWithAThrowingHashWorks`（容量 2^40 与 `SIZE_MAX`，放 100 个键都取得回；改前的头文件在
    libstdc++ 上失败）、`LruCacheFaultInjection.ALargeCacheStaysConsistentWhenARehashThrows`（容量 2^16 + 1 放 8 项，第 9 项
    的 hash 逐次抛出，查 1–8 要么全在要么全无，再放满 1 到容量个键一个不缺、再放一个即挤掉键 1）。xwin `/MT`（Wine）下
    改前的头文件第一条失败；第二条在改前的头文件上照样通过（那时容量 2^16 + 1 也预留），以"有上限、回滚不清链表"的突变为
    对照，hash 第 3–10 次抛出时失败，与条目 54 改前的症状相同；改后 `/MT`、g++、clang 都通过。报告「需真机」里的 E 2
    （在真 Windows 的提交上限下复核问题 1）随之不再需要，已删去。
69. **noexcept 判断不含 `==` 结果到 `bool` 的转换**（问题 11）：`std::equality_comparable` 只要求 `a == b` boolean-testable。
    `==` 本身 noexcept、返回类类型、其转换可能抛出时，条目 54 的条件判为不抛、不预留；MSVC STL 的 rehash 经 `std::equal_to`
    比较，转换在里面抛出即清表，条目 54 的症状重现。条件改为 `noexcept(static_cast<bool>(a == b))`，返回 `bool` 的 `==`
    结果不变。（第五轮更正：原写"与 MSVC 的 `_Nothrow_compare` 同口径"不对。`static_cast` 是直接初始化，explicit 的
    `operator bool` 也算；MSVC 的 `equal_to` 是 `return a == b;`，noexcept 条件为 `_Fake_copy_init<bool>`，即复制初始化，
    explicit 的不算。两者在"explicit 的不抛、隐式的会抛"的结果类型上分歧，见条目 94。）libstdc++、libc++ 的 rehash
    不调 `==`，不受影响。用例
    `LruCacheFaultInjection.AConversionThrowingInARehashLosesNoKey`（新键类型 `ConvThrowingKey`，其余同条目 54 的两条）。xwin
    `/MT`（Wine）下改前的头文件失败、改后通过；g++、clang 改前改后都通过。cl.exe 前端后在真机上复核，见本轮「真机核实」。
70. **MSVC STL：驱逐时 `==` 抛出即 `std::terminate`，回滚执行不到**（问题 2）：v2.0.0 起就有。MSVC STL 的
    `erase(const key_type&)` 声明 `noexcept(noexcept(_Erase(k)))`，`_Erase` 的条件 `_Noexcept_heterogeneous_erasure` 对唯一键
    容器只看 hash，唯一键分支却经 `_Find_last` 调比较器（14.44 `xhash:1104–1125`；上游 main 在 `e1ed3026` 上相同，`_Find_last`
    不带 noexcept）。hash 为 noexcept、`==` 可能抛出的键（如测试里的 `EqThrowingKey`）在缓存已满、驱逐时 `==` 抛出，异常离开
    noexcept 函数，进程终止；而 `try_put`/`put` 的 @note 把"比较"抛出列为受支持的情形，条目 19 也正为此把驱逐挪进回滚范围。
    libstdc++、libc++ 的 `erase(key)` 不带 noexcept，不受影响。改为驱逐先 `find` 再按迭代器 `erase`（抽成 `evict_lru()`，两处
    共用）：`find` 不是 noexcept，`==` 在里面抛出即进入回滚；按迭代器的 `erase` 不调 `==`，MSVC 在改动之前先算 hash（`:981`），
    hash 抛出时表也不变；被驱逐的键必在表中，`find` 不会返回 `end()`。问题 11 的键（`==` noexcept、转换到 `bool` 抛出）在驱逐里
    的转换抛出也随之回滚。CHANGELOG 记一条。用例 `LruCacheFaultInjection.AnEqualityThrowingWhileFullIsRolledBack`、
    `AConversionThrowingWhileFullIsRolledBack`：容量 2 放满，放第三个键时比较（或转换）逐次抛出，put、try_put 各一遍，查新键
    不留下、仍是容量 2 的缓存。xwin `/MT`（Wine）下"驱逐改回按键 erase"的突变两条都在第一次驱逐时终止进程（退出码 3），改后
    通过；g++、clang 改前改后都通过。上游：microsoft/STL 的 issue、PR 里没有现成报告（`_Noexcept_heterogeneous_erasure`、
    erase 加 noexcept/key_eq/terminate 等关键词，2026-12-07），已报 microsoft/STL#6601（真机 cl 19.52、19.44 上复现，见
    `upstream-bugs/msvc-stl-unique-erase-noexcept-key-eq.md`），报告的存疑 E S-1 随之了结。
71. **fork 进另一个 PID 命名空间时子进程号可能与父进程相同，条目 44 的补做被跳过**（问题 3）：条目 44 让比 IOv2 早登记的子进程
    回调加锁时先替 IOv2 的子进程回调做事，以"进程号与 prepare 回调记下的 `forker` 不同"认出这样的子进程。`getpid()` 报的是调用者
    所在 PID 命名空间里的号；父进程 `unshare(CLONE_NEWPID)`（或 `setns`）后 fork 的子进程落在新命名空间、从 1 号起分配，父进程的
    号不变，两者可以相等：1 号进程（容器的 init）`unshare` 后 fork 的第一个子进程必然如此，父进程在自己的命名空间里是 2 号、新
    命名空间里第二个进程也是 2 号时同样。这时子进程把自己当作 fork 中的父进程，条目 44 修好的两种情形重现：fork 时别的线程持有
    的锁让早登记的回调永久阻塞；早登记的回调持有的锁被 IOv2 的子进程回调判为过期，子进程里别的线程原地重建并拿到它，互斥失效。
    改为：Linux 上第一次 fork 的 prepare 回调映射一页私有匿名内存并加 `MADV_WIPEONFORK`（Linux 4.14 起，内核在子进程里把它清零），
    每次 prepare 回调写 1，IOv2 的子进程回调（或替它做事的 `catch_up`）写回 1；`forking` 不为零且标记为 0 即是还没补做的子进程。
    先以 `madvise(-1)` 确认 `madvise` 会拒绝不认识的参数，再信 `MADV_WIPEONFORK` 的成功（qemu 的用户态模拟接受任何 `madvise` 且什么
    都不做），做法同 BoringSSL。建不成（内核太老、非 Linux、映射失败，记下 `no_mark` 后不再尝试）就照旧比进程号；两个线程同时第一
    次 fork 时以 CAS 留下一页、交还另一页。这样可能出的错只有"子进程把自己当作父进程"，即退回改前的行为，不会让父进程把自己当作
    子进程、在父进程里加代数（那会让正被持有的锁失效，比原问题更糟）——这也是没采用 LibreSSL 式"1 号进程一律当作 fork 过"的原因。
    报告的另一方案（prepare 记 `/proc/self/ns/pid` 的 inode、进程号相等时再比）依赖 `/proc`，而这个问题恰出在容器与沙箱里，那里
    `/proc` 可能没有挂载或看不见子进程，未采用；OpenSSL 对同一情形只在 RAND(7) 里写明（2026-11），未改代码。加锁的快路径不变；
    父进程里 fork 进行期间的慢路径由一次 `getpid()` 换成一次内存读。类注释的承诺补上唯一的例外（Linux 4.14 以前、fork 进另一个
    PID 命名空间且子进程号恰与父进程相同）；CHANGELOG 不另记，改写条目 44 那条（c45185e7 未发布）。用例
    `CopyableMutex.AnEarlyChildHandlerTakesALockAnotherThreadHeldWhenTheChildHasItsParentsId`：先进新的用户与 PID 命名空间，在
    其 1 号进程里起持锁的线程、再进一层 PID 命名空间后 fork，子进程也是 1 号，查第 9 节的早登记回调拿得到锁（`unshare(CLONE_NEWPID)`
    之后内核不许再起线程，所以线程要先起）；造不出这样的环境就跳过（Ubuntu 24.04 的 AppArmor 默认不许非特权用户命名空间，CI 上
    多半跳过）。本机 g++、clang：改前的头文件与"标记页建不成"的突变都在子进程卡死、3 秒后被杀；改后通过。Windows（clang-cl + xwin）
    照常编译，fork 用例跳过。审查记录的 D 探针 `p2_pidns` 的 S2（`try_lock` 判过期）未单独做成用例：S1 卡死与 S2 失效出自同一个
    判据。

72. **Windows：`_wcreate_locale` 中途分配失败时只设上部分类别也返回，句柄的 `_locale_t` 缺类别、名字却全对**（问题 5）：
    `clocale_create` 末尾与 `clocale_duplicate`（拷贝构造、拷贝赋值）按保存的 `all_name` 再 `_wcreate_locale(LC_ALL, …)`。它与
    `_wsetlocale` 一样逐类别设置，某类别初始化分配失败即沿用 `"C"`、照样返回非空；名字、代码页、BCP-47 名取自线程，都对，
    `_locale_t` 却缺类别，ctype facet 便按 `"C"` 建分类表与大小写表，被 `ori_facet_buf` 按名字缓存后一直错下去。条目 61 只比较了
    名字字段，没看 `_locale_t`。采用报告的方案 A：`clocale_create` 在读回判据通过之后、`clocale_readable_ctype_name` 改动 LC_CTYPE
    之前取 `_get_current_locale()`（此刻各类别已设上、由读回的名字核实过；NULL 即 `bad_alloc`），不再重新解析；
    `clocale_duplicate` 改为在 per-thread 模式下切到该 locale（条目 73 的判据）、取 `_get_current_locale()`、恢复，切换不完整即
    返回空（拷贝构造抛 `io_error`）。句柄改由 `windows_clocale_ptr`（删除器连同 `_free_locale`）持有，之后抛出的路径不漏。代价：
    复制此前不碰调用线程，现在要临时切换，于是也可能遇到条目 74 的恢复不完整（抛 `bad_alloc`）；拷贝构造补了文档。方案 B（只比
    LC_CTYPE 的代码页）只挡住缺 CTYPE 的几点，未采用。构造函数文档里"名字设对而派生信息缺失"一句扩为"派生信息乃至某个类别的数据"，
    即下面剩下的几点。
73. **Windows：以复合名构造的 wrapper，`clocale_user` 只切换了部分类别也照常构造**（问题 6）：条目 61 的部分切换判据是"请求简单名、
    读回复合名"，`all_name` 本身是复合名时恒为假。判据改为逐字比较读回的名字与 `all_name`（`all_name` 是 CRT 自己读回的 LC_ALL
    名字，完整切换时读回同一字符串），抽成 `clocale_switch_to`，`clocale_use` 与 `clocale_duplicate` 共用；简单名的旧判据被它包含。
    文档原本就这样写，不必改。
74. **Windows：`clocale_create`、`clocale_native_name` 末尾的恢复不查，per-thread 线程被悄悄留在混合 locale**（问题 7）：
    `clocale_restore` 改为返回是否完整恢复（读回与 `old.name` 逐字相同；原为全局模式时恒为真，线程自己的 locale 随即不用）。
    `clocale_create`、`clocale_duplicate`、`clocale_native_name` 正常路径与 `clocale_use` 的失败路径恢复不完整时抛
    `std::bad_alloc`（已建的句柄由 `windows_clocale_ptr` 释放）；`catch` 里的恢复与 `~clocale_user` 照旧忽略结果。构造函数补
    Windows 注记，`clocale_user` 构造函数补 `@throws std::bad_alloc`。线程仍停在混合 locale 上——恢复本身失败了，库能做的只是告诉
    调用方。
    同一函数里一并了结存疑 C2 S-1：`clocale_native_name` 此前只看 `setlocale(LC_ALL, "")` 非空，部分成功时读到的 LC_CTYPE 可能还是
    调用线程原来的（注入下 6 点把 `Japanese_Japan.932` 当作用户缺省）。`""` 给每个类别同一个名字，读回复合名只能是中途分配失败，
    改为抛 `std::bad_alloc`。报告的结论是当作拒绝、返回 `"C"`，未照做：注入下这样读回复合名的有 123 点，其中失败的多是别的类别、
    LC_CTYPE 本来是对的，返回 `"C"` 会把这些点的初始 locale 悄悄降级，与条目 75、76 的约定（内存不足外抛、不悄悄改值）相反。
    改后返回 `"C"` 的只剩 `setlocale` 本身返回 NULL 的 2 点（分不清拒绝与内存不足，按条目 61 当作拒绝）。
75. **Windows：`clocale_create` 设置成功后的 LC_ALL 查询返回 NULL 被当作拒绝**（问题 8）：设置（或复合名检查）已经成功，紧接着的
    查询返回 NULL 只可能是分配失败；改为抛 `std::bad_alloc`，与条目 45 改过的另两处查询一致。顺带 `clocale_readable_ctype_name`
    的查询（条目 77 改成宽字符的）返回 NULL 也抛 `bad_alloc`，此前得空名字。
76. **Windows：wmain 程序第一次窄字符读环境时 UCRT 建表失败，`get_env` 把已设置的变量读成"未设置"**（问题 9）：按报告的方案，
    调用前记下窄字符环境表是否尚未建（`*__p__environ() == nullptr`）；`getenv_s` 报未设置且调用前没有窄表时，窄表仍为空而宽表在即
    抛 `std::bad_alloc`，窄表已建（中途失败后另一次访问建成）就再问一次。函数注释与 `platform/env_backend.h` 的约定补上
    `bad_alloc`。调用方 `resolve_locale` 只接 `io_error`，`bad_alloc` 按库的约定外抛。只在 Wine 下复现：真 Windows（Server
    2022/2025，`/MT`、`/MD`）上改前改后结果相同，`/MD` 下 wmain 入口时 ucrtbase.dll 已建好窄表，`/MT` 下首次窄读的 205 次分配
    逐点失败都没有读成"未设置"的（Wine 上同一份静态 UCRT 共 431 次分配，建表路径随系统而异，原因未查）。修复无害，真机上走不到
    新加的分支。
77. **Windows：LC_CTYPE 为 EBCDIC 代码页的 locale，`ctype_name()` 报出 EBCDIC 字节、交不回本类**（问题 10）：UCRT 的窄
    `setlocale` 用线程 LC_CTYPE 的代码页转换名字，而 `clocale_readable_ctype_name` 运行时线程正处于被命名的 locale。改为查询用
    `_wsetlocale(LC_CTYPE, nullptr)`，宽名字全为 ASCII 时逐字节窄化作 `reported`（否则才取 CRT 的窄名字作最后的退路）；候选逐字节
    加宽后交给 `_wsetlocale(LC_CTYPE, …)` 试读回，与 `clocale_widen_name` 对 ASCII 名字的处理一致，ASCII 兼容代码页上结果不变。
    用例 `ClocaleWrapperWindows.AnEbcdicCodePageIsNamedInAscii`（`English_United States.037`、`German_Germany.500` 与 LC_CTYPE 为
    037 的复合名，各在 `"C"` 与 1252 线程里构造，名字纯 ASCII、以 `.37`/`.500` 结尾、交回得同名）：xwin `/MT`（Wine）下改前的
    头文件失败、改后通过。

    条目 72–76 只在 CRT 内部分配失败时出现，库内没有能注入它的用例；以本机的注入探针核对（`/MT` 静态链接，以自己的
    `_malloc_base`/`_calloc_base`/`_realloc_base` 顶替 libucrt.lib 里各自独立的目标文件，只在被测线程、被测调用期间让第 n 次分配
    失败，n 逐个试到不再失败为止；Wine 下运行，探针未纳入仓库）。以 `German_Germany.1252` 为例、`_locale_t` 按行为查四个类别
    （CTYPE：代码页与 `_isalpha_l(é)`；NUMERIC：`_strtod_l("1,5")`；TIME：`_wcsftime_l("%A")`；COLLATE：`_wcscoll_l(ä, b)`）：
    改前 create 288 点、copy 135 点中各 108 点构造成功而 `_locale_t` 缺类别（TIME 89、NUMERIC 10、CTYPE 7、COLLATE 2），改后各剩
    4 点（四类各 1，线程自己的 locale 数据在名字正确时就缺项，即条目 61 记的那一类）；create 的分配次数 288 → 157。线程在 per-thread
    模式、处于 `Japanese_Japan.932` 时：以复合名构造的守卫 121 点"切换成功"而读回有类别未切换，改后 0 点（都抛 `io_error`）；create
    与 `clocale_native_name` 各 123 点构造成功而线程之后停在混合 locale，改后这 123 点都抛 `bad_alloc`；copy 改前不碰线程，改后同样
    有 123 点抛 `bad_alloc` 而线程停在混合 locale（条目 72 的代价）。全局模式下恢复无从出错。环境探针（wmain，每点一个进程，变量
    已设置）：前 400 点里改前 256 点读成空，改后 144 点 `bad_alloc`、113 点读到正确值，0 点读错；另 143 点两版都是 UCRT 自己
    `abort()`，IOv2 管不了；未设置的变量改后仍读成空。真 Windows 上的分配次数会不同，结论以同一判据为准。
78. **macOS：`LC_ALL_MASK` 因任何原因失败都退成"只有 LC_CTYPE"，完整 locale 被悄悄降级**（问题 4）：e4132d13（未发布）为接纳
    `"UTF-8"` 这种只含 LC_CTYPE 的 locale，在 `newlocale(LC_ALL_MASK)` 失败后以 `LC_CTYPE_MASK` 再试，不看失败原因。Apple 的
    `newlocale` 逐类别加载，任一类别失败即整体返回 NULL，而 LC_CTYPE 可能在缓存里、不开文件不分配，于是内存或文件描述符不足时，
    完整的 locale 得到"LC_CTYPE 对、其余五类是 C"的结果（数值 facet 读写 `.`），不抛异常，还会被 facet 缓存留住。真机核对（GitHub
    `macos-latest`，macOS 26.7.2 arm64，探针分支 `probe/macos-newlocale`，run 47925286137、47933530747；分支用完即删，运行记录保留）：malloc 逐点
    失败（`fr_FR.UTF-8` 共 12 次分配）11 点 `newlocale` 返回时 errno 仍为 ENOMEM、IOv2 都构造成只有 LC_CTYPE（第 4 点进程在
    Apple 的 `newlocale` 里崩溃，与 IOv2 无关）；fd 用尽时 errno 为 EMFILE，LC_CTYPE 先在缓存时 IOv2 降级、不在缓存时返回空；自装
    locale（`PATH_LOCALE` 下由 fr_FR 的文件拼成）缺 LC_NUMERIC 报 ENOENT，LC_TIME 不可读（chmod 000）**也报 ENOENT**（单独加载
    LC_TIME 亦然），两者都降级；类别文件损坏或为空时 `newlocale` 照样成功。系统 293 项里被 `LC_ALL_MASK` 拒绝的 7 项都是 ENOENT：
    只有 `UTF-8` 真的只含 LC_CTYPE，5 个 `la_LN.*` 另有 COLLATE、TIME，`sr_RS.ISO8859-2` 只缺 MESSAGES。采用报告的方案 A：第一次
    `newlocale` 失败且 errno 为 ENOENT 才回退，其余返回空（抛 `io_error`）。方案 B（回退后逐类试，有一类成功即拒绝）未采用：它会
    让上面 6 个系统 locale 由"只有 LC_CTYPE"变为抛异常，超出这个 bug。方案 A 留下的降级（缺文件或读不了文件的残缺 locale，包括那
    6 个系统 locale）写进 `clocale_wrapper` 构造函数的 macOS `@note` 与后端文件注释；CHANGELOG 改写 e4132d13 那条。用例
    `ClocaleWrapperMacos.RunningOutOfDescriptorsIsNotALocaleWithLcCtypeAlone`（先以 `de_DE.UTF-8` 占满各类缓存、再把
    `fr_FR.UTF-8` 的 LC_CTYPE 载入缓存，软上限降到 128 并开满 fd，构造须抛 `io_error`；裸 `newlocale` 不是 EMFILE 即跳过）与
    `ALocaleMissingACategoryGivesLcCtypeAlone`（`la_LN.ISO8859-1`、`sr_RS.ISO8859-2` 仍只设 LC_CTYPE）。
79. **macOS：`PATH_LOCALE` ≥ 980 字节时连 `"C"` 也建不出**（存疑 C1 S-1）：Apple 的 `newlocale` 对非空名字先找 locale 目录，路径过长
    即 ENAMETOOLONG，`"C"`、`"POSIX"` 也不例外，IOv2 一个浮点数都读写不了（`facet/numeric.h` 每次建 `clocale_wrapper("C")`）。真机
    核对（同上两次运行）：979 字节一切正常，980 字节起两者都失败（errno 63），`newlocale(LC_ALL_MASK, nullptr, nullptr)` 在任何长度
    下都成功，得到的就是 C locale（US-ASCII，小数点 `.`）。改为这两个名字以空指针交给 `newlocale`，回退里建 base 也一样；名字由
    wrapper 自己保存，不受影响。只改 macOS 分支：glibc 不接受空名字。CHANGELOG 记一条（v2.0.0 就有）。用例
    `ClocaleWrapperMacos.CAndPosixBuildUnderALongPathLocale`：找目录的结果按进程缓存，所以以 `posix_spawn` 重新运行测试程序本身、
    带 1023 字节的 `PATH_LOCALE`，只跑 `…Child` 一条，子进程以退出码 42 报全部通过。

    条目 78、79 的用例只在 macOS 上运行；以探针分支在 `macos-latest` 上用 Homebrew 的 googletest 把同一个测试文件对改前与改后的
    头文件各编一份作对照（run 47935523115，运行记录保留）：改前的头文件上 `RunningOutOfDescriptorsIsNotALocaleWithLcCtypeAlone`（构造成功、小数点
    `.`）与 `CAndPosixBuildUnderALongPathLocale`（子进程退出码 1，`"C"`、`"POSIX"` 抛 `io_error`）失败，其余 macOS 用例通过；改后
    全部通过（描述符一条实跑、未跳过）。Apple clang 21 下 `-std=c++23` 编译通过。Linux 上 g++、clang 的 `test_common` 通过，新用例跳过。
87. **`stamp_input_iterator` 的双向特化只按 C++17 类别定标签：包装按值返回的视图迭代器得到的不是双向迭代器；被包装的随机访问
    迭代器没有 `<=>` 时比较即硬错误**（存疑 B S-1、B S-2）：关联类型取自 `iterator_traits`，又不声明 `iterator_concept`，C++20 的
    概念便按 `iterator_category` 判定。`std::views::transform` 按值返回时类别是 input，于是 `stamp<transform 迭代器>` 不满足
    `std::bidirectional_iterator`：调用方传给 `timeio::get` 时 `%EY` 走"单趟 stamp"分支一律失败，`step_back` 判无法退回。
    `<=>` 是 `auto` 返回、只约束 `random_access_iterator`，被包装者只有四个关系运算符（C++17 写法）时，任何问到大小关系的地方
    （`totally_ordered`、`prefix_tree` 的 `assert(b <= e)`）都实例化函数体去推导返回类型，硬错误，`timeio::get` 编不过。库内只在
    `!std::bidirectional_iterator` 时包装，双向特化只有调用方能到达；CHANGELOG [Unreleased] 6e1de732 那条却承诺调用方传入的双向
    stamp 能解析 `%EY`，按报告的建议改代码使之成立。改为：`value_type`、`difference_type`、`reference` 取 `std::iter_*_t`，
    `iterator_concept` 按被包装者满足的概念给随机访问或双向；`pointer`、`iterator_category` 仍直接取自 `iterator_traits`。
    报告的 mut3 让后两者只在被包装者有 C++17 类别时给出（需一个基类），未采用：迭代器不声明类别时 `iterator_traits` 按 C++17
    输入迭代器的要求替它推出一个，C++20 双向迭代器几乎都满足，探针里 `iota<__int128>`（差值为整数类类型）也有类别、改前的
    头文件照样能包装，基类防的情形碰不到。`<=>` 加 `three_way_comparable` 约束，不满足时转发 `<`、`>`、`<=`、`>=` 四个，同
    `std::reverse_iterator`；只留一个 `<=>`、函数体内以 `<` 合成的写法未采用（`<=` 等会改由 `<` 推出，而不调被包装者自己的）。
    CHANGELOG 修复一节记一条；6e1de732 那条补"按 `std::bidirectional_iterator` 判定"，并补上 S-3 的顺带修复（只有四个关系运算符的
    随机访问迭代器、整数类差值的迭代器此前含日期的解析编译不过）。`timeio.h:3731–3734` 的注释（"只有调用方传入的单趟 stamp 走到
    这里"）随之成立，不改。用例 `StampInputIterator.AViewIteratorReturningByValueStaysBidirectionalWrapped`（string、list 上的
    transform 包装后分别是随机访问、双向，类别仍为 input，副本各自前进）、`ARandomAccessIteratorWithoutThreeWayComparisonIsOrdered`、
    `TimeioChar.AnEraYearIsReadThroughAStampOverAViewIterator`、`ADateIsReadThroughAStampOverARandomAccessIteratorWithoutThreeWayComparison`。
    g++ 15、clang 21（libstdc++）改后通过；改前的头文件上 stamp 的两条与 timeio 的 legacy 一条编译失败（`<=>` 硬错误、没有
    `iterator_concept`），timeio 的视图迭代器一条运行时 `%EY` 抛异常。release/1.0 的回移（S-3）见条目 89。

88. **自移动赋值清空对象：默认生成的移动赋值经标准库容器自移动，`prefix_tree` 在 libc++ 上整棵树被清空并以大小 0 归还桶数组，
    其余 11 个类型在 libstdc++ 上丢掉状态**（存疑 A S-2）：报告只看了 `prefix_tree`，结论是"IOv2 不改"（标准只要求自移动后有效但
    未指定，单给它加判断是孤例）。改为全库统一承诺"自移动不改变对象"：清空合规，但不是用户想要的，用户不该靠"别自移动"来避开。
    盘点办法：clang 的 AST（`-ast-dump=json`，过滤 `IOv2`）列出全部移动赋值为默认或隐式、且成员里有标准库容器的类型，再按可移动
    赋值、可访问筛选。分三类：自己持有私有状态的类全部承诺，共 12 个要改——`prefix_tree::node`、ichannel 上的
    `stamp_input_iterator`、`vigenere_cvt` 及其 creator、`code_cvt_creator<char, …>`、`code_cvt_stdio_creator`、`ios_base`（`ios_state`
    与各流随之）、`base_channel`（三种通道随之）、`numeric`、`monetary`、`timeio`、`date_parse_helper<…, true>`（`time_parse_context`
    的纪年表）；只有公开成员的结构体（`era_entry`、`text_domain`、`zone_ref`、`code_cvt_access`、`code_cvt_switch`、`split_info`、
    `out_atoms`/`in_atoms`、`setfill_t`）照 `std::pair` 处理，README 写明例外；`detail` 内的类型不承诺。已手写移动赋值的 21 个都已
    先判断自赋值；`locale` 手写且已判断，`ori_facet_buf` 不可赋值，`collate`、`messages`、`runtime_cvt` 只有智能指针，`*_conf`
    与 `ctype` 不可移动赋值，均不改。改法：移动赋值改为手写，`this != &val` 时逐个成员移动，`noexcept` 按成员的
    `is_nothrow_move_assignable` 给；声明移动赋值会抑制隐式的拷贝与移动构造，故其余三个一并 `= default`。`date_parse_helper` 有 25
    个成员，改为先取出纪年表、以拷贝赋值抄其余成员（空表的拷贝不分配）、再放回，不必列成员；`timeio` 的 22 个成员逐个列出，注释
    要求新增成员同步。libc++ 的问题另报 [llvm/llvm-project#250386](https://github.com/llvm/llvm-project/issues/250386)
    （`notes/upstream-bugs/llvm-libcxx-hash-table-self-move-deallocate.md`，GitHub Actions 的 ubuntu、macOS 两种 libc++ 上复现）。
    README 加"自移动赋值"一节，CHANGELOG 修复一节记一条。用例 11 条，各经引用自移动后检查状态（避开 `-Wself-move`）：
    `PrefixTree.ASelfMoveKeepsTheTree`、`StampInputIterator.ASelfMoveKeepsTheIchannelRecord`、`VigenereCvt.ASelfMoveKeepsTheKey`、
    `ASelfMoveKeepsTheCreatorsKey`、`CodeCvtMemChar32.ASelfMoveKeepsTheCreatorsEncoding`、`CodeCvtStdio.ASelfMoveKeepsTheCreatorsEncoding`、
    `Channel.ASelfMoveKeepsWhatWasPutBack`、`IosBaseStorage.ASelfMoveKeepsThePwordsAndTheCallbacks`、`NumericChar.ASelfMoveKeepsThePunctuation`、
    `MonetaryChar.ASelfMoveKeepsTheLocalesData`、`TimeioChar.ASelfMoveKeepsTheFacetsTablesAndTheContextsEras`。两条 creator 用例用
    `de_DE.UTF-8`：名字清空后按环境 locale 构造，开发机环境若是 `zh_CN.UTF-8`，改前也碰巧通过。g++ 16 全量构建、clang 21（libstdc++）
    受影响的目标改后通过；改前的头文件上 11 条全部失败。

89. **已发布的 1.0.x 里，C++17 式随机访问迭代器与差值为整数类类型的迭代器交给 `timeio::get` 做含日期的解析即编译失败**（存疑 B S-3，
    回移）：release/1.0 的 `timeio::get` 对每个非 stamp 迭代器都包装成 `stamp_input_iterator` 再递归，双向特化的 `<=>` 是 `auto` 返回、
    只约束 `random_access_iterator`，被包装者只有四个关系运算符时硬错误（`stamp_input_iterator.h:160`）；`rollback()` 用只接受整型
    距离的 `std::advance`，差值为整数类类型时 `do_get` 无匹配（`timeio.h:3620`）。main 由 6e1de732 绕开包装、条目 87 修好包装本身。
    回移取条目 87 的三处：`value_type`、`difference_type`、`reference` 取 `std::iter_*_t` 并按 C++20 概念给 `iterator_concept`；`<=>`
    加 `three_way_comparable` 约束，不满足时转发四个关系运算符；`rollback()` 改 `std::ranges::advance`。报告设想的条件基类不需要：
    用 main 的写法重跑 `INTCLASS`（libstdc++ 上 `views::iota(__int128…) | views::transform(…)`，差值为整数类类型）即通过。main 上
    `default_sentinel_t` 构造改 `explicit` 与哨兵 `==` 未取：前者在补丁版本里会让现有代码编不过。release/1.0 的 CHANGELOG 修复一节
    记一条。用例 `StampInputIterator.AViewIteratorReturningByValueStaysBidirectionalWrapped`、
    `ARandomAccessIteratorWithoutThreeWayComparisonIsOrdered`、`TimeioChar.AnEraYearIsReadThroughARandomAccessIteratorWithoutThreeWayComparison`、
    `AnEraYearIsReadThroughAnIteratorWithAnIntegerClassDifference`（后者限有 `__int128` 的平台；release/1.0 只支持 glibc）。
    release/1.0 的 CMake 要 Botan 2，本机只有 Botan 3，两个测试文件直接对 gtest 编（`-Wall -Werror -Wshadow`）：g++ 16、clang 21
    改后通过，改前编译失败于上述两处；clang 的 `-Wunneeded-internal-declaration` 同条目 87，在用例里用上 `legacy_ra_iter` 的运算符。
    全套测试：`ci.yml` 不由指向 release/1.0 的 PR 触发，在回移分支上手动 dispatch。第一次（run 48193368507）全部在配置阶段失败：
    CI 镜像的 `:latest` 随 main 的 Dockerfile，0d8ae88d 起已无 Botan 2，release/1.0 自那以后任何提交的 CI 都会如此，只是一直没有
    新提交。PR #624 把 release/1.0 `ci.yml` 的五处镜像固定为它上次通过时（run 40979467392，2026-10-30）的 digest
    `sha256:dbff54aa…7837`，并让 `build-ci-image.yml` 只在 main 上登录、推送，免得在 release/1.0 上触发时以 Botan 2 的镜像覆盖
    `:latest`；旧镜像若被删，改为另建 `:release-1.0` 标签。rebase 到 #624 之后重跑（run 48215536789）六项全部通过。合入为
    release/1.0 的 2b41a9fc，随下一个 1.0.x 发布。

### 确认无误

80. `prefix_tree.h`、`iochannel_defs.h`（报告 A-OK-1–6）：channel 版 `max_match` 部分放回中途失败时 `saw_eof` 与通道一致
    （`prefix_tree.h:474–482` 逐个 `putbackc`，压回成功即清 `saw_eof`，失败时至少一次压回已成功；条目 58 的"第一次压回成功、第二次
    抛出时报告位仍为真"在这里走不到：有字符要放回必先 `++b`，`++b` 清掉了缓存字符）；读到输入末尾后仍能放回（`b != e` 到末尾只置
    `saw_eof`、不解绑迭代器，只有 `operator*` 取不到字符时解绑，那属"读的途中抛出"，不放回）。073dbb46 的单链表拆树：析构深度恒为
    2，`next_pending` 只在 `~node` 里写；默认移动、自交换、被移走后再用在两种值类型 × 五种形状下 ASan/UBSan/LSan 0 报告（漏排子树、
    不 `release` 两个突变分别被 LSan、ASan 抓到）；条目 46 的 10^6 字符键在新代码上重新成立（64 KB 栈的线程里链、梳形、扫帚形与
    对 10^6 链移动赋值，拆树 0 次分配，删掉 `~node` 的突变即栈溢出）。libc++ 上的自移动见报告存疑 A S-2。3ba27bae（`prefix_tree.h:199`
    给 `max` 加括号）语义未变：限定名的括号只挡函数式宏，`windows.h` 在前时旧头文件报宏参数错、新头文件通过，上界在 `bool`、
    `signed char`、`unsigned char`、`short` 上与"下标最大为 `max()`"一致。`iochannel_defs.h` 五个前向声明与定义处逐字一致（条目 24
    仍成立）：g++、clang、clang-cl 单独包含与先声明后定义都通过，对调 requires 两项的突变三种编译器都报"重声明不一致"。
81. `stamp_input_iterator.h`、`metafunctions.h`（报告 B OK-1–6）：`stamp<ichannel_iterator>` 的 `rollback()`、`--`、`++` 在压回或
    记录途中抛 `bad_alloc` 时 2fdd6cb3 的注释成立，剩余输入恰为原输入的一段后缀（注释里"不连续"的用词不准，见报告存疑 A S-1），
    再 `rollback()` 一次可续做，"先 `pop_front` 再 `putbackc`"的突变 13 处 BAD。2e0691e0（`ichannel_iterator` 加 `iterator_concept`）
    不改变任何判定：10 种类型新旧头文件对比，只有 `ichannel_iterator` 的 forward 由 1 变 0，特化选择与 `%EY` 分派逐项相同。6e1de732
    在双向迭代器副本上试纪元格式：双向特化的拷贝连记账一起拷、失败的副本丢弃即可，三种容器 × 8 种输入在 `_GLIBCXX_DEBUG` 与 libc++
    调试模式下 `bad=0`（"拷贝时 `m_pos` 置 0"的突变 18 处 BAD）；副本路径与包装路径对七种迭代器形态逐例一致（400 张随机纪元表 × 60
    个输入的差分模糊 0 差异，两个突变对照）；去掉 `if constexpr` 截断后运行期递归只靠 `validate_format_recursion` 也有界，嵌套展开时
    各形态仍一致。ichannel 特化的 `stamp_input_iterator(std::default_sentinel_t)`（:433）不是 `explicit`，库内没用到这个隐式转换，无害。
82. `clocale_wrapper.h` 与 POSIX/macOS 后端（报告 C1 OK-1–3）：e4132d13 回退的各条失败路径无泄漏、无重复释放，`base` 确为 C
    （Apple `newlocale` 非 `LC_ALL_MASK` 时复制并 retain `base`、不接管它）；模拟下 5 个名字 × 3 种缓存状态 × 6 种注入加区间注入，
    计数归零、线程 locale 不变，`bad=0`，漏释放、先释放后用、二次释放、空 base 四个突变各被抓到。属模拟；回退的条件后来由条目 78
    收窄为 ENOENT，路径本身未变。3b1f2735 的 macOS `is_utf8()` 调用前后线程 locale 不变、计数平衡：两次 `uselocale` 之间只有不分配的
    `mbrtowc`，删去恢复的突变即报。`uselocale(loc)` 失败返回 0 时恢复变成查询：走不到（Apple 只在魔数不对时返回 NULL，glibc 对有效
    对象无失败路径），走到也无害。
83. Windows 的 clocale/env 后端（报告 C2 OK-1–4）：2c6ae4eb 的复合名结构判定与条目 62 逐条相符（按文档独立写参照模型，2511 个系统
    枚举名字加 20 万个随机名字 0 差异，两个突变对照分别报出 300、450 条差异）。条目 50 的空名字边界：`clocale_widen_name("")` 走
    ASCII 分支得空宽串，取用户缺省，构造后线程不变。条目 45、61 写进文档的名字类残余：注入扫描在名字字段上与条目 61 记的"剩 3 次"
    "复合名 14 次"逐一吻合，条目 45 的两处查询全部抛 `bad_alloc`（`_locale_t` 一侧的缺口另见条目 72）。Wine 下 UTF-8 矩阵的 33 处
    BCP-47 差异就是条目 67（`en` 与 `en-US`，真机证实无害）。
84. `copyable_mutex.h`、fork 后端、`sing_temp.h`（报告 D OK-1–3）：glibc 上 fork 失败时 parent 回调照常执行、`forking` 归零（glibc 2.42
    `__libc_fork` 在 `_Fork()` 失败后无条件跑 parent 回调，逐字核对）；Apple 上 fork 失败同样照常执行 parent 回调，回调顺序、并发与
    子进程进程号与条目 44 的假设相符（Libc `sys/fork.c:71–81` 等源码逐字核对）；多线程并发 fork 时 `forking` 的增减、子进程里的复位
    都正确，各线程写入同一进程号，`forker` 与写入次序无关，实测最大并发下通过。
85. `lru_cache.h`、`defs.h`、`copyable_atomic.h`（报告 E-OK-1–5）：条目 54 的论证在三种标准库上逐路径跑通（随机操作序列，含被移走后
    再插、移动赋值到非空缓存、交换、自移动、容量 1，配 hash、`==`、分配失败注入，每步核对链表与哈希表一致，约 296 万次抛出 0 失败；
    25726df7^ 的头文件在 MSVC 上为阳性对照，大量丢键）。`reserve` 本身抛 `bad_alloc` 时缓存不变（新建、移动构造的源、移动赋值的源，
    三库 `bad=0`）；"哈希表为空"这个触发条件不漏"非空但桶不够"的状态：表只在插入处变非空、且同一次调用之前已判空预留，桶只随元素
    整体转移（预留后来由条目 68 限于 Capacity ≤ 2^16，这一论证对仍预留的缓存不变）。`reserve` 的额外分配与 noexcept 条件在三库上一致，
    hash 一侧与 MSVC `_Nothrow_hash` 等价（`std::hash` 按 Cpp17Hash 返回 `size_t`；`==` 一侧后由条目 69 补上到 `bool` 的转换）。
    `defs.h`、`copyable_atomic.h` 自 53a5076d 未改：库内 `copyable_atomic` 实例全部 nothrow，`IOV2_HAS_CHRONO_TZDB` 在三库上与 libc++
    实验库开关一致，条目 47 仍成立。

90. 上游行为，看到但不处理（报告「顺带看到」）：macOS 的 `vfork()` 实际是一次完整的 fork，却不执行 atfork 回调（Libc `fork.c:108–116`）。
    POSIX 规定 vfork 的子进程只能 `_exit` 或 `exec`，走不到 IOv2 的加锁，条目 51 在契约内仍成立，不报。Apple Libc
    `setrunelocale.c:113` 的 `fdopen(__open_path_locale(name), "r")` 在 `fdopen` 分配失败时漏掉已打开的 fd，内存紧张时会把进程推向
    问题 4 的 EMFILE 情形；上游问题，IOv2 无从规避，也未上报。

### 真机核实（2026-12-08，探针分支 `probe/r4-realmachine`）

库取 `d570dd92`。macOS 为 `macos-latest`（macOS 26.7.2 arm64），Windows 为 `windows-latest`（Server 2025，VS 18 / MSVC 14.52）与
`windows-2022`（MSVC 14.44），各 `/MT`、`/MD`；run 47963945208、47964231826、47965027443（分支用完已删，运行记录保留）。原
`.review/tmp/r4/` 下的探针已不在本机，按报告与条目的描述重写；Windows 的注入、环境、fuzz 探针先在本机 xwin `/MT` + Wine 下试跑，
与条目 72–76 记的数字逐项吻合。第三轮「未覆盖·需真机」里 macOS 的条目 44、`sing_temp` 插件卸载、UTF-8 矩阵、`INT_MAX` 名字四项
由下面各条了结，已从那里删去。

- **条目 44（macOS）成立，fork 失败与并发 fork 无问题**（报告需真机 2）：早登记的子进程回调放在程序所依赖的 `libearly.dylib` 的
  初始化函数里登记（dyld 先初始化依赖，于是早于 header-only 程序里 IOv2 的登记；探针以"回调执行时代数仍是父进程的"确认它先于
  IOv2 的执行）。main 上早登记回调加一把空闲的锁、加 fork 时别的线程持有的锁、孙进程里越过 fork 时正被持有的 `refresh` 三项全部
  通过，`c45185e7^` 的头文件后两项子进程卡死，对照生效。4 个线程反复加锁、2 个线程各 fork 200 次、早登记回调在每个子进程里加锁，
  400 个子进程全部通过，父进程 `forking` 归零、代数始终为 0。fork 失败（`RLIMIT_NPROC` 软上限降到 1，`fork` 返回 EAGAIN）：parent
  回调照常执行、`forking` 归零、代数不变，与条目 84 的读码一致。（macOS 不许非 root 进程把 `RLIMIT_NPROC` 软上限调回去，此后
  "再 fork 一次"必然失败，是探针所致。）atfork 登记表满的实测见报告存疑 D S-1。
- **`sing_temp` 单例在 macOS 上插件卸载后不悬空**（报告需真机 3，条目 51 的 macOS 一半）：程序是否持有 init × 插件是否以
  `-fvisibility-inlines-hidden` 构建 × 单例有无退出钩子 × 插件 A、B 各自 `RTLD_LOCAL`/`RTLD_GLOBAL`，32 种组合；先开 A 再开 B，
  `dlclose(A)` 后经 B 使用单例（虚函数加堆上成员），全部正常。程序持有 init 时存储总在程序里；否则 A 以 `RTLD_GLOBAL` 打开时 B 绑定
  到 A 的存储，`dlclose(A)` 后 A 仍在内存（`RTLD_NOLOAD` 仍能打开，dyld 记下的动态引用钉住了 A）；A 以 `RTLD_LOCAL` 打开时两个插件
  各有一份单例。`-fvisibility-inlines-hidden` 不改变结果。
- **条目 69、70 在 cl.exe 前端上成立**（报告需真机 E 1）：`test_lru_cache.cpp`（googletest 1.17）在 cl 19.52.37029 与 19.44.35230
  上各编 `/MT`、`/MD`，每条用例单独运行：main 上条目 68–70 的 5 条与整个 `LruCache*` 通过；`f19ea97a^` 的 `lru_cache.h` 上大容量一条
  抛 `bad_alloc`、转换一条丢键、两条驱逐用例以退出码 3 终止，`8657834a^` 上只有两条驱逐用例终止，对照如预期。
- **`clocale_wrapper` 端到端吃 `INT_MAX` 字节的名字无问题**（报告需真机 C2 R-1，条目 50 的逐行核对）：windows-latest（16 GiB）`/MT`、
  `/MD`，ASCII 名字 `INT_MAX`、`INT_MAX + 1` 字节，以及 1252 线程里 0xE9 字节（经 `MultiByteToWideChar`）的同样两种长度，都抛
  `io_error`、不崩溃；峰值提交约 12.8、12.8、8.0、6.0 GiB。
- **条目 77（EBCDIC）真机确认**（报告需真机 C2 R-2）：`ClocaleWrapperWindows.AnEbcdicCodePageIsNamedInAscii` 在两种 Windows × `/MT`、
  `/MD` 上 main 通过，`4044c386^` 的头文件上失败、`ctype_name()` 报出 EBCDIC 字节，与 Wine 相同；整个 `test_clocale_wrapper.cpp` 在
  main 上通过。
- **复合名差分模糊在真机上无差异**（报告需真机 C2 R-3，条目 83 的真机一半）：值取 `EnumSystemLocalesEx` 的全部名字（Server 2025 上
  928 个）及 CRT 读回的写法中纯 ASCII 的 948 个，13 类变形（缺类别、重复、未知值、末尾 `;`、`;;`、键带空格、`LC_ALL`/`LC_MESSAGES`、
  值含 `=`、长值、空值、键大小写、缺 `=`），参照模型照 `clocale_backend.h` 的文档独立写；两种 Windows × `/MT`、`/MD` 各 2 × 25000 个，
  0 处差异、无崩溃；模型接受的名字构造后切过去，五个类别都与单独设置该值时读回的相同。`2c6ae4eb^` 的头文件（加 `NOMINMAX` 才编得过，
  即 3ba27bae 修的问题）3000 个里报出 219 处差异，全是"末尾带一个 `;`"一类，对照生效；2c6ae4eb 的另一半（只设上部分类别的简单名）
  不在这一 fuzz 的范围内。
- **条目 72–75 与条目 45 在真机 `/MT`、`/MD` 上成立**（报告需真机 C2 R-4 前两项）：`/MT` 两种 Windows 上数字与本机 Wine 逐点相同
  （`German_Germany.1252` 的 create 156 次分配、copy 144 次，各剩 4 点 `_locale_t` 缺类别，四类各 1；per-thread 线程
  `Japanese_Japan.932` 里 create、copy、`clocale_native_name` 各 123 点线程停在混合 locale，都抛 `bad_alloc`，0 点悄悄成功；以复合名
  构造的守卫 0 点"切换成功而读回不符"，109 点抛 `io_error`）；`4044c386^` 为对照，症状与条目 72–74 记的改前一致。`/MD` 以 IAT 钩子钩
  ucrtbase.dll 导入的 `HeapAlloc`/`HeapReAlloc`（该手段先在 `/MT` 下与顶替法逐点比对一致），每个场景的分配次数与各类结果的点位都与
  `/MT` 相同。条目 76 的真机结果另见报告。
- **UTF-8 进程代码页下"线程 locale × 名字"矩阵无问题**（报告需真机 C2 R-5）：清单 `activeCodePage` 使 `GetACP()` = 65001（用户缺省报
  `English_United States.utf8`），8 种线程 locale（全局 C、`""`、`C`、1252、932、`.utf8`、`en-US.utf8`、德语 1252）× 21 个名字（含
  UTF-8 与 1252 两种字节的 `Norwegian Bokmål_Norway.1252`、BCP-47 名、两个复合名、`clocale_native_name` 的结果），构造成功的都报纯
  ASCII 名字，在全部 8 种线程里交回得同名、同编码；两种 Windows × `/MT`、`/MD` 都 `bad = 0`，不带清单（ACP 1252）同样。非 ASCII 名字
  只在字节合乎线程代码页时被接受，与条目 40 的设计一致。
- **UCRT 复合名解析器对重复类别崩溃，真机同样出现**（报告需真机 C2 R-6，条目 62 的第四轮更正）：12 个含重复类别的名字 × 四种调用
  （`_wsetlocale`、窄 `setlocale`、`_wcreate_locale`、per-thread 下的 `_wsetlocale`），Server 2022（10.0.20348.5870）与 Server 2025
  （10.0.26100.33828）× `/MT`、`/MD` 结果相同：两次都改变该类别的 9 个名字每种调用都终止进程（0xC0000409 或 0xC0000005），共 36 次；
  另 3 个名字正常接受。属 UCRT 自身缺陷，IOv2 在交给 CRT 之前即拒绝重复类别，不受影响。因有访问冲突，2026-12-09 私下报 MSRC
  （`VULN-290082`，见 `notes/upstream-bugs/msrc-ucrt-compound-locale-duplicate-category.md`），案件公开前不收入复现程序。

### 文档修正

86. **只改文档的几条**（存疑 A S-1、D S-1，「顺带看到」里条目 46 的 @throw 缺口与 `clocale_widen_name` 的注释）：
    - `prefix_tree.h` 两个 `max_match`、`stamp_input_iterator.h` 的 `rollback()`、`facet_helper.h` 的 `step_back` 原说压回途中
      抛出后"剩余输入因此不连续"，改为"输入从已读部分中间接着读"：压回区是栈、`push_back` 抛出时无副作用，剩下的是原输入一段
      连续的后缀，丢的是开头一段（条目 81）。报告只列了三处，channel 版 `max_match`（`prefix_tree.h:404`）是同一说法，一并改。
      `rollback()` 另补"再调用一次可接着压回"。
    - `copyable_mutex` 类注释的 fork 一段与 `platform/fork_backend.h`：`pthread_atfork` 登记失败时本类不报错，此后 fork 的子进程里
      与裸用 `TMutex` 相同；glibc 只在内存不足时失败，macOS 登记表上限 `vm_page_size / 24` 项（x86_64 170、arm64 682，真机实测
      682 后 ENOMEM），登记永不删除，header-only 模式下每个使用 IOv2 的模块各占一项。代码退路（按进程号判过期）要改布局，不做。
    - `prefix_tree` 向量构造的 @throw 补"数组中有重复的字符串"（`add` 抛 `runtime_error`，各字符串的值互不相同）。
    - `platform/windows/clocale_backend.h` 文件注释与 `clocale_widen_name` 的注释补上：纯 ASCII 的名字不论线程代码页都按 ASCII
      逐字节加宽，只在 EBCDIC 代码页下与 CRT 不同（条目 77 读回时同样处理）。

    同时更正笔记里过时或不准的说法：条目 32（nothrow 只在 libstdc++ 新 ABI 等上成立）、条目 33 与 46（工作表已换成单链表）、
    条目 62（重复类别两次都改变该类别时 UCRT 崩溃）、条目 76（只在 Wine 下复现）。

---

## 第五轮（2026-12-09，基于 `fc7edb4a`）：`common/`

六名审查员分文件并行，方法同第三轮，另按任务要求把各轮「未覆盖」当待办做；真机探针分支 `probe/r5-realmachine`（run 48446727399、
48447167977，分支用完已删）。确认问题 5 条、存疑 6 条（D S-2 真机后转为无问题）。报告（仓库根目录 `issues.md`）的各项已全部处理、
移入本节，报告随之删除；各审查员的完整记录（调用链、编译命令、输出摘录）在 `.review/<代号>.md`，探针在 `.review/tmp/<代号>/`。
问题 1 见条目 91，修在 PR #629；问题 2 见条目 92，修在 PR #630；问题 5 见条目 93，修在 PR #631；问题 3 见条目 94，修在 PR #632；
问题 4 见条目 95，修在 PR #633。存疑 B S-1、B S-2 见条目 96，C S-1 见条目 97，三者修在 PR #634；C S-2、C S-3 见条目 98、99，修在
PR #635；D S-2 见条目 103。验证后确认无问题的见条目 100–105，真机结果与对前几轮待办的推进见本节「真机核实」，与旧条目的出入见
「与旧条目的出入」。

| 代号 | 文件 | 结果 |
|---|---|---|
| A | `prefix_tree.h` | 确认 0、存疑 0 |
| B | `stamp_input_iterator.h` | 确认 0、存疑 2（条目 96） |
| C | `lru_cache.h`、`copyable_atomic.h` | 确认 1（条目 94）、存疑 3（条目 97–99） |
| D | `clocale_wrapper.h` + `platform/{,posix/,windows/}clocale_backend.h` | 确认 1 + 真机新发现 1（条目 92、93）、存疑 1（真机后无问题） |
| E | `copyable_mutex.h` + `platform/{,posix/,windows/}fork_backend.h` | 确认 2（条目 91、95） |
| F | `sing_temp.h`、`metafunctions.h`、`defs.h`、`iochannel_defs.h`、`iov2_export.h` | 确认 0、存疑 0 |

真机：windows-latest（Server 2025，cl 19.52）、windows-2022（cl 19.44）各 `/MT`、`/MD`，macos-latest（macOS 26.7.2，Apple clang 21）。
范围沿调用链含 `platform/` 下的 clocale 与 fork 后端（`env_backend` 不被 `common/*.h` 引用，未看）。开始时笔记里还没有「## 本清单
未覆盖的范围」一节（起这一作用的是第二、三轮末尾的「### 未覆盖」），本轮按那两节取待办，结束时在文件末尾新建该节。第四轮的基线
`6114b0df` 在当前仓库已不存在；第四轮之后的 `e3d88ed8`（12 个类型的自移动赋值）笔记里没有条目，本轮 A、B 覆盖了它在 `common/` 的部分
（条目 100、101，无问题）。

### 已修复

91. **子进程里没加过锁就析构 `copyable_mutex`，libc++ 的 `shared_mutex`、`timed_mutex` 永久阻塞**（问题 1）：过期检查只在加锁的入口做，
    析构是默认的，直接销毁子进程从父进程复制来的状态。fork 时一个线程持锁、另一个线程阻塞在 `lock()` 里，锁的内存里便记着读者计数、
    "写者进场"标志与条件变量上的等待者；libc++ 的这两种锁内含 `condition_variable`，`~condition_variable` 调 glibc（2.25 起）的
    `pthread_cond_destroy`，它要等登记的等待者离开，而那个线程不在子进程里，于是永远等下去，父进程的 `waitpid` 随之挂住。类注释举的
    "fork 后 `exec` 失败、报错、`exit()`"正是触发形态（静态析构）。卡住时的栈：`pthread_cond_destroy` ← `~condition_variable` ←
    `copyable_mutex<shared_mutex>::~copyable_mutex`。libstdc++ 的 `shared_mutex` 是 pthread 读写锁，销毁不等待；`std::mutex`、
    `std::recursive_mutex` 没有条件变量，库内实例只用这两种，均不受影响；macOS 真机（macos-latest，Apple clang 21）六个场景都不挂，
    只剩"销毁被持有的 mutex"的形式 UB。改为析构先调 `refresh_after_fork()`，过期就像第一次加锁那样原地重建再销毁；重建抛出时照旧销毁，
    以 `catch (...) {} // NOLINT(bugprone-empty-catch)` 吞掉（第一版用多行空 catch，clang-tidy 两个作业以 `bugprone-empty-catch` 报错，
    第二个提交照库内其余析构的写法改）。不在子进程里时只多快路径的三次读。类注释（中、英）补一句，CHANGELOG 修复一节记一条。用例
    `CopyableMutex.ALockTheChildDestroysWithoutTakingItDoesNotBlock`：一个线程持锁、另一个线程等在 `lock()`（等 100 ms，看不到它已阻塞，
    时间不够时用例照样通过）、fork、子进程析构，覆盖 `shared_mutex`（持读锁）、`timed_mutex`、`mutex`。本机 libc++ 23.1.6（glibc 2.44，
    googletest 手工编译，`-DGTEST_HAS_CXXABI_H_=0`）上改前的头文件 `shared_mutex`、`timed_mutex` 两项失败、`mutex` 通过，改后 18 条全过，
    ASan/UBSan 同；g++ 16、clang 23（libstdc++）`common` 的 4 个 ctest 目标通过。CI 没有 Linux + libc++ 作业，CI 上这条用例对改前的
    头文件也通过，回归只在 Linux libc++ 构建里抓得到。

92. **Windows：复合名的 LC_TIME 用了 LC_CTYPE 不接受的代码页时，`time_cp` 退成 `ctype_cp`，`timeio<char>` 按错的代码页窄化**（问题 2）：
    UCRT 没有报 LC_TIME 代码页的 `___lc_*_func`，后端把 LC_CTYPE 临时设成 LC_TIME 的读回名再读 `___lc_codepage_func()`；LC_CTYPE 拒绝时
    退回 `ctype_cp`。条目 61 列的 14 个 LC_CTYPE 不接受的代码页里，LC_TIME 接受一部分：真机（两种 Windows × `/MT`、`/MD`）上 10001、
    50220、52936、55000、57006 都接受，Wine 只接受 10001。于是 `"LC_COLLATE=German_Germany.1252;…;LC_TIME=German_Germany.10001"` 通过复合名
    检查（逐类别设置），`time_cp` 却是 1252，`timeio_backend.h` 的 `timeio_narrow` 按它窄化月名、星期名、AM/PM 与格式串，与 CRT 自己的
    `strftime` 不同（真机 10001 下 CRT 给 `Marz`，即 `WideCharToMultiByte(10001)` 的结果，IOv2 给 `M\xE4rz`）。条目 61 当时把"读不回时退回
    `ctype_cp`"归于 quc，这一触发没有记；构造函数文档只把派生信息出错归于 CRT 内部分配失败。改为 LC_CTYPE 拒绝时从读回名末尾取代码页
    （新增 `clocale_code_page_of`：最后一个 `.` 之后全是数字且在 1–65535 内即取，`utf8`/`utf-8` 不分大小写取 65001，`noexcept`、不分配），
    读回名不带代码页（BCP-47 名，用其默认 ANSI 代码页，LC_CTYPE 本就接受）才仍取 `ctype_cp`，写进 `time_cp` 的成员注释。读回名可信：
    它是 CRT 按实际采用的代码页拼出的（Wine 下核过：`German` 读回 `German_Germany.1252`、`.10001` 读回
    `Chinese (Simplified)_China.10001`、`de-DE` 原样），`strftime` 窄化用的也是这个代码页。`timeio_narrow` 以 `dwFlags = 0` 调
    `WideCharToMultiByte`，对 50220、52936 这类要求标志为 0 的代码页也合法，转换失败返回空串（真机上 CRT 的 `strftime` 在 52936、55000 下
    输出也为空）。考虑过而不用：读 UCRT 内部 `__crt_locale_data` 的 `lc_time_cp`（非公开布局），`GetLocaleInfoEx` 的默认 ANSI 代码页（无视
    名字里显式的代码页）。方案阶段曾以为 quc 那种 CRT 读不回的名字也会因此取得代码页，Wine 下核实后端用的宽读回名 LC_CTYPE 本就接受，
    与此无关，未写进注释与 CHANGELOG。用例 `ClocaleWrapperWindows.LcTimesCodePageIsTheOneTheCrtGoesBy`：LC_TIME 依次取上面五个代码页、
    其余四类 `German_Germany.1252`，构造得出的断言 `time_cp == cp`，并在守卫里比较 CRT `strftime("%B")` 与按 `time_cp` 窄化的 `wcsftime`
    结果（CRT 输出为空的 52936、55000 跳过这一项）；构造抛 `io_error` 的跳过，至少 10001 须构造得出。clang-cl + xwin `/MT` + Wine：改前的
    头文件 `time_cp` 断言与 `strftime` 断言都失败，改后通过，`common` 套件 133 条通过（另 4 条为 Wine 的 `.utf8` 已知问题，改前同样）；
    g++ 16、clang 23 上 129 条通过；clang-tidy 23 以 xwin 头文件按 CI 的检查项查这个头文件无报告（放进一个空 catch 作阳性对照，报出）。
    其余四个代码页只在 CI 的 Windows 作业（真机）上覆盖。CHANGELOG 修复一节记一条。

93. **Windows：UCRT 对某些 locale 名以无效参数终止进程，IOv2 原样交给它**（问题 5）：真机上（Server 2022、2025，`/MT`、`/MD`；Wine
    不复现，第二至四轮的 Wine fuzz 因此都没发现）UCRT 对一类名字不返回 NULL，而是 0xC0000409 终止进程，`try/catch` 拦不住：语言部分为
    `de-DE`、`Ewe_Togo`、`Lao_Laos`、`lqo` 等时，点号之后（修饰符计在内）达 16 个字符即终止、15 个拒绝；`German_Germany.` 开头的同样
    长度不终止。名字只从 `clocale_create`（简单名的 `_wsetlocale(LC_ALL, …)`、复合名经 `clocale_composite_name_ok` 逐类别设置）与
    `clocale_readable_ctype_name` 的 `reads_back(given)` 进 CRT，此前只有条目 40、42、62 针对具体形态的拒绝。这已是"CRT 对用户给的名字
    终止进程"的第四种形态（条目 40 非法字节、42 复合名长值、62 重复类别），每次照崩溃形态加一条拒绝，没有终点，形态又随语言部分的解析
    路径而变，Wine 上还看不见。改为白名单：只把与 CRT 自己的名字同一形状的名字交给它（新增 `clocale_simple_name_core`，`noexcept`、
    不分配，返回去掉修饰符的部分）：`""`、`"C"`、`语言[_国家][.代码页]`、`.代码页`；代码页 1–5 位数字（1–65535）或 `ACP`、`OCP`、
    `utf8`、`utf-8`（ASCII 大小写无关，`utf8` 判断与条目 92 的 `clocale_code_page_of` 共用，比较提成 `clocale_ascii_iequals`）；语言、
    国家各 1–64 个字符，限 ASCII 字母数字、空格、`-()'&` 与 U+00A0 起（除代理项、U+FFFE、U+FFFF）。第一个 `,` 起是修饰符，丢弃：剥掉
    后点号之后至多 5 个字符，问题 5 的形态不可能出现，规则里不需要 16 这个数。`clocale_create` 检查简单名，`clocale_composite_name_ok`
    检查每个类别的名字，`clocale_readable_ctype_name` 对简单名只试去掉修饰符的部分、复合名不再试（不会是 LC_CTYPE 的名字）。条目 40、42、
    62 的处理都保留：它们管字节与复合名层面。构造函数文档（中、英）补一条 note，CHANGELOG 修复一节记一条。
    方案阶段的取舍：Win32 没有检查 CRT 名字的接口，`IsValidLocaleName` 只认 BCP-47 名（真机上 CRT 接受的 3378 / 3572 个名字它只认
    880 / 936 个）；`_set_thread_local_invalid_parameter_handler`、`_set_invalid_parameter_handler` 装空处理函数，真机上问题 5 的三种
    形态与条目 42 的长值复合名照样终止（UCRT 内部直接 fastfail，不经处理函数），否决。语法的依据是真机探针（`.review/tmp/R5/grammar/`；
    run 48597027708、48598228065，48595958708 是枚举写错的第一版，`LOCALE_ALL | LOCALE_ALTERNATE_SORTS` 合在一次调用里只返回 15 个排序
    变体，只有随机 fuzz 部分可用）：枚举 887 / 943 个 locale 及其排序变体，拼出 BCP-47、`.utf8`、英文与缩写"语言_国家"、带默认 ANSI
    代码页的名字共 3421 / 3615 个，CRT 接受的全部合语法，CRT 读回名 2299 / 2459 个也全部合语法；最长的语言、国家部分都是 38 个字符；
    每个配置在语法内 fuzz 10 万个名字 × `LC_ALL`、`LC_TIME`，0 终止。逗号：真机上 `German_Germany` 系的名字 `,` 后一律当修饰符丢弃
    （`German_Germany,xx.1252` 也读回 `German_Germany.1252`），BCP-47 名与 `Ewe_Togo` 带修饰符则拒绝；`de-DE,x` 现在按 `de-DE` 接受，比 CRT
    宽，是库"`,` 开始修饰符"约定（用例 `ANameNotStartingWithLcIsASimpleOne`）的直接结果，写进了文档。有一个读回名带逗号：某个被接受的名字
    CRT 读回为 `English_St Helena, Ascension, Tristan da Cunha.1252`，而这个名字 CRT 自己拒绝（逗号被当作修饰符起点），属条目 40、61 的
    "报出却读不回"一类，走 `clocale_readable_ctype_name` 的现有退路，语法只管用户给的名字。用例
    `ClocaleWrapperWindows.ANameShapedUnlikeTheCrtsOwnIsRefused`：问题 5 的形态、非法代码页（6 位、0、65536、空）、非法字符、65 个字符的
    部分、复合名里的终止形态抛 `io_error`；带修饰符的终止形态（`Ewe_Togo.1252,` 加 12 个 x 等）只求不终止；长修饰符、`de-DE,x`、复合名值带
    修饰符、`.1252`、`.ACP` 照常构造。clang-cl + xwin `/MT` + Wine：改前的头文件这条用例失败，改后通过；69 个测试程序全跑，
    除这条外失败集合与改前完全相同（Wine 既有的 locale 失败），语法没误拒任何现有用例的名字；g++ 16、clang 23 `common` 129 条通过；
    clang-tidy 23 以 xwin 头文件按 CI 的检查项查两个头文件无报告。"不终止"只在 CI 的 Windows 作业（真机）上验证得到。
94. **`lru_cache` 的 noexcept 判断用直接初始化，MSVC STL 的 `std::equal_to` 用复制初始化**（问题 3）：条目 69 的条件
    `noexcept(static_cast<bool>(a == b))` 是直接初始化，explicit 的 `operator bool` 参与并胜出；MSVC 的 `equal_to::operator()` 是
    `return _Left == _Right;`，noexcept 条件为 `noexcept(_Fake_copy_init<bool>(_Left == _Right))`，复制初始化，只看非 explicit 的
    转换。`==` 的结果类型有 `explicit operator bool() noexcept` 与一个可能抛出的隐式转换（如 `operator int()`，再经 int→bool）时，
    缓存判为不抛、不预留，MSVC 的 rehash 走隐式那条，抛出即清表，`try_put` @note"Capacity ≤ 65536 不会清空"的承诺落空；这种类型
    满足 `std::equality_comparable`（boolean-testable 只要求能隐式转成 `bool`）。库内两个实例（`std::string`、`msg_key`）的 `==`
    返回 `bool`，触发不了。条件里再加一项 `!std::is_nothrow_convertible_v<decltype(a == b), bool>`（即复制初始化），两项都不抛才不
    预留；`static_cast` 一项保留，任一条转换路径可能抛都预留（代价只是最多几百 KiB 的桶，且仅当比较可能抛）。审查员的修复版用只声明
    的 `static bool as_bool(bool) noexcept` 判 `noexcept(as_bool(a == b))`，意思相同，改用标准库现成的特性。注释补写两种初始化的分别。
    用例 `LruCacheFaultInjection.AnImplicitConversionThrowingInARehashLosesNoKey`（新键类型 `ImplicitConvThrowingKey`：`explicit
    operator bool` 不抛、`operator int` 按次数抛，复用 `put_ninth_key_failing_each_call`；另以 `static_assert` 钉住两种转换在此分歧）。
    clang-cl + xwin `/MT`（MSVC STL）+ Wine：改前的头文件这条失败、其余 22 条 `LruCache` 通过，改后 23 条全过，`common` 134 条通过（另
    4 条为 Wine 的 `.utf8` 已知问题）；g++ 16、clang 23 上改前改后都通过（rehash 不调 `==`），`common` 130 条。clang-tidy 23 对
    `lru_cache.h` 只报 :307 `std::size_t{1} << 16` 的 `bugprone-signed-bitwise`，main 上原样存在，CI 的 clang-tidy 作业不报。
    真机（第五轮 run 48446727399）：审查员的修复版在 cl 19.52、19.44 × `/MT`、`/MD` 上改前 `runs-losing-keys=28`、改后 0。CHANGELOG
    修复一节记一条。
95. **Linux：header-only 模式下插件卸载后 fork 标记页不交还**（问题 4）：`copyable_mutex_fork_mark` 第一次 fork 时 `mmap` 一页、加
    `MADV_WIPEONFORK`，指针只存在 `fork_state::mark` 里，此外只有 CAS 落败时的 `drop_fork_mark` 交还。header-only 下插件的
    `fork_state` 是 inline 变量：g++ 默认可见性发出 `STB_GNU_UNIQUE`，插件卸不掉，不漏；`-fvisibility=hidden`，或 clang 编（不发
    GNU_UNIQUE）、主程序不含 IOv2 时，插件有自己的一份，`dlclose` 后记录随模块消失，那一页无人引用。插件每载入一次、其间 fork 过，
    就留一页（审查探针 `.review/tmp/E/p3_*`：clang hidden 50 轮留 50 页）。共享库模式只有 `libiov2` 导出的一份，且模块被钉住；macOS
    钉住模块、没有标记页；都不受影响。报告原先倾向只写文档，或在模块析构里交还，但 glibc 的 `dlclose` 先跑模块析构、再注销模块的
    atfork 回调，窗口里别的线程 fork 时回调还会写这页，析构里不能 `munmap`。改为标记页不另行映射：`fork_state` 加成员
    `fork_mark_storage mark_storage`，整页对齐、占满整页（x86 4096，其余 65536，即 Linux 在 arm64、ppc64 上的最大页），首字节是
    `std::atomic<unsigned char>`，余下 `std::array` 补齐；`make_fork_mark(storage)` 对其第一页做原有的两步检查（`madvise(-1)` 须被拒，
    `MADV_WIPEONFORK` 须成功），页大于存储时返回空。零初始化的整页对象在 `.bss`，起点在文件内容之后，加载器以匿名私有映射提供，正是
    `MADV_WIPEONFORK` 要的；模块卸载时随段解除映射，又在回调注销之后，没有窗口。两个线程同时第一次 fork 时对同一页 `madvise`、存同一
    个指针，CAS 与 `drop_fork_mark` 删去（Windows 后端同步改签名）。代价是 `fork_state` 大 4 KiB / 64 KiB，在 `.bss`，没碰过的页不占物理
    内存；标记页在 fork 时只写首字节。前提的验证（探针 `.review/tmp/R5/p4/`，README 记了全表）：本机 x86_64、glibc、Linux 7.3，
    g++ 16 与 clang 23 × 默认 / hidden 可见性、`-O0`、非 PIE、ASan、lld，主程序与插件里该页都是 `rw-p 00000000 00:00 0`、`madvise`
    成功、子进程读到 0；50 轮载入—fork—卸载后 `mincore` 报该页已不映射。g++ 默认可见性插件卸不掉，照旧一页。退路：以非零初值把数组
    挤进 `.data`（文件映射），内核返回 `EINVAL`，不会"接受却不清零"，代码记 `no_mark` 改比进程号；`-fno-zero-initialized-in-bss`
    对 inline 变量不起作用，不是让它进 `.data` 的途径。用例 `ForkUnload.AnUnloadedPluginLeavesNoForkMarkPageBehind`：插件
    （`test_plugin_fork_handler`，g++ 下 `-fno-gnu-unique`）新导出 `iov2_test_plugin_fork_state`、`iov2_test_plugin_fork_mark`，用例
    先以 `dladdr` 确认记录与标记都在插件映像里，卸载后 `mincore` 须返回 `ENOMEM`；`MADV_WIPEONFORK` 不可用时跳过。改前的头文件这条
    用例失败（标记不在任何模块里、卸载后仍映射），改后通过；g++ 16、clang 23 的 release 与 clang ASan/UBSan、TSan 下
    `test_common_fork_unload`、`test_common`（129 条；TSan 下 PID 命名空间一条照旧跳过）通过；clang-cl + xwin 编译通过、Wine 下
    `CopyableMutex*` 11 条通过；共享库模式 `iov2_objects.cpp` 语法检查通过；clang-tidy 23 按 CI 的检查项查改动的头文件无报告（第一版
    `rest` 用 C 数组，报 `modernize-avoid-c-arrays`）。
96. **`stamp_input_iterator` 双向特化：C++17 类别与 C++20 运算不符；移动无条件 `noexcept`**（存疑 B S-1、B S-2）：
    - B S-1：`iterator_category` 照抄被包装者的 traits，而 `[]`、`+=`、`-=`、`+`、`-`、排序都以 C++20 的 `random_access_iterator`
      约束。被包装者按 C++17 是随机访问、按 C++20 只是双向时（C++17 的 `a[n]` 只要能转成 reference，C++20 要求 `j[n]` 就是
      `iter_reference_t`；`operator-` 返回别的整数类型也是这样），包装器声明随机访问却没有这些运算，`std::distance`、`advance`、
      `next`、`lower_bound` 等按类别分派的算法编译失败（libc++ 上连 `std::ranges::distance` 也失败，它的非 sized 分支走
      `std::__distance`）。硬错误，不是静默错误；库内的使用者都走不到。早于 2333a367（条目 87）就有。改为这种情况取
      `bidirectional_iterator_tag`，与 `iterator_concept` 一致；C++17 类别比随机访问弱时（如按值返回的视图迭代器报 input）照旧照抄，
      条目 87 的用例不受影响。审查员另提的方案是照 `std::reverse_iterator` 按 C++17 类别也提供随机访问运算，没采用：两套约束并存，
      `iterator_concept` 与运算又要再对一遍。
    - B S-2：移动构造、移动赋值自首次提交（4c336f0e）起写死 `noexcept`，被包装者的移动（没有移动时是拷贝）会抛时
      `std::terminate`，`try/catch` 拦不住，`is_nothrow_move_constructible` 谎报为真。改为
      `noexcept(std::is_nothrow_move_constructible_v<TIter>)`、`noexcept(std::is_nothrow_move_assignable_v<TIter>)`。两函数都先移动
      `m_internal`、后动 `m_pos`，抛出时两边的步数都没变。steppable_back 特化的移动是隐式生成的，本来就随成员；ichannel 特化的
      成员移动都不抛（审查 B OK-1），保持无条件。
    - 用例：`StampInputIterator.AnIteratorRandomAccessToCpp17AloneIsBidirectionalWrapped`（新类型 `cpp17_only_ra_iter`：
      `operator[]` 返回 `value_type`；断言类别、概念，`std::distance`、`ranges::distance`、`next`、`advance`、`lower_bound` 的结果，
      并以 `legacy_ra_iter`、`const char*`、`bounded_iter` 确认原有类别不变；原始迭代器的随机访问运算在用例里直接用一遍，否则 clang
      以 `-Wunneeded-internal-declaration` 报错），`StampInputIterator.AWrappedIteratorsThrowingMoveIsHandedOn`（新类型
      `throwing_copy_iter`：拷贝在 `armed` 时抛、无移动；断言 `noexcept` 跟随被包装者，移动构造、移动赋值都把异常交出，之后源的
      位置与步数不变）。改前的头文件这两条在静态断言处编译失败（审查探针 `.review/tmp/B/p2b_category.cpp`、`p3_misc.cpp` (c) 记了
      去掉断言后的编译错误与 `terminate`）；改后 g++ 16、clang 23、clang ASan/UBSan 下 `StampInputIterator` 20 条通过，clang-cl +
      xwin + Wine 下 20 条通过（MSVC STL 的算法同样按类别分派）；g++ 16 全量 ctest 69 个测试程序通过（条目 97 的改动之前；
      clang 的全量交给 CI）。clang-tidy 23 按 CI 的检查项查头文件，只报 ichannel 特化 `stamp_input_iterator(std::default_sentinel_t)` 非 explicit，main 上原样存在、有意如此（审查 B OK-3）。
97. **MSVC STL：`lru_cache` 的预留判断不含 hash 结果到 `size_t` 的转换**（存疑 C S-1）：与条目 94 同构，在 hash 一侧。`unordered_key`
    只要求 `std::hash<T>{}(v)` 可转换为 `size_t`，`reserve_if_hash_may_throw` 只问 `is_nothrow_invocable_v<hasher, TK>`；MSVC 的
    `_Hashval` 在 rehash 里做 `static_cast<size_t>`，调用 `noexcept`、转换会抛的 hash 因此不预留，转换抛出即清表（审查探针
    `.review/tmp/C/p2_hashconv.cpp`，Wine `/MT`：`0 of 8 left`）。标准要求 `std::hash` 特化返回 `size_t`（Cpp17Hash），这种类型本属调用方
    违约，所以列存疑；但 IOv2 自己的概念放进了它。三个方案：条件补一项、把 `unordered_key` 收紧为 `std::same_as<std::size_t>`、只写文档。
    选了补一项：`!std::is_nothrow_convertible_v<std::invoke_result_t<const hasher&, const TK&>, std::size_t>`，与条目 94 对称；收紧概念要动
    `prefix_tree` 也在用的公开约束。三个标准库实测（同一探针 + 新用例）：MSVC STL 改前清表、改后不丢键；libc++ 改前改后都不丢键（异常照常
    交出）；libstdc++ 改前改后都 `terminate`：hash 调用 `noexcept` 时它不缓存 hash 值，插入节点时在 `noexcept` 的
    `_M_bucket_index(const __node_value_type&)`（GCC 16 `hashtable.h:815`）里重算邻居的桶号，转换在那里抛出，与 `lru_cache` 无关，
    正是标准要求 `size_t` 的缘故。用例 `LruCacheFaultInjection.AHashConversionThrowingInARehashLosesNoKey`（新键类型 `HashConvThrowingKey`：
    hash `noexcept`、返回 `hash_value`，其 `operator size_t` 按次数抛；复用 `put_ninth_key_failing_each_call`；夹具的复位收成
    `disarm_all()`），libstdc++ 上 `GTEST_SKIP`；三条 `static_assert` 在各平台上确认这种类型合 `unordered_key`、调用不抛、转换可能抛。
    clang-cl + xwin `/MT` + Wine：改前的头文件只这条失败、其余 23 条 `LruCache` 通过，改后 `LruCache` 与 `StampInputIterator` 44 条全过；
    g++ 16、clang 23 ASan/UBSan 下 `common` 132 条通过、1 条跳过。clang-tidy 23 查 `lru_cache.h` 只报 :307 的 `bugprone-signed-bitwise`，
    同条目 94，main 上原样存在。
98. **`lru_cache` 缓存不等于自身的键，驱逐时 `erase(end())`**（存疑 C S-2）：`TK = double` 满足 `unordered_key`，`put(NaN, v)` 时
    `find` 不中（NaN ≠ NaN），新项进链表、`insert` 也成功；等它被驱逐，`evict_lru` 的 `find` 返回 `end()`，随即 `erase(end())`。审查
    探针 `.review/tmp/C/p3_nan.cpp`（容量 2：put NaN、1.0、2.0）：libstdc++、libc++ 的 UBSan 报空指针成员访问，MSVC `/MTd` 访问违例，
    `/MT` release 碰巧不崩。`8657834a`（条目 70，驱逐改为先 `find` 再按迭代器删）之前按键删，对 NaN 什么也不删、不崩，但表里留下指向
    已释放链表节点的项、无界增长（`p3b_nan_old.cpp`；MSVC `/MT` 下该程序在 Wine 里挂起，未查）。NaN 违反 `std::equality_comparable`
    "`==` 是等价关系"的语义要求，所以列存疑；可 `std::unordered_map` 自己对 NaN 只是"存进去取不出来"，UB 是缓存"项必在表中"的假设
    带来的，而 `double` 是概念明确放行的类型。考虑过的三个修法：只写文档（UB 留着）；`find` 得 `end()` 时跳过 `erase`（退回条目 70 之前的
    无界增长）；驱逐时退回线性查找指向该节点的表项。最后定为在插入处拒绝：`put`、`try_put` 未命中、插入新项之前判 `!(key == key)`，
    成立则不缓存（`put` 什么也不做，`try_put` 返回 false）。这样的项本来就既查不到也驱逐不掉，缓存允许不缓存；命中的路径不多一次比较，
    插入新键多一次 `==`，在改动任何东西之前，抛出照常交出。不选抛异常：用 `double` 作键的调用方都得为 NaN 准备 `try/catch`。拦不住的
    更偏的违约（哈希不确定、`==` 不对称）写进类说明，属调用方责任。用例 `LruCache.AKeyUnequalToItselfIsNotCached`（`lru_cache<double,
    int, 2>`：`try_put(NaN)` 为假、`get(NaN)` 不中、NaN 不挤掉已有的键、此后驱逐照常）：改前的头文件在 clang ASan/UBSan 下 SEGV，改后通过。
99. **`lru_cache` 被驱逐或被替换的值析构时重入同一缓存**（存疑 C S-3）：
    - 驱逐：`put`/`try_put` 先 `emplace_front` 新项，再 `evict_lru`，再以 `front()` 登记进表，默认驱逐不动链表头。被驱逐的值在
      `pop_back` 里析构；它若调用同一缓存的 `put(k2, …)`（值里持有的对象析构时回写缓存，库内的值是 `shared_ptr<abs_ft>`，正是这种
      形态），k2 成了链表头并入表，外层的 `insert` 拿到 k2（已在表中，不插入），外层的新项留在链表里、不在表中，之后驱逐它同样
      `erase(end())`；`roll_back_insert` 的 `pop_front` 在同样的重入后也会弹错项。审查探针 `.review/tmp/C/p4_reenter.cpp`：libstdc++、
      libc++ UBSan 报错，MSVC `/MT` 在 Wine 下挂起（未查）。
    - 替换（审查时没列，修 C S-3 时读出）：`put` 更新已有键原为 `l_it->second = std::move(value)` 再 `splice`；赋值释放旧值，旧值的
      析构若 `put` 了别的键，可能把 `l_it` 这一项驱逐掉（容量为 1 时必然），随后的 `splice` 作用在已释放的节点上。
    - 审查员的建议是插入前记下迭代器、以它登记与回滚，但那仍要求 `std::list::pop_back` 在析构元素途中被重入时不出错，标准不保证
      （[reentrancy]）。改为推迟析构：`evict_lru` 把被驱逐的节点 `splice` 进一个局部链表（不分配、不抛、不析构），表里删掉它；局部链表
      在 `put`/`try_put` 返回时、缓存已一致之后才析构。局部链表是 `std::optional<list_type>`，只在真要驱逐时 `emplace()`：MSVC STL 的
      `list` 默认构造要分配哨兵节点，直接声明会让每次插入新键（多数不驱逐）多一次分配；`emplace()` 在 `evict_lru` 里、改动任何东西之前，
      分配失败缓存原样不动。新项以 `emplace_front` 之后记下的迭代器登记、回滚时 `erase` 它，不再依赖链表头。替换改为
      `TV held(std::move(value)); swap(l_it->second, held);` 再 `splice`，`held` 带着旧值在返回时析构；代价是大类型的值多一次拷贝构造与
      三次移动（`std::swap`），库内的值都是 `shared_ptr`。类说明写明：被驱逐的项与替换下来的旧值析构时可以调用本缓存；键与值的拷贝、
      哈希、`==` 不可以，缓存析构、移动赋值、插入失败回滚时析构的项也不可以（后两者仍在容器操作途中）。
    - 用例 `LruCacheReentry.AnEvictedValueMayPutIntoTheCacheAsItIsDestroyed`（值为 `shared_ptr<reentry_guard>`，容量 2：放 1、2，再放 3
      驱逐 1，1 的析构放 100，又驱逐 2；之后 3 与 100 都查得到，再放 4、5 两者依次被驱逐）与
      `AReplacedValueMayPutIntoTheCacheAsItIsDestroyed`（容量 1：替换 1 的值，旧值析构放 100 驱逐 1）。改前的头文件前者在新放入的 3
      查不到处失败，后者 ASan heap-use-after-free；改后通过。
    - 条目 98、99 的验证：g++ 16、clang 23 ASan/UBSan 下 `LruCache` 26 条通过（libstdc++ 上条目 97 的一条跳过）、`common` 135 条通过；
      clang-cl + xwin `/MT` + Wine 下 `LruCache` 27 条通过；clang-tidy 23 查 `lru_cache.h` 只报 `reserve_limit` 一行的
      `bugprone-signed-bitwise`（同条目 94，行号随新增注释移到 :343）。

### 确认无误

以下行号以 `fc7edb4a` 为准；"三库"指 libstdc++（g++ 16）、libc++ 23.1.6、MSVC STL 14.44（clang-cl + xwin，Wine 11）。

100. `prefix_tree`（A，探针在 `.review/tmp/A/`）：
     - `e3d88ed8` 的 `node::operator=(node&&)`：自移动（1 次、连续 3 次、`std::swap(t, t)`）、移入非空目标、移动后的源再查找 / `add` /
       被移动，`<char,int>`、`<wchar_t,std::string>` × 根有值 / 无值 / 空树（`move_probe.cpp`，自建 `operator new` 计数）；64 KB 栈的线程里
       把 250 万节点的树经移动赋值换掉，拆树 0 次分配、不溢栈（073dbb46 的单链表拆树没被绕过）。noexcept 条件与成员一致；MSVC 上移动
       赋值判 nothrow、移动构造判可抛，与 `:95` 的注释一致。三库 `bad=0`，ASan/UBSan/LSan 干净。`TValue` 的移动赋值在 `children` 已移入后
       抛出：两树都可继续用、无泄漏，与改前的默认移动赋值同为基本保证，树仅库内使用，不报。阳性对照：`e3d88ed8~1` 的头文件在 libc++
       上 5 处、libstdc++ 上 1 处 BAD。
     - 两个 `max_match` 的边界（`match_probe.cpp` 的 `edges()`）：6 棵树（含空树、只有空键）× 15 个输入（含 `""`）× 5 种迭代器
       （`string`、`list`、`counted_iterator` + `default_sentinel`、`ichannel_iterator`、`stamp<ichannel_iterator>`），对照"取最长前缀键"
       的参考实现比对值、返回位置与通道里剩下的内容；`out` 先置非空，无匹配时须清成 nullopt。三库 `bad=0`。
     - 压回途中抛出（`injected()`，条目 59、81、86 的 @note）：第 k 次分配抛 `bad_alloc`、k 扫到不再抛为止，(deep, keylen) = (300,1)、
       (40,3)、(5,2) 及输入在长键中间结束的两组；两种形态都做（条目 59 只做过 channel 版）。抛出后剩余输入恒为原输入的连续后缀，读的
       途中抛出停在抛出点，压回途中抛出丢的是开头已读的一段，与 @note 一致；stamp 形态与 channel 形态逐点相同。三库 `bad=0`、LSan 干净。
     - `steppable_back` 版的随机访问回退在差值为 16 字节类型的迭代器上（`iota_probe.cpp`，`views::iota(97LL, 100LL)` 等）：
       `-std=c++23`、`gnu++23`、libc++ 均正确。
     - 读码：大类型值的结果指针指向节点内的值，树移动后指向根值的指针留在源对象里，移动后的有效性本无承诺，库内唯一大值树
       `s_timezone_tree` 构造后不再移动；`out = node_ptr->val` 抛出时输入停在当前字符之前；`node::operator=` 的源是自己的后代时会悬空，
       `node` 私有、公开接口造不出；向量构造的上界对位宽 ≥ 64 的 `TValue` 同样成立（条目 80 已实测窄类型）。
101. `stamp_input_iterator`（B，探针在 `.review/tmp/B/`）：
     - `e3d88ed8` 的 ichannel 特化移动赋值与移动构造（`p1_move.cpp`，9 组：自移动、同通道 / 跨通道移动赋值后的源、目标原有记录的去向、
       `std::swap(a,a)`、`ranges::swap(a,a)`、跨通道 swap、移走的源再自移动并继续 `++`/`rollback()`、默认构造对象之间）：g++ 与 clang
       （libstdc++）、clang + libc++ hardening 下 ASan/UBSan，MSVC `/MTd`（Wine），`bad=0`。两成员各自移动，`std::forward_list` 在
       `std::allocator` 下的移动赋值三库都把源置空，移走的源 `rollback()` 不放回任何东西，不会把目标的字符重复压回；noexcept 无条件成立。
       顺带：`rollback()` 0 条记录、连续两次、空记录 `--` 抛 `runtime_error` 且状态不变；在末尾解引用（解绑）后 rollback 抛 `cvt_error`，与类
       注释第 1 点一致。
     - `2333a367`（条目 87）的双向特化（`p2_bidi.cpp`）：14 种被包装者（指针、vector、deque、list、string、`vector<bool>`、`reverse_iterator`、
       `move_iterator`、按值 transform、`iota<long long>`、`iota<__int128>|transform`、只有四个关系运算符的 C++17 迭代器）加一个
       `traits::reference` 谎报的 `Lying`：概念、关联类型与 `operator*`/`operator[]` 的实际返回类型逐一一致，rollback（净步数为负、0 步、
       连续、拷贝各自记账、走到末尾后）、随机访问运算、关系运算符的真值表、`<=>` 只在 `three_way_comparable` 时出现。三库 `bad=0`。
       `Lying` 的包装 `reference` 为 `int`：改动前取 `traits::reference` 会返回悬垂引用，2333a367 顺带消除了。
     - 条目 81 的 ichannel 特化 `stamp_input_iterator(std::default_sentinel_t)`（非 explicit）：与 `std::default_sentinel` 的比较选模板
       哨兵比较，结果与显式转换一致；ichannel 的值初始化迭代器（通道为 nullptr）本身就是末尾，转换不是未定义行为。隐式转换还放行
       `s = std::default_sentinel`（记录被丢弃），属赋值语义，库内没有这种写法。无害（`p3_misc.cpp` (a)）。
     - 推导指引不会套出 `stamp<stamp<…>>`：四种写法、两种包装都推导为原类型，数组推导为 `stamp<int*>`（`p3_misc.cpp` (b)，三库）。
102. `lru_cache`、`copyable_atomic`（C，探针在 `.review/tmp/C/`）：
     - 一致性模糊（`p7_fuzz.cpp`，`#define private public` 读内部状态）：随机操作序列 × 第 k 次分配 / 哈希 / `==` / `==` 结果的转换 / 键拷贝 /
       值拷贝抛出，容量 1、2、3、9、16、65537，每步核对 `map.size() == list.size() ≤ C`、每个节点的键在表中且指向该节点。libstdc++
       96 万次操作、`throws=164052 emptied=0 fail=0`；MSVC 哈希可抛时 `emptied=902`，全部来自容量 65537（@note 的例外）；只有结果的隐式
       转换可抛时，改前 `emptied(C≤65536)=390`、修复版 0（即条目 94 在随机序列下也复现，且只破坏 @note、不破坏一致性）；libc++ 0 清空。
       模糊不含 NaN 与重入（条目 98、99）。
     - 预留边界逐个容量（`p5_capscan.cpp`，数每次 put 的哈希调用次数，MSVC 的 rehash 会出现尖峰）：容量 1–200 与 2 的幂附近、65535、65536
       预留后每次 put 的哈希调用 ≤ 4、没有一次 rehash；阳性对照 65537 确实 rehash。条目 54、68 读码核对的部分由此有了运行证据。
     - 读码：MSVC 的移动赋值在 `std::allocator` 下走 `clear(); _Swap_val`，不分配、不 rehash，不破坏"表非空即已预留"；`get` 返回的指针
       只在驱逐与 MSVC rehash 抛出后清表时失效，与 @warning、@note 一致；`key`、`value` 引用即将被驱逐的项时，新项在驱逐前已拷进链表。
       `Capacity = 0` 由 static_assert 拒绝（`p8_cap0.cpp`）。
     - `copyable_atomic`（`p6_atomic.cpp`）：40 字节、非 lock-free 的 T，自拷贝 / 自移动赋值、拷贝移动后两边保有原值、`compare_exchange_weak`
       循环、一线程 20 万次 `store` 与另一线程 20 万次拷贝构造无撕裂；三库 `bad=0`，TSan 0 条。默认实参 `T{}` 抛出时异常在调用方求值、
       不经 noexcept 构造函数，不 terminate。
103. `clocale_wrapper` 与 clocale 后端（D，探针在 `.review/tmp/D/`）：
     - 单类别 `_wsetlocale` 收到整条复合名（`clocale_readable_ctype_name` 的 `reads_back(given)`）：短复合名与 227 字符的长复合名交给
       `LC_CTYPE`、`LC_TIME` 都返回 NULL、不终止（交给 `LC_ALL` 则 0xC0000409，条目 42），只会让候选失败、落到 BCP-47 一支（`p1_explore.cpp`，
       Wine `/MT`）。条目 93 之后复合名已不再试这一步。
     - glibc 名字边界与拷贝 / 移动（`p4_glibc.cpp`，g++、clang、libc++，ASan/UBSan/LSan）：`""` 成功；内嵌 NUL、10^6 字节、`C.UTF-8@×5000`、
       路径、`.`、`..`、非 ASCII、非法 UTF-8 都抛 `io_error`；12 类齐全的复合名接受、缺类别的拒绝；自拷贝、自移动保持状态；被移走后各接口
       抛 `io_error`，从被移走对象拷贝 / 移动得到被移走状态；嵌套守卫恢复正确。`bad=0`。
     - Windows 名字边界、线程状态（`p5_win.cpp`，`/MT` + Wine）：32 个名字 × 三种调用线程（全局模式；per-thread 处于 `German_Germany.1252`；
       per-thread 处于 LC_CTYPE=932 的混合 locale）。合法的构造、拷贝、守卫都成功，非法的都抛 `io_error`、不终止；每次构造（成功或失败）
       之后调用线程的 LC_ALL 读回与模式都与之前逐字相同（4044c386 的恢复判据在正常路径上没有误报）；`Japanese_Japan.932` 经拷贝、移动后
       三个代码页与名字一致。`bad=0`（`.utf8` 名字在 Wine 下失败属已知问题，未计入）。
     - 存疑 D S-2（macOS `newlocale` 之前没有 `errno = 0`，`errno == ENOENT` 的判断可能读到旧值）：只有 Apple `newlocale` 存在"返回 NULL
       不设 errno"的路径时才有后果。macOS 真机（run 48446727399，`.review/tmp/realmachine/D/mac_errno/`）：26 个名字（真实、只有 LC_CTYPE 的、
       缺类别的、不存在的、含 `/`、`.`、`..`、长 31–5000 字节）在 errno 预置 0 时失败后都设了 errno（2 或 22），IOv2 两种预置下结果相同，
       `bad=0`；没有找到这样的路径，转为无问题。`errno = 0` 仍可作零成本的加固，未做。
     - POSIX 后端读码复核：macOS 的 `clocale_ctype_is_utf8` 在两次 `uselocale` 之间只调 `mbrtowc`；macOS 回退只对非空名字、只在 ENOENT 时走，
       base 建好即释放（条目 63、82）；构造里 `clocale_ctype_name` 抛 `bad_alloc` 时先释放句柄，拷贝赋值先复制后释放，两个移动赋值都判自赋值。
104. `copyable_mutex` 与 fork 后端（E，探针在 `.review/tmp/E/`；标记页一项针对条目 95 之前 `mmap` 建页的写法）：
     - 标记页的三种退路与正常路径（`p1_fallback.cpp`，`-Wl,--wrap=mmap,--wrap=madvise` 注入：mmap 失败、madvise 接受一切（qemu-user 式，
       被 `madvise(-1)` 识破）、`MADV_WIPEONFORK` 返回 EINVAL）：每种下别的线程持有普通锁、3 层递归锁、两个读者的 `shared_mutex` 时 fork，
       子进程加锁不阻塞；早登记的子进程回调加一把被别的线程持有的锁成功；孙进程同样通过；父进程 3 线程加锁、2 线程各 fork 50 次，
       代数 0、`forking` 归 0。g++、clang ASan/UBSan。阳性对照：`catch_up` 永不补做、标记判据取反两个突变都卡死。valgrind 下标记页同样
       可用（valgrind 把 madvise 交给内核）；TSan（`die_after_fork=0`）下 prepare 写标记、`catch_up` 读标记、首次 fork 建页无数据竞争。
     - 条目 84 的 Linux 一半（fork 失败时 parent 回调照常执行）由读码升级为实测（`p4_forkfail.cpp`，`RLIMIT_NPROC` 降到 1）：1000 次失败的
       fork 后 `forking=0`、持有的锁没被"重建"、恢复后真 fork 的子进程能加锁；删去 parent 回调减一的突变 `forking=1002`。
     - 绕过 atfork 回调的子进程（`p5_bypass.cpp`）：`posix_spawn`、`vfork` 不影响父进程；裸 `clone`（无 `CLONE_VM`）的子进程里标记为 0，
       prepare 每次写 1，它 fork 时不把自己误判为子进程，孙进程又能认出自己；裸 clone 子进程自己 fork 时别的线程持有的锁仍会卡死，是
       条目 51 记的契约外行为。
     - 读码：拷贝 / 移动 / 自赋值与类注释的契约一致（`test_copyable_mutex.cpp` 已有用例覆盖）；早登记子进程回调自己起线程属契约外（子进程
       在 exec 前只能调异步信号安全函数）；代数沿一条 fork 链要 2^32 层才回绕；Windows 后端的函数全是 `constexpr`、永不被调用。
105. `sing_temp`、`metafunctions.h`、`defs.h`、`iochannel_defs.h`、`iov2_export.h`（F，探针在 `.review/tmp/F/`）：
     - `sing_temp.h` 的 `init` 计数与退出逻辑：首个 `init` 构造、最后一个走钩子（`exchange` 保证一次）或析构置空；退出期间别的线程继续用
       带钩子的单例、非主线程 `std::exit`、退出期间新来的 `init`，ASan/UBSan/TSan 都干净。库内 7 个使用者都登记了钩子。
     - 五个静态数据成员的链接一致性（`readelf`）：header-only 默认编译 g++ 下全是 `STB_GNU_UNIQUE`、clang 下是弱对象，`-O2 -flto` 的 g++ 下
       全是普通 GLOBAL，`-fvisibility-ms-compat` 下全是 LOCAL；任何配置下都不会一部分合并、一部分私有（条目 39 的分家已不存在）。
     - 条目 51 的 Linux 一半补成可复跑的矩阵（`dl/run.sh`）：g++、clang × 6 组编译开关 × plain / ASan+UBSan × 钩子有无 × 主程序三种 ×
       两个插件各 `RTLD_LOCAL`/`RTLD_GLOBAL`，共 528 例，plain 全过；20 例失败全是 `g++ -flto` + ASan（LTO 后符号不再 UNIQUE，ASan 把同一
       地址的多次全局注册报成 ODR 违规；LSan 报带钩子单例在被卸载插件里"泄漏"，钩子语义即不析构），不是本库缺陷。
     - `metafunctions.h` 全部元函数的边界类型（约 75 条 static_assert，三库与 `-fshort-wchar`）与注释一致；`defs.h` 的
       `IOV2_HAS_CHRONO_TZDB` 在三库的取值与 tzdb 实际可用一致；`iov2_export.h` 的宏两种模式下一致。

### 真机核实（2026-12-09，探针分支 `probe/r5-realmachine`）

run 48446727399（第一批）、48447167977（问题 5 定形），分支用完已删、运行记录保留；探针在 `.review/tmp/realmachine/<代号>/`。

- `B/`：cl 19.52、19.44 × `/MT`、`/MD`、`/MTd`、`/MDd` 编译通过、`bad=0`。第三轮"`stamp_input_iterator` 约束偏序在 cl.exe 上是否二义"
  了结：不二义（本机阳性对照：去掉约束报二义、把 `iterator_concept` 固定为双向则断言失败）。
- `C/`：问题 3（条目 94）在 cl.exe 上复现（28 次丢光），修复版 0 次。
- `D/e42/`：两种 Windows × `/MT`、`/MD` `failures=0`；裸 CRT 复合名 131 字符终止、130 不终止；`2d4fc6e9^` 头文件 IOv2 的 ≥131 用例 6 例全部
  0xC0000409，对照有效。第三轮条目 42（长值）的真机一半了结。
- `D/b_fuzz/`：CRT 读回串经复合名解析器往返（IOv2 承重的性质）：Server 2025 4566 条、Server 2022 4287 条全部 `rt_ok comp_ok`；复合名拒绝的
  只有空值（条目 42 已知）。第三轮"UCRT 复合名解析器的第二种形状"由此改成可运行的性质，了结；UCRT 源码逐一核对仍做不了（xwin 不带
  源码）。但同一探针的单类别设置在真机上有 11–12 条终止进程，即问题 5（条目 93），不在复合名解析器里，在更前面。
- `D/time_cp/`：问题 2（条目 92）确认，触发面比 Wine 宽。`D/mac_errno/`：D S-2 转为无问题（条目 103）。`E/`：macOS 上问题 1 不挂（条目 91）。
- 前几轮待办的其余几项：第三轮 `defs.h:87`（LLVM 24）未到期，行号与内容未变；FreeBSD libthr 不在支持平台；第二轮 quc 窄复合名仍属设计
  决定，Wine 11 已能复现"CRT 报出读不回的窄名字"（`.review/tmp/D/p6_quc.cpp`），CRT 自己也读不回，IOv2 干净地抛 `io_error`；第二轮
  io / facet 层两项与宽字符接口不在本轮范围，仍有效。

### 与旧条目的出入

审查时核对了各条目引用的代码，多数一致；出入如下，按条目记，不改原文（行号会随代码漂移，以当前代码为准）。

- 条目 69 说条件"与 MSVC 的 `_Nothrow_compare` 同口径"不准，已就地更正（见条目 94）。
- 条目 80 的 `prefix_tree.h:474–482`（逐个 `putbackc`）现在在 `:494–502`，`:199`（`max` 加括号）现在在 `:218`；条目 86 的 channel 版
  `max_match`（`:404`）现在 :404 是 `steppable_back` 版的回退循环，channel 版的 @note 在 `:421–424`（中）、`:439–444`（英）。条目 81 的
  ichannel 特化 `stamp_input_iterator(std::default_sentinel_t)` 从 `:433` 移到 `:460`。
- 条目 48、60 与第三轮「未覆盖」说的"第三特化"指 9e1a5c87 加入的 `steppable_back` 特化，它在当前文件里按出现次序是第二个，第三个是
  ichannel 特化。
- 条目 53 说节点大小 96 B → 104 B：`e3d88ed8` 只改了移动赋值、未增减成员，应无变化（未实测 sizeof）。
- 条目 61 说"Wine 只装了 68 个代码页，只出 10001"：Wine 上 LC_TIME 也拒 50220、52936、55000、57006，与真机上"其余四类接受"不同，属 Wine
  未装这些代码页，不矛盾。
- 第二轮「未覆盖」的方法提示说 quc 用户缺省"只能在真机上用 `Set-Culture` 造"：用户缺省一项仍如此，但"CRT 报出读不回的窄名字"这一
  场景在 Wine 11 上已能复现（Wine 的 NLS 把 quc 英文名写作 `Kʼicheʼ`，`.review/tmp/D/p1_explore.cpp`、`p6_quc.cpp`）。
- 条目 44 说"prepare 记下 `getpid()`、进程号不同即子进程"，已由条目 71 改为"有标记页时看标记，否则看进程号"，条目 71 已写明。
- 仓库只有 header-only 与共享库两种模式（`CMakeLists.txt` 只有 `IOV2_BUILD_SHARED`），没有静态库模式；审查简报里另有两处误述（把条目
  78、79 当作 lru 的条目，lru 相关的是 12、17–19、31、52、54、68–70、85），审查员已自行纠正，不影响结论。

## 第六轮（2026-12-12，基于 `d305b01c`）：`common/`

六名审查员分文件并行，方法同第五轮（简报要点见本清单末「方法提示」），代号接着第五轮往下排（G–L）。确认问题 6 条、存疑 2 条
（其一只涉及文档），真机又引出 1 条。报告（仓库根目录 `issues.md`）与各审查员记录、探针（`.review/`）都已逐项并入本节，2026-12-13
随后删除；本节与各条目里引用的 `.review/` 路径只是当时的出处，探针按条目的描述重写。各项去向：`lru_cache` 的问题 1 即 G-2 见
条目 106，问题 5 即 G-1 见条目 107，存疑 G-S1 见条目 108，G 的无问题结论见条目 109；fork 后端的问题 2 即 K-1 见条目 110，存疑 K D-1
见条目 111，K 的无问题结论见条目 112；clocale 的问题 3 即 J-1 见条目 113，问题 4 即 J-2 见条目 114，J 的无问题结论见条目 115；
`stamp_input_iterator` 的问题 6 即 H-1 见条目 117，H 的无问题结论见条目 118；I、L 的无问题结论见条目 119、120。需要真机的各项于
2026-12-13 跑完（见本节「真机核实」），由此引出的问题 7（J-3）见条目 116。

| 代号 | 文件 | 结果 |
|---|---|---|
| G | `lru_cache.h`、`copyable_atomic.h` | 确认 2（条目 106、107）、存疑 1（条目 108） |
| H | `stamp_input_iterator.h` | 确认 1（条目 117）、存疑 0 |
| I | `prefix_tree.h` | 确认 0、存疑 0（条目 119） |
| J | `clocale_wrapper.h` + `platform/{,posix/,windows/}clocale_backend.h` | 确认 2（条目 113、114）、存疑 0；真机核实另得 1（条目 116） |
| K | `copyable_mutex.h` + `platform/{,posix/,windows/}fork_backend.h` | 确认 1（条目 110）、存疑 1（只涉及文档，条目 111） |
| L | `sing_temp.h`、`metafunctions.h`、`defs.h`、`iochannel_defs.h`、`iov2_export.h` | 确认 0、存疑 0（条目 120） |

### 已修复

106. **`lru_cache` 替换已有键时，`std::swap` 的临时量在 `splice` 之前析构，值的析构重入缓存即释放后使用**（问题 1，G-2，`d305b01c`
     引入的回归）：条目 99 把替换改成 `TV held(std::move(value)); swap(l_it->second, held);` 再 `splice`，想让旧值只在 `held` 里、
     返回时析构。值类型没有自己的 `swap` 时走 `std::swap` 的通用实现，其临时量 `tmp` 在 `swap` 返回前析构，这时 `splice` 还没做；
     `tmp` 是旧值移动或拷贝出来的（只有拷贝操作的类型里就是完整副本），它的析构若像旧值一样 `put` 别的键，就在内层驱逐、释放
     `l_it`，外层随后对已释放的节点 `splice`。审查探针 `.review/tmp/G/g2_swap_temp.cpp`（另有 `-DCOPY_ONLY`）：三库 ASan 报
     heap-use-after-free，MSVC `/MTd` 调试迭代器断言；`d305b01c^` 干净。条目 99 的两条用例用 `shared_ptr` 作值，它有专门的 `swap`，测不出。
     - 审查员推荐的方案 a（新值另建节点、旧节点 `splice` 进局部链表）会让 `get()` 返回的指针在替换后悬空，违反 @warning"只在驱逐时
       失效"的承诺（`.review/tmp/G/coord/ptr_stable.cpp`，ASan UAF），弃用。方案 b（先 `splice` 再 `swap`）只缩小窗口，用户自己的 ADL
       `swap` 内部顺序不可知。
     - 改为在程序层面查出重入：缓存加一个成员 `m_busy`，由私有的 RAII 类 `busy_scope` 在 `get`、`put`、`try_put` 的入口置位、返回时
       复位；入口发现已置位，抛 `std::logic_error`，什么也不改。这样替换可以回到就地赋值：`put` 命中时先把新值移进局部的
       `std::optional<TV> fresh`，`splice` 到表头，把旧值移进局部的 `old`，再 `l_it->second = std::move(*fresh)`；`fresh`、`old`
       与驱逐用的 `evicted` 都声明在守卫之前，所以在守卫复位之后才析构，旧值、被驱逐的值析构时调用缓存是允许的、也是安全的。
       节点不换，`get()` 的指针在替换后仍有效。赋值抛出时值处于赋值留下的状态（文档写明）。
     - 移动构造、移动赋值、析构用 `busy_scope` 的 `std::nothrow` 重载（及析构函数里的同一检查）：发现已置位即 `std::terminate`。
       这些操作在多数标准库上是 `noexcept`，异常本来就会终止；MSVC 的移动构造不是，统一成终止，各平台行为一致。析构函数最后把
       `m_busy` 置位，析构中途被析构的项调用缓存也终止。
     - 因此不能重入的情形由"文档约定、违者未定义"变为"查出来、抛异常或终止"：键与值的拷贝、移动、赋值，哈希，`==`，驱逐时键的
       析构（条目 108），插入失败回滚时新项的析构，以及缓存析构、移动期间的调用。类说明（中 `lru_cache.h:47–52`、英 `:81–90`）按此
       改写；`get`、`put`、`try_put` 的文档加 `@throw std::logic_error`。
     - 新成员改变了 `lru_cache` 的布局，共享库模式下导出的 `s_ori_facet_buf` 随之变化，CHANGELOG「变更」的"共享库模式不兼容"一条补了说明。
     - 用例：`LruCache.ReplacingAValueKeepsItsPointerValid`、`PuttingAnItemsOwnValueBackKeepsIt`（挡住方案 a 一类的改法，改前改后都通过）；
       `LruCacheReentry.AReplacedValueWithoutASwapMayPutIntoTheCacheAsItIsDestroyed`（值只有拷贝操作、析构按 tag 重入，容量 1 替换后
       放入 100）；`LruCacheBusy.ACallFromTheHashIsRefused`、`ACallFromACopyOfTheValueIsRefused`（插入与替换两条路径）；
       `LruCacheBusyDeathTest.AnItemCallingTheCacheAsTheCacheIsDestroyedEndsTheProcess`。死亡测试设了终止处理函数，打印标记后
       `fflush`，以免把旧代码的 ASan 崩溃当成通过；Wine 下 UCRT 缓冲重定向的 stderr、`abort()` 不刷，故须 `fflush`。有 `<unistd.h>`
       的平台上随后 exec `false` 结束子进程，不 `abort()`：CI 的 Valgrind memcheck 在进程结束时查泄漏，把 `terminate` 时仍在途的
       `std::logic_error`（异常对象与消息串）报成 possibly lost，两条死亡测试共 8 处，ctest 照常通过而那一步失败（PR #636 首轮 CI）；
       exec 不做退出检查，同 `test_copyable_mutex.cpp` 第 8 节的子进程。exec 失败时仍 `abort()`；Windows 只走 `abort()`。
       `HEAD` 的头文件：第三条 UAF，两条 `LruCacheBusy` 与死亡测试失败；改后全过。
     - 审查探针复跑：`g2_swap_temp`（两种变体）干净；`ptr_stable` 正常；`g8_self_destroy` 三种模式正常；`g4_reentry_fuzz` 容量 1、2、3、9
       `bad=0`。clang-tidy 23（CI 的检查集）查 `lru_cache.h` 与改前相同：`reserve_limit` 一行的 `bugprone-signed-bitwise` 与三条源自测试键
       `ThrowingKey` 的 `performance-unnecessary-value-param`；测试里自定义析构的 `tagged_value`、`hooked_value` 加了注明原因的 NOLINT。
107. **MSVC STL：hash 结果有不抛的隐式转换、可能抛的 `explicit operator size_t` 时，`lru_cache` 不预留，rehash 中途抛出清空缓存**（问题 5，
     G-1）：`reserve_if_hash_may_throw` 的 hash 一项只查调用与复制初始化的转换，MSVC 14.44 的 `_Nothrow_hash`（`xhash:117–118`）与
     `_Uhash_compare::operator()`（`:141–143`）做的是 `static_cast<size_t>`，直接初始化，explicit 的那个胜出。审查探针
     `.review/tmp/G/g1_hash_explicit.cpp`，clang-cl `/MT` + Wine：`throws=10 runs-losing-keys=8`；三个 Linux 标准库 `throws=0`。
     - 这是同一判断第五次补漏（条目 54 只看调用，69 漏 `==` 结果的转换，94 漏 `==` 的复制初始化，97 漏 hash 结果的转换，本条漏 hash 的
       直接初始化）。逐家核对依赖 noexcept 的分支后：真正影响 `lru_cache` 的只有 MSVC `_Forced_rehash` 的 `_Clear_guard`（另三处
       `_Clear_guard` 只在分配器不等的赋值里）；它求值的用户表达式是 `static_cast<size_t>(hasher(k))` 与 `std::equal_to<TK>{}(a, b)`
       （`xutility:603–605`，`return a == b;` 复制初始化成 `bool`）。libstdc++ rehash 不调用户代码、不清表，hash 调用 `noexcept` 而转换会抛
       时在 `_M_bucket_index` 里终止（条目 97 已记）；libc++ 没有依赖 noexcept 的分支。补上这一项后判断与 14.44 一致，但仍是在模仿 STL 内部。
     - 改为不再判断：Capacity ≤ `reserve_limit`（2^16）的缓存一律在表空时预留（`reserve_if_hash_may_throw` 改名 `reserve_while_empty`）。
       实测（`.review/tmp/fix1/bk.cpp`）预留的表装满后的桶数在三库上都不多于逐步扩容到满的：容量 16 / 4096 / 65536 时，libstdc++ 逐步
       29 / 5087 / 85229、预留 17 / 4349 / 67307；libc++ 23 / 6421 / 102877 对 16 / 4096 / 65536；MSVC 64 / 4096 / 65536 对 16 / 4096 / 65536。
       预留只是提前占用，代价落在从不装满的缓存上，容量 65536 时至多约 1 MiB（MSVC 每桶两个指针）；首次插入多一个 `bad_alloc` 抛出点，
       在改动任何东西之前。顺带：容量内的缓存三库上都不再 rehash。容量 > 2^16 的行为不变，@note 的例外照旧。
     - 考虑过、没做：在 `lru_cache` 里 `static_assert` 掉"hash 调用 `noexcept`、转换可能抛"的键（libstdc++ 上它让标准库终止）。这类键违反
       Cpp17Hash，但在 libc++、MSVC 上能用；维持条目 97 不收紧的决定。
     - 用例：`LruCacheFaultInjection.AnExplicitHashConversionThrowingInARehashLosesNoKey`（新键 `ExplicitHashConvThrowingKey`，两条
       `static_assert` 确认复制初始化不抛、`static_cast` 可能抛）；`LruCache.ACacheWithinTheLimitNeverRehashes`（容量 256、hash 与 `==` 都
       `noexcept` 的键插 1024 次，任一次 put 的 hash 调用 ≤ 16）。改前的头文件：libstdc++ 上后者失败（一次 put 算了 132 次 hash），
       MSVC（Wine）两条都失败；改后全过。`g1_hash_explicit` 在 Wine 上 `runs-losing-keys=0`。条目 54、68、69、94、97 的判断随之删除，
       它们的用例与 `static_assert` 不改、照常通过。
108. **驱逐时哈希表里那份键在 `erase` 中析构，键的析构重入缓存即 `erase(end())`**（存疑 G-S1）：条目 99 的类说明写"被驱逐的**项**析构时
     可以调用本缓存"，可只推迟了链表里那份的析构；表里的键拷贝在 `evict_lru` 的 `m_cache_map.erase(m_it)` 中析构，这时重入 `put`，内层
     驱逐选中外层刚从表中删掉的节点，`find` 得 `end()`。审查探针 `.review/tmp/G/g3_key_dtor.cpp`：g++、libc++ UBSan 报空指针成员访问。
     存疑是因为"项"字面上含键，条目 99 的论证与用例却只针对值。条目 106 的守卫已把它变成确定的终止：重入在守卫期间，抛
     `std::logic_error`，逃出析构函数，`std::terminate`（同一探针复跑即如此）。类说明改为只承诺"被驱逐的值、替换下来的旧值"可以调用，
     并写明驱逐时键的析构、回滚时新项的析构调用缓存则进程终止。`extract` 推迟键析构的方案因此不需要。链表里那份键随 `evicted` 在守卫
     复位后析构，重入是安全的，文档未承诺，属从严。析构声明 `noexcept(false)` 的键，异常从标准库容器的 `erase` 中途传出，按
     [res.on.functions] 本属未定义，缓存管不了。用例 `LruCacheBusyDeathTest.AKeyCallingTheCacheAsItIsEvictedEndsTheProcess`（键
     `calling_key`；与条目 106 的死亡测试共用终止处理函数 `say_terminate_on_terminate()`）：`HEAD` 的头文件上失败（崩溃、无标记），改后通过。
     - 条目 106–108 的验证：`LruCache*` 用例 clang 23、g++ 16 ASan/UBSan 下 35 条通过、1 条跳过（libstdc++ 上条目 97 的一条），clang 23 +
       libc++ 23 下 36 条通过，clang-cl + xwin `/MT` + Wine 下 36 条通过；clang 23 ASan/UBSan 构建下 `common` 144 条通过、26 条跳过（其余平台的用例与条目 97 的一条），整树 `ctest` 69 项通过。clang-tidy 在新增测试代码上
       无告警（`ExplicitHashConvThrowingKey` 必须隐式的 `operator int` 加注明原因的 NOLINT）。
110. **Linux（glibc）：header-only 插件被 `dlclose` 时另一线程正在 `fork`，IOv2 的 atfork 回调执行到已解除映射的插件代码，宿主 SIGSEGV**
     （问题 2，K-1）：条目 95 与类注释说"glibc 先注销插件的回调、再解除映射，回调不会碰到已解除映射的页"，Linux 因此不钉住模块。可 glibc
     2.44 的 `fork` 在调用每个回调之前释放 `atfork_lock`，`dlclose` 注销回调时不等正在执行的回调，这一保证只对注销之后才开始的 `fork`
     成立。IOv2 header-only 让每个包含流头文件的模块隐式登记回调，用户没写过 `pthread_atfork`；prepare 回调在第一次 fork 时调
     `madvise(MADV_WIPEONFORK)`，要拿 mmap 写锁，把窗口拉长成一次阻塞的系统调用。受影响的是有自己一份 fork 记录、因而卸得掉的插件
     （clang 编、`-fvisibility=hidden`、`-fno-gnu-unique`，即条目 95 针对的那类）；g++ 默认可见性的插件因 `STB_GNU_UNIQUE` 本来卸不掉，
     共享库模式、macOS 本来就钉住，musl 从不卸载。审查探针 `.review/tmp/K/p3/`（`stress2.cpp` 一线程循环 `dlopen`/`dlclose`，两线程
     循环 `fork`）：五种插件配置 2 秒 8/8 崩溃，`06ecb083^` 同样 8/8（不是条目 95 的回归），不登记回调的插件 0/8，只有空回调的普通插件
     5 秒 5/8（glibc 的通病）；崩溃点 `pc-base=0x14c9`，即 prepare 回调里 `call madvise@plt` 之后那条指令，取指失败。
     - 三个方案：只改文档（写明卸载含 IOv2 的模块时不得有别的线程 fork）；把建标记页挪到登记时（突变实测 3/8，只降低发生率）；钉住。
       在模块的静态析构里等也不行：`fork` 线程释放 `atfork_lock` 之后、进入 prepare 回调之前，`forking` 计数还是 0，析构看不到它。
       选了钉住，Linux 与 macOS 一致。代价是这类插件不再可卸载：`dlclose` 后仍在内存里，再以同一路径 `dlopen` 得到的仍是这一份。
       这是 Linux/macOS 上 C++ 插件的常态（g++ 默认的 `STB_GNU_UNIQUE`、OpenSSL 1.1 起默认钉住 libcrypto、GLib 的
       `g_module_make_resident`、CPython 从不卸载扩展模块），真要热重载的宿主一般本来就换文件名重新载入，钉住后它们只多占旧版本的内存。
     - 实现：`posix/fork_backend.h` 新增 glibc 版 `pin_image_of`：`dladdr1(…, RTLD_DL_LINKMAP)` 取 `link_map::l_name`（主程序为空，跳过；
       不用 `dladdr` 的名字，那是 `argv[0]`），再 `dlopen(name, RTLD_LAZY | RTLD_NOLOAD | RTLD_NODELETE)`，失败清 `dlerror()`。条件只是
       `__GLIBC__`，两种模式共用：header-only 由 `register_fork_handlers` 在 `pthread_atfork` 之前对三个回调各调一次（与 macOS 同一处），
       共享库模式的 `pin_module_of`（`src/iov2_objects.cpp`）在 glibc 上改为调用它，原先的同一段逻辑删去；消费者模块的头文件里有它却不调用，
       不生成代码。`dladdr1`、`RTLD_NOLOAD`、`RTLD_NODELETE` 是 GNU 扩展，g++ 与 clang++ 编译 C++ 时预定义 `_GNU_SOURCE`，在用户的
       `_POSIX_C_SOURCE` 下也看得见（实测）。glibc 2.34 以前它们在 libdl：头文件模式的 CMake 目标加接口依赖 `$<$<PLATFORM_ID:Linux>:dl>`
       （写字面 `dl` 与生成器表达式而非 `CMAKE_DL_LIBS`：头文件包不分架构，在使用处求值），`iov2.pc` 在 Linux 上带 `-ldl`；考虑过弱引用
       （拿不到就不钉、静态链接不拉进 `dlopen`），因会把同一编译单元里用户自己的引用也变成弱引用、忘了 `-ldl` 时运行才出错而不选。
       musl 从不卸载模块、也没有 `dladdr1`，不钉。
     - 连带改动：`copyable_mutex.h` 的两段注释（fork 记录、`copyable_mutex_fork_watch`）、`platform/fork_backend.h` 的说明（同时修了
       条目 111）、`iov2_export.h` 的用法说明、README 中英两处（Linux 要 `-ldl`，模块载入后不可卸载、热重载须换文件名）、CHANGELOG
       「变更」加一条，「修复」里条目 95 那一条改写为本条（两者都未发布，标记页的改动并入），macOS 那条末尾"Linux 不受影响"改正。
       条目 95 的存储（标记页在 fork 记录里）保留：它的理由"插件卸载时页随之解除映射"没了，但退回单独 `mmap` 要恢复 CAS 与
       `drop_fork_mark`，代码并不更少；注释改为"页属于模块，不另占进程级的页"。
     - 用例：`ForkUnload.AForkAfterAPluginIsUnloadedGivesAHealthyChild` 在 glibc 上改为断言 `dlclose` 后插件仍驻留（与 macOS 合并）；
       `AnUnloadedPluginLeavesNoForkMarkPageBehind` 失去前提，缩为 `APluginsForkMarkPageIsInItsOwnImage`（只查 fork 记录与标记页在插件
       自己的映像里）。测试插件仍以 `-fno-gnu-unique` 编译，使驻留只能归因于钉住。
     - 验证（本机，glibc 2.44）：`stress2` 对 main 的头文件 5/5 崩溃（三次 `pc-base=0x14c9`），改后 5/5 正常（每次约 250 万次载入卸载、
       1.1–1.3 万次 fork，`badkids=0`），g++ 与 clang++ 编的插件都如此，插件在 `-D_POSIX_C_SOURCE=200809L` 下编译通过；`test_common_fork_unload`
       在 clang ASan/UBSan 与 g++ release 下 2 条通过、2 条跳过（macOS 专用）；clang-tidy 23 查改动的头文件 0 条（回调转 `const void*` 的
       三处 `reinterpret_cast` 原只在 macOS 编译，现加注明原因的 NOLINT）；`iov2_objects.cpp` 两个编译器语法检查通过。整树与各平台交给
       PR 的 CI。
111. **`platform/fork_backend.h` 的后端接口说明与代码不符**（存疑 K D-1，只涉及文档）：仍写着 `06ecb083` 已删除的 `drop_fork_mark(page)`
     与无参的 `make_fork_mark()`，也没提后端必须提供的 `fork_mark_storage`，照着写新后端会编译失败。随条目 110 改为"三个函数与一个类型"，
     写明 `fork_mark_storage` 与 `make_fork_mark(storage)`。
113. **Windows：后端保存的 LC_ALL 读回名只在刚解析过它的线程里可靠，拷贝、`clocale_user`、`ctype_name()` 重建在别的线程里失败或悄悄
     切到另一个 locale；per-thread 线程处在这种 locale 时构造抛 `bad_alloc`、守卫把线程留在别处**（问题 3，J-1）。审查员把它看成"带逗号的
     读回名 CRT 自己不认"，真机探针（分支 `probe/fixpoint`，运行 49129686264、49129938297、49130187908，windows-latest 与 2022 ×
     `/MT`、`/MD` 结果相同；探针与输出在 `.review/tmp/J/fixpoint/`）查出根因更宽：
     - **UCRT 的名字缓存**：`_wsetlocale` 按线程记着上一次解析的输入名及其读回名，再交进其中任一个时不重新解析。设 `"C"` 不冲掉它，设另一个
       有名字的 locale（如 `"en-US"`）才冲掉。此前所有"读回名能往返"的验证（第五轮 `D/b_fuzz`、本轮审查员 Wine 上的"3192 个全部往返"、
       条目 93 的"走现有退路"）都在刚解析过的同一线程里做，被缓存骗过；这是这类问题一再出现的原因。第一次真机运行没冲缓存，也全部"往返"。
     - 冲掉缓存后，系统 locale 里 11 个读回名不是不动点：4 个不合白名单语法（`Dutch_Bonaire, Sint Eustatius and Saba.1252`、
       `English_St Helena, Ascension, Tristan da Cunha.1252`，来自 `English_SHN`、`Dutch_BES` 及其全名写法）；7 个合语法，其中
       `ZZZ_NGA` → `Edo_Nigeria.1252`、`ZZZ_TZA` → `Asu_Tanzania.utf8` 新线程直接拒绝，`ZZZ_TGO` → `Ewe_Togo.utf8` 在新线程解析成
       英文数据的另一个 locale（悄悄换数据），`ESN_ESP`、`MNN_MNG`、`ZHH_HKG`、`Ewe_Togo` 只差中性/具体 NLS 名或自造 NLS 名的
       `-`/`_`，数据不变。IOv2（main）上前四个构造成功、拷贝/`clocale_user`/按 `ctype_name()` 重建在新线程里全抛，`ZZZ_TGO` 拷贝"成功"
       而数据换成英文。`Set-Culture en-SH` 后 `""` 同样得逗号名。
     - **借鉴**：PostgreSQL `src/port/win32setlocale.c` 用双向别名表（2011 年起，不做往返验证）；libc++ `__locale_guard` 保存宽 LC_ALL
       读回名（PR #160479，不查恢复）；CPython 按读回串恢复。都没有处理缓存。BCP-47 名后只能接 `.utf8`/`.utf-8`（真机上 `bcp47.<cp>` 约
       520 个里只接受 14–15 个，与 CPython issue 37945 中 Eryk Sun 的说法一致），所以 BCP-47 写法只表达得了 ANSI 默认代码页与 UTF-8。
     - **修法**（只改 `platform/windows/clocale_backend.h`）：
       - "同一个 locale"的判据 `clocale_identity`：五个类别的 NLS 名（`___lc_locale_name_func`，`-` 与 `_` 视为相同，因 `Ewe_Togo` 的自造名
         两种都出现）加 `LC_CTYPE`、`LC_COLLATE` 的代码页；`clocale_is` 比较。
       - `clocale_forget`（设 `"en-US"`）冲缓存。构造时解析调用方的名字之前、复合名逐类别设置之前、`clocale_native_name` 解析 `""` 之前
         都先冲，同一个名字在哪个线程里构造都得到同一个 locale（新用例 `ANameBuildsTheSameLocaleWhateverTheThreadLastParsed`）。
       - `clocale_settle`：冲缓存后依次交回候选名，取第一个得到同一 locale 的。`all_name` 的候选是 CRT 读回名、调用方的名字、BCP-47 写法
         （`clocale_bcp47_spelling`：各类别 NLS 名，代码页为 UTF-8 时加 `.utf8`，为该 NLS 名的 ANSI 默认代码页（`GetLocaleInfoEx`
         `LOCALE_IDEFAULTANSICODEPAGE`）时不加，其余表达不了；各类别相同时为单名，否则拼复合名）；都不行构造抛 `io_error`。另存
         `all_read_back` 与 `id`，`clocale_switch_to` 核对读回名与 `clocale_is`，不成时冲缓存再试一次。真机上前述名字分别落到 `en-SH`、
         `nl-BQ`、`bin`、`asa.utf8`、`ee-TG.utf8`。
       - per-thread 线程的恢复 `clocale_put_back`：原名 → 冲缓存后原名 → BCP-47 写法（此后线程报出的名字是它）。三步都不成的残留：名字
         只在本线程收得回、代码页又非 ANSI 默认或 UTF-8（如用户自设 `English_SHN.850`；Wine 上无 ANSI 代码页的 locale 一律得 936）。
         为此调用线程已在 per-thread 模式时，先在新起的线程上（缓存为空）跑一遍 `clocale_put_back` 看结果（`clocale_can_put_back`，每线程记
         最近 8 个答案）：构造、拷贝、`clocale_native_name` 只在能按原名原样恢复时在本线程做，否则改在新线程上做
         （`clocale_run_untouched`、`clocale_on_own_thread`），调用线程一个字不动；`clocale_user` 只要恢复得了就照做，恢复不了时在改动
         线程之前抛 `io_error`。此后恢复不完整只出自 CRT 内部分配失败。代价：这类线程上第一次遇到某个 locale 要起一次线程，持有加载器锁时
         （`DllMain`、DLL 的静态初始化）会死锁，文档写明。
       - 全局模式的线程不再保存、恢复名字（`clocale_saved` 只在原为 per-thread 时填 `name`、`id`）：回到全局模式即跟随全局 locale。
     - **行为变化**（CHANGELOG「修复」一条）：用缩写设置 locale 的 per-thread 线程经 `clocale_user` 后可能报 BCP-47 名（`ESN_ESP` 的线程
       由 `Spanish_Spain.1252` 变为 `es-ES`，数据不变）；`clocale_user` 对上述残留抛 `io_error`（此前悄悄把线程改坏）。
     - 用例：`ALocaleReadBackUnderANameOnlyItsThreadTakesSwitchesAnyThread`（新线程里比对守卫下的小数点、货币符号、`strftime` 星期月份与
       参照，拷贝加守卫，按 `ctype_name()` 重建）、`ANameBuildsTheSameLocaleWhateverTheThreadLastParsed`、
       `APerThreadLocaleReadBackUnderANameOnlyItsThreadTakesIsPutBack`（含 `English_SHN.850`；构造、拷贝、`""` 之后线程名字与数据不变，
       `clocale_user` 后数据不变或抛 `io_error` 且不变），名字取 `kNamesReadBackOddly`（真机与 Wine 的反例）。
     - 验证：clang-cl + xwin `/MT` + Wine 下 `test_common` 153 条通过，失败的只有已知的 4 条 Wine UTF-8 用例；Wine 上逐名探针：构造、拷贝后
       线程不变，`ZZZ_TZA`、`ZZZ_TGO`（936）的 `clocale_user` 抛 `io_error` 且线程不变，其余恢复。clang-tidy（CI 检查集）0 条。真机与整树交给
       PR 的 CI。
114. **Windows：`ctype_name()` 可能报出白名单语法拒绝的名字，交回本类构造即 `io_error`**（问题 4，J-2）：`clocale_readable_ctype_name` 只问
     CRT 读不读得回，不过条目 93 的 `clocale_simple_name_core`。Wine 11 上 `ZZZ_MMR` → `_Myanmar (Burma).936`、`ZZZ_NPL`、`ZZZ_SYR`；真机上
     的逗号名在冲缓存后也属此类（条目 113）。随条目 113 改写为 `clocale_pick_ctype_name`：候选（LC_CTYPE 读回名、调用方的名字、LC_CTYPE 的
     BCP-47 写法）须纯 ASCII 且 `clocale_simple_name_core(c) == c`，再经 `clocale_settle(LC_CTYPE, …)` 冲缓存验证；都不成退回窄读回名（非
     ASCII 且代码页非默认的名字，文档写明的已知例外）。用例为条目 113 的第一条（按 `ctype_name()` 重建）。
116. **Windows：名字含非 ASCII 字符、LC_CTYPE 代码页非默认 ANSI 与 UTF-8 的 locale，`ctype_name()` 报出交不回的名字，ISCII 下报空串、交回即
     得用户缺省 locale**（问题 7，J-3，第六轮真机核实中由 `flags0` 引出；`main` 上即有）：条目 114 的三个候选在这里都不成（前两个含 `å`，
     BCP-47 名只能接 `.utf8`），退回的窄 `setlocale(LC_CTYPE, nullptr)` 在 850 下把 `å` 转丢（`Norwegian Bokml_Norway.850`，交回抛
     `io_error`），在 ISCII 57002–57011 下返回空指针（`ctype_name()` 为 `""`，交回得 en-US、cp 1252，不报错）。真机探针 `iscii_name.cpp`
     （分支 `probe/r6-realmachine`，运行 49136298440，windows-latest/2022 × `/MT`、`/MD` 一致）；Wine 上 ISCII 不可用，只复现 `.850`。
     - 修法：加第四个候选，CRT 的三字母缩写写法 `clocale_abbreviated_spelling`（`GetLocaleInfoEx` 的 `LOCALE_SABBREVLANGNAME` 与
       `LOCALE_SABBREVCTRYNAME`，加 `.<ctype_cp>`，UTF-8 时 `.utf8`），一定是 ASCII、可带任意代码页；同样经 `clocale_settle` 冲缓存后核对。
       窄查询的退路删去：四个候选都不成时 `clocale_pick_ctype_name` 返回空，`clocale_create` 拒绝构造。`ctype_name()` 文档的例外随之删去。
       `clocale_native_name` 的空结果仍报 `"C"`（`""` 的代码页是 ANSI 默认的，BCP-47 写法总能表达，未见）。
     - 用例 `ANonAsciiNameOfAnotherCodePageIsReportedByItsAbbreviation`（`.850` 与 `.57002`，在 `"C"` 线程里构造，CRT 不接受的代码页跳过；
       报出名非空、ASCII，在 `"C"`、1252、932 线程里交回得同一 LC_CTYPE 代码页与 NLS 名）。Wine 上通过（只有 `.850`）。
     - 真机（运行 49136788630，修后头文件，四配置一致）：`.57002`、`.57003`、`.850` 分别报 `NOR_NOR.57002`、`NOR_NOR.57003`、`NOR_NOR.850`，
       交回得原代码页（850 时 NLS 名 `nb`）；`Hindi_India.57002`、`Norwegian Bokmål_Norway.1252` 报出名与修前相同（原名、`nb`）。
117. **`stamp_input_iterator` 与哨兵比较的 `operator==` 模板经 ADL 进入"以 stamp 为模板实参的类型"的比较，约束求值递归到自身，硬编译错误**
     （问题 6，H-1，自 `cd1e232e`/条目 14 起即有）：三个特化里写法相同，`template <typename TSent> requires (!same_as<TSent, stamp> &&
     sentinel_for<TSent, TIter>) friend bool operator==(const stamp&, const TSent&)`。隐藏友元对任何以 `stamp<I>` 为模板实参的类型 X 都经 ADL
     可见；比较 `x == y` 时 `TSent` 推成 X，要先求 `sentinel_for<X, I>`，其中 `i == x` 的反转候选又是这个友元，同一约束依赖自身，g++、clang
     报硬错误（`<concepts>:326` "depends on itself"）。`std::vector<W>` 的 `push_back`、range-for、`std::find`，`reverse_iterator<W>` 的 `==`
     与 `ranges::distance`，`optional<W>` 的 `==` 都编译不过；库内只把 stamp 当局部变量用（`timeio.h`），自身不触发，但条目 87 与 CHANGELOG
     承诺调用方可以把双向 stamp 传给 `timeio::get`。审查探针 `.review/tmp/H/m1.cpp`、`m2.cpp`、`m3*.cpp`、`coord/h1.cpp`。真机（第六轮
     「真机核实」）：cl.exe 前端不触发，clang-cl 触发。
     - 审查员的方案是让第一个形参也参与推导、把 `same_as<TSelf, stamp>` 放在约束最前面短路。改用成员函数：
       `template <typename TSent> requires (同上) bool operator==(const TSent& s) const { return m_internal == s; }`。成员函数不经 ADL 查找，只在
       stamp 本身作操作数时是候选，根本不进入别的类型的比较；`哨兵 == stamp` 由 C++20 的反转候选照样找到。标准库的
       `std::basic_const_iterator` 遇到同一递归，LWG 3769（2023-02 进入工作草案）的解决也是把 `operator==` 改成成员。成员不对左操作数做
       隐式转换，与文档"哨兵不先转换成本类"一致；ichannel 特化唯一的隐式转换（自 `default_sentinel_t`）本就由这个模板精确匹配。
     - 本机：审查探针在两种修法下于 g++ 16、clang 23（libstdc++、libc++ 23）、clang-cl（MSVC STL，Wine）上都编译通过，`h1_adl_probe`
       `bad=0`（`m3b.cpp` 自身第 25 行有语法错误，任何头文件下都编译失败，不计）。
     - 用例 `StampInputIterator.AContainerOrAdaptorOfWrappersCompiles`：双向特化（`int*`）上 `vector` 的 `push_back`、range-for、`std::find`，
       `reverse_iterator` 的 `==`、`ranges::distance`，`optional` 的 `!=`，以及 `equality_comparable` 的 `static_assert`（vector 迭代器、
       `reverse_iterator`、`move_iterator`、`optional`）与哨兵两侧比较；`steppable_back` 特化与 ichannel 特化上 `vector` 的 `push_back`、
       range-for 与哨兵比较，ichannel 特化另加 `optional`。`origin/main` 的头文件上 g++、clang 都编译失败（16、11 处错误），改后 21 条通过。
     - 验证：g++、clang 下 `test_stamp_input_iterator` 21 条、`test_prefix_tree` 27 条通过；clang-release 构建 `test_facet_timeio` 130 条、
       `test_common` 145 条通过；clang-cl + xwin `/MT` + Wine 下 `StampInputIterator*`、`PrefixTree*` 48 条通过。clang-tidy（CI 检查集）与改前
       相同，只有 ichannel 特化里非 `explicit` 构造函数那一条已有的 `cppcoreguidelines-explicit-constructor`。

### 确认无误

以下行号以 `d305b01c` 为准；"三库"同第五轮。

109. `lru_cache`、`copyable_atomic`（G，探针在 `.review/tmp/G/`）：
     - 条目 99 的重入组合：值类型自带 `swap` 时，驱逐、替换后析构时重入，嵌套 3 层，约 26 万次组合（`g4_reentry_fuzz.cpp`），三库
       ASan/UBSan 干净、计数一致。条目 106 改后复跑同样干净。
     - `d305b01c` 之后插入路径的异常安全（`key == key` 检查、`evicted.emplace()`、按迭代器登记与回滚）：第五轮的故障注入模糊测试
       （`g5_fault_fuzz.cpp`）在 HEAD 上三库 `fail=0`；MSVC 上清空只出现在容量 65537，属 @note 的例外。
     - 容量边界与 NaN（条目 98）：容量 1、`reserve_limit` 两侧、NaN 键不缓存，实测与注释一致。
     - 缓存在 `put` 途中被自己的值销毁（值持有缓存属主的最后一个引用）：当前代码安全，`d305b01c` 之前的头文件 UAF（`g8_self_destroy.cpp`）。
       条目 106 之后，被驱逐的值与旧值在守卫复位之后才析构，此时销毁缓存不触发终止，复跑三种模式仍正常。
     - 移动操作的 `noexcept` 在三库上与条件一致（`g7_move_noexcept.cpp`）。
     - `copyable_atomic.h` 自第五轮未改动，条目 102 的结论仍成立。
112. `copyable_mutex` 与 fork 后端（K，探针在 `.review/tmp/K/`）：
     - 条目 91 的修法：6 种 std 互斥量 × 子进程、孙进程、早登记回调 3 个析构位置 × libstdc++、libc++，ASan/UBSan 全过；修前头文件在
       libc++ 上挂住 27 例，包括此前没跑过的 `recursive_timed_mutex`、`shared_timed_mutex`。
     - 条目 95 的插件卸载场景：子进程卸载持锁插件、两个插件各一页、卸载后页不再映射、重新载入后状态全新，五种配置全过（条目 110 之前；
       之后 glibc 上插件不再卸载）。
     - TSan：父进程里 fork 进行中的析构与加锁，libstdc++、libc++ 两种构建都没有报告。
     - musl、静态链接、gold：podman 的 alpine 与 fedora 容器里，musl 动态、非 PIE、`-static`、`-static-pie`、gold，以及 glibc 的
       `-static`、gold 全部通过，标记页都是匿名映射；gold + `-static`（alpine）与 glibc `-static-pie` 链接失败，属工具链问题。
     - gVisor 的 `MADV_WIPEONFORK`：用 seccomp 模拟"接受但不清零"，只有早登记回调里的加锁和析构会挂住；gVisor 主干源码对它返回
       EINVAL，走安全的退路，不报。
115. clocale 包装器与后端（J，探针在 `.review/tmp/J/`）：
     - 白名单 `clocale_simple_name_core`（`windows/clocale_backend.h:271–299`）与 `clocale_code_page_of`（`:233–253`）：与按注释独立写出的参照
       实现差分 fuzz，12 万 + 6 万个名字（长度 0/1/边界、嵌入 NUL、非 ASCII、多个 `.`/`,`/`@`、BCP-47 后缀等），ASan/UBSan 干净；三个变异
       阳性对照都被检出。
     - 复合名逐类别入口与 `clocale_create` 整体：mock CRT 随机拼复合名，mock 遇真机终止形状即 abort，fuzz 中一次都没触发。
     - 条目 92 的 `time_cp` 三个分支（`:488–505`）：读码加 mock，三支都正确（条目 113 之后加了"有 `time_bcp47` 才做"的前提，三支不变）。
     - POSIX（glibc）后端：4460 个名字（892 个已装 locale 及其变形）加 386 个环境变量用例，g++ 与 clang 都跑，`bad=0`。
     - `clocale_widen_name` 遇到要求 dwFlags=0 的代码页（`:347–369`）：Wine 上这些代码页都不能作 LC_CTYPE；即使真机上可以，后果也只是拒绝
       一个 CRT 本来也不认的名字，不构成缺陷。
118. `stamp_input_iterator`（H，探针在 `.review/tmp/H/`）：
     - `eef40d25` 的 `iterator_category`（`:162–166`）：26 种被包装迭代器在三库上 `bad=0`。类别从不强于包装器实际提供的运算；按类别分派的
       std 算法、ranges 算法以及修后副本上的 `reverse_iterator`，结果都与直接用原迭代器一致。
     - `eef40d25` 的有条件 noexcept（`:130`、`:137`）：5 种移动/拷贝组合下，包装器的各项 trait 与被包装者逐项相等；抛出时异常照常交出、
       状态不变，`vector` 增长时的强保证成立。修前头文件作阳性对照，能复现 `terminate`。
     - ichannel 特化的移动与自移动在 MSVC ASan（`/MT`、`/MD`、`/MTd`）下干净（第六轮「真机核实」）。
     - 第三轮的 cl.exe 约束偏序项：第五轮真机已了结，本轮复核了一遍。
119. `prefix_tree.h`（I，`fc7edb4a` 以来未改动）：
     - 条目 80 的遗留，channel 版 `max_match` 在压回途中抛出：在流级 `get_time("%Z")` 注入分配失败，逐个抛出点扫描。每个点都满足
       "eofbit 当且仅当没有剩余输入"，剩余输入是连续后缀。libstdc++ 74 个点 `bad=0`，ASan/UBSan/LSan 干净；libc++ 加
       `-fexperimental-library` 后同样 74 个点 `bad=0`（不加时 `IOV2_HAS_CHRONO_TZDB` 判为 0，`%Z` 走不到 `max_match`；审查员起初据此
       说"libc++ 上判 tzdb 为假"，是漏了这个开关）。MSVC STL 上流级路径不存在（UCRT 的 `std::tm` 没有 `tm_zone`，`io/traits/tm.h:107–110`
       取 `none` 档），改用 facet 层探针：Wine 上 `IOV2_HAS_CHRONO_TZDB` 取 0 时 2527 个点、取 1 时 4027 个点 `bad=0`，都覆盖了停在压回
       途中的点；压回途中 `m_read_buf` 扩容这一点 Wine 上没打到，真机打到（「真机核实」`p2_facet`）。压回能抛出的唯一来源是读缓冲区
       扩容：各转换器的 `switch_to_get` 在已处于输入方向时直接返回。
     - `add` 的边界（`:277–300`）：同键同值、同键异值、空键，在有符号与无符号 char、libc++ 上实测正确。
     - 非 ASCII 字节键：四种迭代器形态下值与返回位置正确，回退时 `saw_eof` 撤回、剩余字符顺序正确。
     - NaN 值再次 `add` 抛 "duplicate items"：符合 @throw 的契约；库内的树不用浮点值。
     - 附带：同一输入 `"EST5ED"` 配 `%Z`，libstdc++ 得 `state=0`、剩余 `"5ED"`，未加 `-fexperimental-library` 的 libc++ 得 strfail，
       即上面的 tzdb 判定所致，不是缺陷。
     - 条目 80、100 与第五轮「与旧条目的出入」所记行号（压回循环 `:494–502`、`max` 括号 `:218`、channel 版 @note `:421–424`/`:439–444`、
       `:95` 的 MSVC 注释、`:217–218` 上界）与 `d305b01c` 一致。
120. `sing_temp.h`、`metafunctions.h`、`defs.h`、`iochannel_defs.h`、`iov2_export.h`（L，`fc7edb4a` 以来都未改动）：
     - 共享库模式：实际构建 `libiov2.so`（另加 `-DIOV2_INSTALL=OFF`，不影响库目标）。`copyable_mutex_fork_state` 唯一导出，GLOBAL DEFAULT，
       位于 .bss，4096 对齐；`sing_temp` 的 9 组静态量都是 LOCAL，与 @warning 写明的设计一致。主程序、libiov2.so、dlopen 插件三方一起跑，
       48 种配置（g++/clang、PIE 与否、可见性开关、`RTLD_LOCAL`/`GLOBAL`、bfd/lld、ASan）都通过，三方是同一个对象、同一份 fork 状态。
       多数配置下 `fork_state` 经 COPY 重定位进主程序，仍是 4096 对齐，标记页照常建立（x86_64；arm64 的 64 KiB 对齐见「本清单未覆盖的范围」）。
     - `iov2_export.h`：clang-cl `/MD`、`/MDd` 下导出与导入的名字逐字一致；`/MT` 下命中 `:210` 的 `#error`，有意为之（共享库模式要求每个
       模块都用动态 CRT）。
     - `sing_temp`：单例析构后再 init 会重建，构造时抛异常会 abort，ASan/UBSan 干净。条目 105 引用的行号（`:333`、`:358`、`:389`、`:393`、
       `:419`、`:437–440`）与当前一致。
     - `defs.h:87` 的行号与内容不变，LLVM 24 那一项未到期。MSVC 上 `IOV2_HAS_CHRONO_TZDB=1` 时 `locate_zone` 能否使用：Wine 是桩，真机能用
       （「真机核实」`p2_facet`）。

### 真机核实（2026-12-13，探针分支 `probe/r6-realmachine`）

头文件取 PR #638 的 `97bbfc43`（`iscii_name` 另在条目 116 的修法上复跑）；运行 49135681088（全部）、49136065051（`flags0` 修正后）、
49136298440 与 49136788630（`iscii_name` 修前、修后）。Windows 项在 windows-latest（Server 2025）与 windows-2022 上、`/MT` 与 `/MD` 各一次，
结果逐项相同。

- H `p1_move.cpp`（`/fsanitize=address`，`/MT`、`/MD`、`/MTd`）：`bad=0`，无 ASan 报告。第五轮起"MSVC ASan 复跑"一项了结。
- H `h1_adl_probe.cpp`：cl.exe 编译仓库头文件**通过**，不触发 H-1 的约束自递归（g++、clang、clang-cl 都触发）；修后副本在 cl.exe 上通过、
  `bad=0`。H-1 已修（条目 117，改为成员函数而非该修后副本的写法）。
- J `grammar6.cpp`（seed 11，每类 5 万）：all、time、collate、monetary、numeric、ctype 六类 × 4 配置都 `terminating names 0`，`FALSE-REJECT` 0，
  四个已知终止形状照常 `0xC0000409`（阳性对照）。条目 93 的白名单在单类别入口与各长度区间上成立。
- J `time_cp9.cpp`：九个代码页 LC_TIME 都接受，`time_cp` 都等于该代码页；55001–55004 CRT `strftime` 输出为空而 IOv2 非空，属 CRT 自身行为。
- J `flags0.cpp`：真机上 ISCII 57002–57011（57006 除外）能作 LC_CTYPE（Wine 不能）；这种线程里非 ASCII 窄名字 CRT 返回失败、IOv2 抛
  `io_error`，都不终止；65001 下 CRT 终止而 IOv2 抛 `io_error`。窄 `setlocale(LC_CTYPE, ".57002")` 返回 NULL 却已把线程改成 57002
  （IOv2 只用宽版设置）。第一次运行的子进程用窄版设置，未测到 CRT/IOv2 即退出，改为宽版重跑。引出条目 116。
- K `run.sh`（`ubuntu-24.04-arm`，4K 页，glibc 2.39）：7 种主程序配置 `RESULT PASS mark=page fails=0`，64 KiB 存储按 65536 对齐、标记页为
  匿名映射、fork 后清零；4 种插件 `anonymous=50 kids_ok=50`，`unloaded=0` 为条目 110 之后的预期。
- I `p2_facet.cpp`（`IOV2_HAS_CHRONO_TZDB=1`）：真 Windows 的 tzdb 可用，`America/Argentina/Buenos_Aire` 有 29 个抛出点停在压回途中，8 个输入
  4093 点 `bad=0`。条目 80 在 MSVC 上的扩容点与"MSVC 上 `locate_zone` 能否使用"两项了结。

### 与旧条目的出入

- 条目 97 说修法"与条目 94 对称"，实际只对称了一半，方向也相反：条目 94 在 `==` 一侧两种转换都查了，条目 97 在 hash 一侧只查了
  复制初始化（条目 107；判断现已整个删去）。
- 条目 99 说"被驱逐的项与替换下来的旧值析构时可以调用本缓存"：哈希表里的键拷贝仍在 `erase` 中析构（条目 108），替换路径经
  `std::swap` 在 `splice` 前就析构了旧值的副本（条目 106）。现行的说法以条目 106 为准。
- 第五轮 C.md 记的 `reserve_if_hash_may_throw 316–325`、`evict_lru 332–336`、`roll_back_insert 343–348`，在 `d305b01c` 是
  `:358–371`、`:382–389`、`:396–401`；条目 106、107 之后是 `reserve_while_empty :406–413`、`evict_lru :426`、`roll_back_insert :440`。
- 条目 95 与类注释说"回调不会碰到已解除映射的页"，只对注销之后才开始的 `fork` 成立（条目 110；现已改为钉住，说法随之删去）。
  条目 104 引用的 `copyable_mutex.h:86–103`、`fork_backend.h:143–170` 指 `mmap` 版，已被 `06ecb083` 作废，在 `d305b01c` 对应
  `copyable_mutex.h:97–112`、`posix/fork_backend.h:144–186`。
- 条目 93 说"CRT 读回名全部合语法"，只是真机系统 locale 在同一线程里的统计：Wine 11 上有 3 个反例（条目 114），真机冲掉缓存后逗号名
  也不合（条目 113）；它把 St Helena 读回名只当作 `ctype_name()` 的问题，没看到 `all_name` 与 `clocale_saved::name`。它说读不回时
  "走现有退路"，那次验证同样被 UCRT 的名字缓存骗过。
- 第五轮「真机核实」`D/b_fuzz` 的"读回串往返"只覆盖复合读回串，且在同一线程里做；本轮审查员 Wine 上"3192 个候选名读回串全部能往返"
  也在同一线程里做，不能说明 Wine 上没有 J-1（条目 113 的残留在 Wine 上即可复现）。今后验证 Windows locale 名字的往返，须先冲缓存
  （设另一个有名字的 locale）或换新线程。
- 条目 61 末尾"`time_cp` 读不回时退回 `ctype_cp` 不变"，已被条目 92 改写，条目 92 已写明。
- `clocale_readable_ctype_name`（条目 93 等多处提到）已由条目 113/114 改为 `clocale_pick_ctype_name`；main（`a0947e8e`）上 J-1 所指的
  `res->all_name = all` 在 `:474`，`clocale_enter_thread_mode` 在 `:160`，`clocale_readable_ctype_name` 在 `:385`。
- `stamp_input_iterator.h` 的行号漂移（第六轮审查时，`d305b01c`）：条目 81 与第五轮「出入」说 ichannel 特化的
  `stamp_input_iterator(std::default_sentinel_t)` 在 `:460`，当时在 `:470`；`issues-r5.md` B 节说 steppable_back 特化在 `:340–409`、
  ichannel 特化在 `:451`，当时是 `:350–419`、`:461`；条目 101 的推导指引在 `:572–576`，当时在 `:582–586`。条目 117 加了文档注释，
  其后各行再下移约 14 行。

---

## 第七轮（2026-12-13，基于 `e7f53943`）：`common/`

六名审查员分文件并行，方法同第五、六轮（简报要点见本清单末「方法提示」），代号接着第六轮往下排（M–R）。确认问题 2 条、存疑 7 条
（R-S3 处理时并入问题 1，余 6 条）。报告（仓库根目录 `issues.md`）与各审查员记录、探针（`.review/`）随处理逐项并入本节：问题 1（R-1）
为条目 121，问题 2（P-1）为条目 122，其余 6 条存疑（M-S1、M-S2、Q-S1、Q-S2、R-S1、R-S2）合并为条目 123，确认无误的见条目 124–129。报告、审查员记录与探针都已并入，
`issues.md` 与 `.review/` 已于 2026-12-14 删除（条目中引用的 `.review/tmp/…` 探针随之不存）。本轮新产生的
待办已先写进本清单末「本清单未覆盖的范围」，标「（七）」。

| 代号 | 文件 | 结果 |
|---|---|---|
| M | `lru_cache.h`、`copyable_atomic.h` | 确认 0、存疑 2（条目 123） |
| N | `stamp_input_iterator.h` | 确认 0、存疑 0 |
| O | `prefix_tree.h` | 确认 0、存疑 0 |
| P | `clocale_wrapper.h` + `platform/{,posix/,windows/}{clocale,env}_backend.h` | 确认 1（问题 2，条目 122）、存疑 0 |
| Q | `copyable_mutex.h` + `platform/{,posix/,windows/}fork_backend.h` | 确认 0、存疑 2（条目 123，只改文档） |
| R | `sing_temp.h`、`metafunctions.h`、`defs.h`、`iochannel_defs.h`、`iov2_export.h` | 确认 1（问题 1，条目 121）、存疑 3（R-S3 并入条目 121，R-S1、R-S2 为条目 123） |

### 已修复

121. **`sing_temp` 的 `T()` 或无钩子时的 `~T()` 里构造 `T::init`：前者解引用空指针，后者二次析构或无限递归；改为不支持、违约即
     `abort()`**（问题 1，R-1，连同存疑 R-S3；自 `sing_temp` 有引用计数起即有）：
     - 析构中：最后一个 init 析构时计数已归零，随即调用 `~T()`，`s_instance` 要到 `~T()` 之后才置空。`~T()` 的调用链里构造的 init
       `fetch_add` 得 0、见单例非空而早退；它析构时 `fetch_sub` 得 1、又无钩子，于是对同一对象再调一次 `~T()`。钩子分支有
       `s_hook_ran.exchange` 挡住同类重入（条目 3、29），无钩子分支没有。
     - 构造中：外层 init 已把计数加到 1，`T()` 返回前 `s_instance` 为空；`T()` 里构造的 init 早退，`get()` 解引用空指针。
     - 这种调用多半是间接的，"用前先钉住单例"的辅助函数就是 init 注释推荐的块作用域用法；注释没有排除它，`get()` 还承诺"不存在尚未
       构造或已析构的返回值"。库内 7 个使用者都登记了钩子（条目 105），构造函数也不回调自身，库自身触发不到。
     - 审查探针 `.review/tmp/R/p3_dtor_reentry.cpp`、`p4_ctor_reentry.cpp`：析构中，g++、clang 报 heap-use-after-free，clang + libc++
       报 double-free，每次 `~T()` 都走到时栈溢出，Wine `/MT` 上 `dtor=2` 不报错；构造中，三种 Linux 构建的 UBSan 都报
       `sing_temp.h:271: reference binding to null pointer`。
     - 定性：维护者决定不支持在单例自身的构造与析构中使用它（构造中尚无单例可给，析构中单例的生命期正在结束），要修的是注释没写明、
       违约时是静默的内存错误。审查员的方案 A（`s_destroying` 标志放行内层 init）等于支持析构中使用自身，不采用；先置空再析构则会让
       内层 init 在旧对象析构完之前于同一块存储上构造新对象，也不行。
     - 改法：`init()` 由现有状态区分两种违约，各自 `std::abort()`，与 `T()` 抛出时的处理一致，不新增静态成员，`~init()` 不改：
       `fetch_add` 得非 0 而 `s_instance` 为空，是 `T()` 执行期间；得 0、`s_instance` 非空且无钩子，是无钩子的 `~T()` 执行期间。
       合法情形的组合都与之不同：钩子执行后再来的 init（得 0、非空、有钩子）只增计数，析构完成后再来的 init（得 0、空）重建，单例存活时
       的 init（非 0、非空）只增计数。曾考虑在 `T()`、`~T()` 前后置位一个标志，因现有状态已能区分而放弃。另一线程在 `T()` 期间建 init
       （并发首次构造，本就在 init 的 @warning 之外）原为空引用，现在也落到 abort。init 的类说明加一条 @warning 写明限制。
     - 用例 `SingTempDeathTest.AnInitMadeInTheSingletonsDestructorEndsTheProcess`、`…ConstructorEndsTheProcess`：子进程装 SIGABRT 处理函数，
       先打印 `sing_temp test: abort` 再 exec `false`（照 `191c05d9`，valgrind 不对 exec 结束的子进程做泄漏检查），把本库的 abort 与别的
       崩溃区分开。析构那条只在第一次 `~T()` 里经辅助函数建 init，修前不递归、二次析构后正常退出，即"failed to die"；构造那条取了
       `pin.get()` 即丢弃，修前非 UBSan 构建不崩溃（第一版把地址存进一个从不读取的静态量，clang 23 的 `-Wunused-but-set-global` 在
       `-Werror` 下报错，`7fe93881` 改正）。修前头文件上（g++ ASan/UBSan）两条都失败：析构那条 failed to die，构造那条子进程死于
       UBSan 报告、没有标记。
     - 验证：gcc-release 整树编译通过（`-Werror`），`ctest -L common` 4 个测试程序通过；clang-sanitizer 下 `ctest -L common` 4 个测试程序
       通过；valgrind（`--leak-check=full --trace-children=yes`）下 `SingTemp*` 9 条通过、无报告；clang-cl + xwin `/MT` + Wine 下
       `test_common` 157 条通过，失败的只有已知的 4 条 Wine UTF-8 用例。审查探针 `p3`、`p4` 在 g++、clang ASan/UBSan 下都在内层 `init()`
       处 abort，无 sanitizer 报告。
122. **Windows：`clocale_settle` 以 `"en-US"` 冲缓存后只凭 `clocale_is` 认定候选，构造途中 CRT 分配失败时"构造成功"一个在别的线程切不过去、
     也复制不了的 wrapper**（问题 2，P-1，`32a71a47`/条目 113 引入）：
     - 条目 113 的 `clocale_settle`：`clocale_forget(LC_ALL)`（五类设成 `"en-US"`）冲缓存，交候选，以 `clocale_is(id, category)` 认定；
       `id` 读自构造时的第一次设置。第一次设置中途 CRT 内部分配失败，某个类别的 NLS 名留空而名字与读回都正常（条目 72 那类），`id`
       便是残缺的。目标名字含 `en-US` 类别（`"en-US"`，或复合名里某类别为 `en-US`）时，冲缓存设的 `"en-US"` 与候选同名，Wine 下的静态
       UCRT 不重建该类别，残缺状态通过 `clocale_is`，构造成功；别的线程按名字建出完整的 locale，永远对不上 `id`，`clocale_switch_to`
       恒 false，此后每次 `clocale_user`、每次复制都抛 `io_error`。条目 113 之前同样情形只是"locale 可能不完整"，wrapper 还能用。
       mock UCRT 上另有一种触发（按条目 61 的部分设置建模）：没设上的类别停在冲缓存的 `en-US`，恰与目标一致，读回的复合名被存进
       `all_read_back`；只在 mock 上成立。
     - 为什么条目 113 没测出来：它的验证（Wine 下 `test_common`、逐名探针、真机 CI）都是正常路径，新加的 `clocale_settle`、`clocale_forget`
       没做分配失败注入；条目 72–75 的注入针对更早的代码，113 之后没重跑。仓库的 `test/common/alloc_failure` 只替换全局 `operator new`，
       碰不到 UCRT 内部的 `_malloc_base`，clocale 后端的失败路径在仓库里没有自动化覆盖（见「方法提示」）。
     - 改法：冲缓存之后、交候选之前设 `"C"`（`if (!clocale_forget(LC_ALL) || _wsetlocale(LC_ALL, L"C") == nullptr) throw std::bad_alloc();`）。
       `"C"` 不经名字缓存，冲缓存的效果不变；它不是任何候选的名字，候选必定重设每个类别，残缺的 `id` 被识破；设置中途失败而没设上的
       类别停在 `"C"`，任何有名字的 locale 都不与它相同。`clocale_put_back` 第三步（BCP-47 替身，不比读回名）同形，交替身前也设 `"C"`。
       `clocale_forget` 的其它调用点（本修复后的 `:327` 即 `clocale_put_back` 第二步、`:371`、`:583`、`:897`、`:1076`）没改：它们是否有
       同样的盲点没有逐一分析，也没有针对性的注入，留作待办（见本清单末）。上面的注入探针会经过其中几处，没有打出问题。
     - 审查探针（`.review/tmp/P/`）：Wine 11 真 UCRT（clang-cl + xwin `/MT`，自定义 `_malloc_base`/`_calloc_base`/`_realloc_base` 顶替
       libucrt.lib 的同名目标文件，主线程第 n 次分配失败）`w_inject.cpp`；Linux 上原样编译真实后端的 mock UCRT（方法提示所述）`p2_inject.cpp`。
     - 修前修后对照：
       - Wine `w_inject`（构造成功而另一线程拷贝或切换失败即为坏点）：`en-US` 修前 `ok=132 thrown=17 broken=5`、修后 `ok=275 thrown=26
         broken=0`；某类别为 `en-US`、LC_CTYPE 为 `German_Germany.1252` 的复合名修前 4 个坏点、修后 0（`ok=169 thrown=185`）；
         `English_United States.1252` 修前修后都是 0（修后 `ok=535 thrown=165`）。
       - mock `p2_inject`（7 个名字 × 4 种调用线程状态 × 逐点注入）：g++、clang ASan/UBSan 下修前 `ok=1979 threw=517 bad=20`、修后
         `ok=2549 threw=583 wrong_success=0 silent_change=0 bad=0`，sanitizer 无报告。
       - Wine `w_inject2`（调用线程 per-thread，构造、复制、守卫、`clocale_native_name` 逐点注入；自身 locale `Japanese_Japan.932`、
         `ZZZ_MMR`、`English_SHN`，`main`/`other` 两种模式）：修后全部 `wrong=0 silent_change=0`。
     - 验证：clang-cl + xwin `/MT` + Wine 下 `test_common` 157 条通过，失败的只有已知的 4 条 Wine UTF-8 用例。修法依赖的"同名不重建"只在
       Wine 上见到；不论真机是否如此，设 `"C"` 之后候选必与当前名字不同，修法都成立。真机复核与是否把 mock 注入做成仓库用例见本清单末。
123. **`unordered_key` 收紧为哈希与 `==` 都 `noexcept`、结果就是 `size_t` 与 `bool`；`lru_cache` 删去为可抛哈希做的回滚清空，注明供库内部
     使用**（存疑 M-S2、R-S1、R-S2 合并处理，连同 M-S1、Q-S1、Q-S2 的文档）：
     - M-S2：MSVC STL 上 Capacity 大于 65536 的缓存，rehash 中哈希或比较抛出时 `_Forced_rehash` 的 `_Clear_guard` 清空整张表，
       `roll_back_insert` 跟着清空链表，被清掉的旧项在缓存仍忙时析构，它们对缓存的调用全被拒绝（审查探针 `.review/tmp/M/p4_msvc_clear_reentry.cpp`，
       Wine 上 `refused=8`）。调研时验证过把它们 splice 进 `evicted` 推迟析构的改法（Wine 上 `refused=8` → 0），代价是 MSVC 上每次插入
       多一次哨兵分配，且仍要为 MSVC 写专属用例。
     - R-S1：同一 `_Clear_guard` 让 `prefix_tree::add` 在用户 `CharT` 的哈希于 rehash 中抛出时清空整层子节点，此前加入的串丢失
       （`.review/tmp/R/p1_key_vs_stl.cpp`，Wine 上 401 次注入 8 次丢串）。
     - R-S2：概念比 Cpp17Hash 宽。哈希返回浮点时，三家标准库把越界值转成 `size_t` 都是未定义行为（clang UBSan 在 libstdc++
       `hashtable_policy.h:1102`、libc++ `unordered_map:658` 报出），推翻了条目 107"这类键在 libc++、MSVC 上能用"的理由；隐式转换会抛的
       结果在 libstdc++ 上经 `prefix_tree` 同样终止进程，条目 97 只记了 `lru_cache`。
     - 定性：维护者决定不再为可抛的哈希、`==` 做任何补救，改为在概念上要求它们 `noexcept`、结果分别就是 `std::size_t` 与 `bool`
       （`{ h(a) } noexcept -> std::same_as<std::size_t>`，`h` 为 `const std::hash<T>&`；`{ a == b } noexcept -> std::same_as<bool>`）。
       理由：`lru_cache` 只在库内部使用（`ori_facet_buf.h` 的两个缓存，键为 `std::string` 与 `detail::msg_key`，哈希 `noexcept`、`==` 默认），
       `prefix_tree` 只用于字符类型，收紧对库内无影响；而条目 97、105、106、107 与本轮 M-S2、R-S1、R-S2 一再说明，靠猜标准库在扩容时
       求值哪个表达式来决定预留或回滚，总有猜漏的键。收紧后 rehash 里没有能抛的用户代码，三家标准库的扩容只剩分配可能失败，且都在改动
       之前分配。条目 97、107 两度不收紧的决定（不比标准容器更严）就此推翻：哈希返回整数而非 `size_t` 的键也不再接受。
     - `lru_cache` 的改动：`roll_back_insert` 只剩撤下新项一步，内联进 `try_put`、`put` 的 `catch`；`try_put` @note 里 MSVC 清空的例外
       删去；`reserve_while_empty` 保留（预留不比扩到满时多占桶，且省去扩容时对每个键重新求哈希），注释改写为不再关乎正确性；
       `evict_lru` 注释改为只有 `evicted` 的构造可能抛出。类说明写明供库内部使用，哈希或 `==` 里调用缓存时拒绝的异常逃出 `noexcept`、
       进程终止。`prefix_tree` 只改 `@tparam CharT`；R-S1 不再可能发生，`add` 的注释不用补。
     - M-S1（只改文档并加用例）：值没有自己的移动操作时，`put` 替换中"移出"旧值只是拷贝，项里仍留着完整的旧值，若赋值在内部析构它
       （`std::optional` 赋 `nullopt`、`std::variant` 换备选项、copy-and-swap）而析构调用缓存，调用被拒绝、异常逃出析构函数、进程终止
       （`.review/tmp/M/p1_replace_wrapper.cpp`）。缓存分不出这样的值，类说明的 @note 写明值的移动须带走资源。用例
       `LruCacheBusyDeathTest.ACopyOnlyValueCallingTheCacheAsItIsReplacedEndsTheProcess`（`std::optional<tagged_value>` 换成 `nullopt`）把现状钉住。
     - Q-S1（只改文档）：经 glibc `dlmopen` 载入另一链接命名空间的模块，fork 回调登记在那个命名空间的 libc，宿主 fork 不执行，该模块里的
       `copyable_mutex` 在子进程里与裸用 `TMutex` 相同（`.review/tmp/Q/p1_pin/`，`dlmopen` 时 `child gen=0`、子进程卡住）。`copyable_mutex`
       类说明里与"登记失败""绕过回调的 fork"写在一起。
     - Q-S2（只改文档）：`a0947e8e` 之后 header-only 程序 `-static` 链接时 glibc 链接器对 `pin_image_of` 里的 `dlopen` 告警，
       `-Wl,--fatal-warnings` 即失败。在 fedora 容器（glibc-static）里用 g++、clang++ 复现：告警 1 条、加 `--fatal-warnings` 时 rc=1，程序运行
       正确（`child_ok=1`）。静态程序只有主程序、`l_name` 为空，运行时从不调用 `dlopen`。收窄到 `__PIC__ && !__PIE__` 会让 i386 上不带
       `-fPIC` 的共享库失去钉住，不采用；`pin_image_of` 的说明与 CHANGELOG 写明告警可忽略。
     - 第七轮「与笔记不符之处」里要改头文件的两处一并改了（只改注释）：`lru_cache` 类说明说调用期间移动缓存、缓存析构期间项调用缓存都
       "进程终止"，实测自移动赋值先判 `this == &val` 返回、什么也不改，析构期间项的调用抛 `logic_error`、在析构函数里接住就不终止，
       改为照实写；`pin_image_of` 与 CHANGELOG 把"`dlclose` 不等待进行中的 fork"写成 glibc 的一般行为，改为 2.36 起（Q 在容器里
       实测 2.31、2.35 上 0/5 崩溃，2.36、2.44 上 5/5）。
     - 用例：`test_lru_cache.cpp` 删去哈希、`==`、结果转换可抛的六种键及依赖它们的 11 条用例（rehash 不丢键、满时比较抛出回滚、大缓存
       rehash 清空后一致、哈希里调用缓存被拒绝），改为 `static_assert` 排除五种键（哈希可抛、`==` 可抛、`==` 结果非 `bool`、哈希结果为
       可转换的类类型、哈希返回 `double`）；新增 `ACopyThrowingWhileFullKeepsTheCapacity`（满时键的拷贝逐次抛出）、
       `LruCacheBusyDeathTest.ACallFromTheHashEndsTheProcess` 与上面 M-S1 那条；大容量用例改用 `int` 键。
     - CHANGELOG：「变更」记为源代码不兼容。
     - 验证（只编实例化 `lru_cache`、`prefix_tree` 的目标，其余改动只是注释）：gcc-release 的 `test_common` 140 条、`test_facet_timeio`
       130 条、`test_locale` 全部通过（`-Werror`）；`src/iov2_objects.cpp` 在 g++、clang++ 下 `-fsyntax-only -Werror` 通过；clang-sanitizer
       与 valgrind 下 `LruCache*:PrefixTree*` 55 条通过、无报告；clang-cl + xwin `/MT` + Wine 下三个目标编过，`test_common` 149 条通过、
       失败的只有已知的 4 条 Wine UTF-8 用例，`test_facet_timeio`、`test_locale` 的失败（28、63 条：`.UTF-8` locale 建不起来、Wine 的
       `__std_tzdb_*` 是桩）与 main 的头文件编出的程序逐条相同。

### 确认无误

以下行号以 `e7f53943` 为准；"三库"同第五轮，"四套工具链"为 g++、clang、clang + libc++ 23.1.6（都开 ASan/UBSan）与 clang-cl + MSVC STL
（Wine）。可抛哈希、`==` 的键在条目 123 之后已不满足 `unordered_key`，下面涉及它们的几项只作当时的记录。

124. `sing_temp`、`metafunctions`、`defs`、`iochannel_defs`、`iov2_export`（R，探针在 `.review/tmp/R/`）：
     - `IOV2_HAS_CHRONO_TZDB`（`defs.h:83–103`）与 `locate_zone` 实际能否使用一致：libstdc++ 新、旧 ABI，libc++ 加与不加
       `-fexperimental-library`（`p5_tzdb.cpp`）。
     - `iov2_export.h`：`a0947e8e` 只改了注释，宏分支与条目 120 的实测一致。`iochannel_defs.h` 未变，条目 24、80 仍成立。
     - `sing_temp` 的过度对齐：`alignas(4096)` 的 `T` 在四种构建上都按 4096 对齐（`p7_overaligned.cpp`）。
     - `==` 会抛的键：三库上 `unordered_map`、`lru_cache`、`prefix_tree` 的插入、查找都把异常交出，表不乱；MSVC 唯一的 terminate 路径
       是 `erase(key)`，库内不按键删除。libc++ 23.1.6 不依赖哈希或 `==` 是否 noexcept，三类键都不丢数据。
125. `prefix_tree`（O，探针在 `.review/tmp/O/`）：
     - 可抛键的异常安全（`p1_keys.cpp`）：7 种键（哈希、`==`、explicit 或隐式转 `size_t`、`==` 结果转 `bool`、拷贝、哈希与 `==` 都可抛）
       在三库上逐次注入，跑 `add`（含 rehash）、`max_match`、移动、自移动、swap：异常都正常交出，ASan/UBSan/LSan 与 CRT 泄漏检查无
       报告，移动类操作不调用用户代码。例外是隐式转 `size_t` 可抛的键在 libstdc++ 上 terminate（`prefix_tree.h:290` →
       `hashtable.h:815–817`），与条目 97 同源，并入 R-S2（条目 123）。
     - `%Z` → `max_match` 的路径真跑出来了（`p2_zone.cpp`）：char、wchar_t 共 32 个输入，libstdc++ 与 libc++ 输出逐字相同；clang 源码
       覆盖率证明执行了 channel 版的 `max_match`，包括 ASCII 守卫与压回循环 `:499`。
     - 边界（`p4_edges.cpp`）：960 例覆盖空键、最长匹配边界、输入在键中间或恰在键尾结束、自移动，5 种迭代器，三库 `bad=0`；两个突变
       作阳性对照得 `bad=146`、`bad=44`；协调人 g++ ASan/UBSan 复跑 `cases=960 bad=0`。
     - 条目 100 中只靠读码的结论（`p3_reason.cpp`）：值拷贝在 `out = node_ptr->val` 抛出时输入停在当前字符；树移动后指向根值的指针
       留在源对象，指向子节点值的随节点转移；向量构造的上界对 64、128 位 `TValue` 都不误报。noexcept 特征（`p5_traits.cpp`）与
       `:95` 的注释一致。
126. `stamp_input_iterator`（N，探针在 `.review/tmp/N/`）：
     - `3ca68bca`（与哨兵比较改为成员）无回归（`p1_cmp.cpp`，16 个 CASE 各自编译）：四种写法 `it==s`、`s==it`、`it!=s`、`s!=it`；
       哨兵为另一种 stamp、能转成 stamp 的类型、stamp 的派生类、`stamp<stamp<…>>`、自带无约束模板 `==` 的哨兵、被包装者同时有成员
       `==`/`!=`（P2468 配对）；放进 `optional`、`pair`、`tuple`、`variant`、`basic_const_iterator`、`move_iterator`、
       `reverse_iterator`、`common_iterator`、`ranges::subrange`/`find`/`distance`，三个特化都测。四套工具链 `bad=0`；8 个 CASE 修前
       编译失败、修后通过。唯一不通过的 stamp 在左的 `W == optional<W>`：clang 系报二义、g++ 编过，标准库的 `basic_const_iterator`
       在 clang 上完全一样（`p1b_bci.cpp -DLEFT`），是编译器在 CWG 1391 偏序上的分歧。
     - 条目 59、81，放回途中分配失败（`p2_rollback_oom.cpp`）：`rollback()`、`--`、`++` 逐次注入，四套工具链 `bad=0`；"先出记录再
       压回"的突变得 16 处 BAD；协调人复跑 `throws: rollback=8 --=8 ++=170 bad=0`。
     - 条目 58，回退后撤回 eof 报告（`p4_timeio.cpp`），经 `timeio::get` 的 `%EY`：输入 `"TE"` 时纪元格式全失败，通道原样剩 `"TE"`，
       `saw_eof` 为假；双向 stamp 配原始末尾迭代器、配 `counted_iterator` + `default_sentinel` 都对；单趟可后退迭代器的停点与多趟一致。
     - 条目 60：逐个 `--` 连退全部 63 步通过。条目 96，移动的 noexcept 与强保证（`p5_move.cpp`）：四套工具链 `bad=0`。
127. `lru_cache`、`copyable_atomic`（M，探针在 `.review/tmp/M/`）：
     - `edcc764b` 的重入守卫（`p2_busy_fuzz.cpp`）：在哈希、`==`、键和值的拷贝、移动、赋值各处随机回调缓存，115 万到 128 万次；被拒的
       调用都是抛异常、什么也不改，外层结果与参照 LRU 模型逐项一致，`m_busy` 不残留；四套工具链 ASan/UBSan 干净。
     - 类说明列出的终止路径全部实测会终止（`p3_terminate_paths.cpp`）；条目 108 只靠推理的"链表里那份键在守卫复位后析构，重入安全"
       实测成立。
     - 条目 107"容量 ≤ 2^16 预留后不再 rehash"（`p5_capscan.cpp`）：100 多个容量，三库成立；65537 作阳性对照确实扩容。
     - `edcc764b` 改写的替换、插入分支：故障注入叠加值析构时的重入，`bad=0`，守卫期间析构的只有被回滚的新项（`p6_fault_fuzz.cpp`、
       `p6b_classify.cpp`）。条目 106–108 的用例做成单文件 `p7_r106_108.cpp`：clang-cl `/MT`、`/MD` 在 Wine 上 PASS，修前
       （`edcc764b^`）g++ 上 4 条失败。
     - `copyable_atomic.h` 自 `fc7edb4a` 未改，条目 102 仍成立。
128. `clocale_wrapper` 与 env/clocale 后端（P，探针在 `.review/tmp/P/`）：
     - `32a71a47`、`0456727f` 的新路径（mock UCRT 原样编译真实后端）：`run_untouched`/自建线程、守卫恢复、8 项答案缓存的淘汰、缩写写法
       逐条走过，`bad=0`，ASan/UBSan/LSan 干净。
     - 条目 72–75：Wine `/MT` 真 UCRT 上注入复跑，per-thread 调用线程与工作移到自建线程两种情形 `wrong=0 silent_change=0`。
     - 条目 116 在 Wine 上的枚举：1184 个 locale 建成 101 个，`ctype_name()` 全为 ASCII，三种线程里交回得同一 LC_CTYPE，`bad=0`；另 5 个
       非 ANSI 代码页因缩写为通用 `ZZZ` 或解析为中性名被拒，属文档写明的拒绝。
     - Wine `/MD`（builtin ucrtbase）跑 `test_clocale_wrapper`：条目 113、114、116 的用例全部通过；另 5 条失败（`AnEbcdicCodePageIsNamedInAscii`
       退出码 3）属 builtin ucrtbase 与真 UCRT 的差异。
129. `copyable_mutex` 与 fork 后端（Q，探针在 `.review/tmp/Q/`）：
     - 条目 91 在 libc++ 23.1.6 上的修前修后对照：只把析构改回 `= default` 的副本在 `ALockTheChildDestroysWithoutTakingItDoesNotBlock`
       `:440` 失败两处（`shared_mutex`、`timed_mutex`）；修后 18 条全过，plain 与 ASan/UBSan 相同；仓库整树按 libc++ 构建
       `ctest -L common` 4/4。
     - K-1（条目 110）在各版本 glibc 上（修前头文件的压力探针，容器）：2.31、2.35 0/5 崩溃（`dlclose` 与 fork 串行化），2.36 与 2.44
       5/5；修后各版本 0/5。钉住在旧 glibc 上不必要但无害；2.31 上漏 `-ldl` 在链接期报错。
     - 条目 95 的探针重写（`mark_probe.cpp`、`plugin.cpp` + `unload_host.cpp`）：x86_64 的 fedora、alpine 容器里 g++/clang × PIE、
       非 PIE、`-static`、`-static-pie`、gold、lld、ASan 全部 `PASS mark=page`；插件四种配置 `kids_ok=50`、`unloaded=0`；"接受却不
       清零"的突变得 `FAIL fails=3`。
     - COPY 重定位后的 64 KiB 对齐：x86_64 上 bfd、gold、lld 都保住，`MADV_WIPEONFORK` 成功；aarch64 clang + lld 交叉链接（未运行）
       非 PIE 产生 `R_AARCH64_COPY`、地址 64 KiB 对齐，PIE 走 GOT。对齐保不住也只退回比较进程号。
     - 钉住的模块就是回调所在的模块：`LD_PRELOAD` 插桩 `__register_atfork`，21 种情形（`-fvisibility-inlines-hidden`、`-Bsymbolic`、
       宿主 `-rdynamic`、依赖库先初始化、`LD_PRELOAD`、`dlmopen`）全部 `INVARIANT-OK`。
     - `forking` 不下溢（条目 44 的前提，此前只是推理）：glibc 2.44、2.36 上约 2000 次 fork 与 4000 次登记交错，prepare 与 parent
       回调次数始终相等。条目 71 的 PID 命名空间用例在本机真跑（未跳过），libc++ 下也通过。musl 构建不引用 `dlopen`。

### 与旧条目的出入

- 「本清单未覆盖的范围」里为 libc++ CI 作业拟的命令：`cmake -S .` 配出的是库工程，应为 `-S test`；「方法提示」里的 libc++ 封装整树
  构建时撞上 `-Werror`，要加 `-Wno-unused-command-line-argument`（Q；该项已在本清单末改正）。
- 条目 110 与 `posix/fork_backend.h` 的注释把"`dlclose` 不等待进行中的 fork"写成 glibc 的一般行为，实测只自 2.36 起（2.31、2.35
  串行化）；注释已由条目 123 改正。公开检索指向 BZ#24595/27054 在 2022-05 的修复，提交号未读到（Q）。
- 条目 115 的四处行号、第六轮「与旧条目的出入」里的 `clocale_enter_thread_mode :160` 已失效，条目 114 的候选数（三个）现为四个（条目
  116 加了缩写）。`e7f53943` 上的行号见审查员 P 的记录第 7 节（P）。
- 条目 94、97、99 引用的 `lru_cache.h:307`、`:343` 已失效，`reserve_limit` 在 `e7f53943` 是 `:392`。类说明两处字面出入（调用期间的
  自移动赋值不终止；缓存析构期间项在 try/catch 里调用缓存不终止）已由条目 123 照实改写（M）。
- 条目 59 说 `rollback()` 放回途中抛出"只读码"，其实第四轮条目 81 已做过注入。`e7f53943` 上三处成员 `operator==` 在
  `stamp_input_iterator.h:241`、`:398`、`:547`，ichannel 特化的 `default_sentinel_t` 构造在 `:485`（N）。笔记引用的 `prefix_tree.h`
  行号与 `e7f53943` 全部一致（O）。
- 条目 120 写 `/MT` 下的 `#error` 在 `iov2_export.h:210`；`e7f53943` 上 `#if` 在 `:211`、`#error` 在 `:212`。
- `metafunctions.h` 不含 noexcept 谓词（条目 107 删除了 `lru_cache` 里的判断，`prefix_tree` 从未有过），第六轮待办里的"谓词对照"实际
  对照的是概念允许的键与三库内部 trait 之间的缝；条目 123 收紧概念后这道缝已不存在。

## 第八轮（2026-12-14，基于 `c13b223d`）：`common/`

四名审查员按文件分工、互不重叠，方法同第五至七轮（简报要点见本清单末「方法提示」），代号 A–D。确认问题 4 条、存疑 1 条。协调人在 Linux 上
（g++、clang++，ASan/UBSan）复跑了每条确认问题与存疑的探针，A 的三条用 mock UCRT，全部复现。A-1–A-3 是同一类问题，没有逐条打补丁，而是
改用 errno 判别 CRT 内部的分配失败，并做成仓库用例（条目 130，PR #643）。B-1 随后单独修复（条目 131）。D-S1 只补文档（条目 132）。确认无误的见条目 133–136。
报告（仓库根目录 `issues.md`）已全部处理并入本节；`.review/` 里的审查员记录与探针已于 2026-12-16 删除。
本轮新产生的待办在本清单末
「本清单未覆盖的范围」，标「（八）」。

| 代号 | 文件 | 结果 |
|---|---|---|
| A | `clocale_wrapper.h` + `platform/{posix,windows}/clocale_backend.h` | 确认 3（A-1–A-3，条目 130） |
| B | `lru_cache.h`、`metafunctions.h` | 确认 1（B-1，条目 131） |
| C | `prefix_tree.h`、`stamp_input_iterator.h` | 确认 0、存疑 0（B-1 也波及 `prefix_tree`，由协调人补测） |
| D | `copyable_mutex.h`、`copyable_atomic.h`、`sing_temp.h`、`defs.h`、`iochannel_defs.h`、`iov2_export.h`，fork/env 后端 | 存疑 1（D-S1，条目 132） |

### 已修复

130. **Windows：CRT 内部分配失败只凭 `_wsetlocale` 的返回值猜，几处猜错；改为看 errno，一律抛 `std::bad_alloc`**（问题 A-1、A-2、A-3，
     连同条目 72、113、122 同类的根因；PR #643）：
     - A-1：`clocale_native_name` 解析初始 locale 时分配失败，不抛异常，悄悄返回 `"C"`，整个进程的 facet 初始 locale 从用户缺省变成 `"C"`。
       有三条路：`""` 自身失败返回空指针被跳过；`""` 设上了但某类别 NLS 名留空，`clocale_settle` 识破残缺后全部候选失败；候选设置时的
       分配失败被当成拒绝。Wine `/MT` 用户缺省 en-US 时 `ok=545 bad=11`，全是 `got=C`；mock UCRT `part2 bad=7`。
     - A-2：per-thread 线程第一次问某个 locale 能否恢复时，帮手线程里的分配失败折成 `none`，被 `clocale_can_put_back` 缓存；内存恢复后该线程
       的 `clocale_user` 仍一直抛 `io_error`，错误信息说"locale 恢复不了"。Wine `w_cache.cpp` `SPAN=3` 时 `bad=2`；mock `part1 bad=6`。
     - A-3：per-thread 线程上构造、复制、`clocale_native_name` 时连续两次分配失败，`clocale_restore` 以 BCP-47 替身"恢复成功"，调用正常
       返回，线程名字却从 `Japanese_Japan.932` 变成 `ja`，违反"名字也原样不动"。条目 122 的 `w_inject2` 只做单点注入，没测到。
       Wine `w_ops.cpp` `SPAN=2` 时 `bad=2`；mock `m_ops.cpp` 3122 个注入点 `bad=54`。
     - 根因：`_wsetlocale` 只返回一个指针，分不清"拒绝"与"分配失败"；后者还可能返回非空，只建了一部分（某类别没切过去，或读回名正常、
       NLS 数据为空）。各函数只能各自猜，合约又承诺"任意分配失败序列下都不出错"，状态空间是指数级的，单点修干净还有两点、隔开的多点，
       所以每轮都能再找出几条。
     - 判据（实测）：UCRT 的 `_malloc_base` 失败时设 `errno = ENOMEM`，`_wsetlocale` 事后不清。完备：内部只要有一次分配失败，返回后
       `errno == ENOMEM`，不论返回空、部分建成还是完整建成；无误报：正常的成功或拒绝从不留下 `ENOMEM`。errno 是每线程的：8 个线程
       同时切换、只对一个注入，其余 7 个线程 381 万次调用读到 `ENOMEM` 0 次，被注入线程 6000 次全部读到（Wine）。

       | 环境 | 注入点（空 / 完整 / 部分） | 其中 errno ≠ ENOMEM | 不注入的调用 | 其中留下 ENOMEM / 其它 errno |
       |---|---|---|---|---|
       | Wine 11 + 静态 UCRT | 2064（203 / 5 / 1856） | 0 | 17788（1184 个 locale） | 0 / 0 |
       | windows-2022 `/MT`、`/MD` | 2064（203 / 5 / 1856） | 0 | 13108（872 个 locale） | 0 / 0 |
       | windows-2025 `/MT`、`/MD` | 2064（203 / 5 / 1856） | 0 | 13948（928 个 locale） | 0 / 0 |

       真机为探针分支 `probe/r8-errno` 的运行 49403756134（runner 的 culture 是 en-US；MSVC 14.44、14.52），11 种（名字, 类别）组合，
       每种从单次失败扫到连续 3 次失败。
     - 改法：
       - 整个后端只有 `clocale_crt_set` 调用 `_wsetlocale`：调用前清零 errno，见 `ENOMEM` 即抛 `std::bad_alloc`（查询返回空指针也抛），
         最后还回调用方的 errno。从此"空指针"只表示拒绝，"非空"只表示完整建成；各处的分配失败推断都删去（查询为空即抛、读回复合名
         即当分配失败、`!clocale_forget → throw` 等）。
       - 分配失败一律以异常传出：`clocale_put_back`、`clocale_switch_to`、`clocale_forget` 去掉 `noexcept`，`clocale_can_put_back` 只缓存关于
         locale 本身的答案（A-2）。守卫析构用 `noexcept` 的 `clocale_restore`：尽力恢复，遇分配失败再试一次。
       - 构造、复制、`clocale_native_name` 在调用线程上做完后（正常路径与 catch 路径），由 `clocale_put_back_or_throw(old, exact=true)` 要求按
         原名恢复，否则抛 `bad_alloc`（A-3）；`clocale_use` 失败时允许替身，与守卫的合约一致。
       - `clocale_forget` 改为设 `"en-US"` 冲名字缓存后再设 `"C"`，随后设的名字必定重建每个类别；条目 122 在 `clocale_settle` 与
         `clocale_put_back` 第三步各自加的 `"C"`、`clocale_native_name` 的复合名推断随之删去。条目 122 留下的"`clocale_forget` 其它调用点
         是否有同样盲点"由此一处覆盖（审查员 A 也逐处分析并注入过，无坏点，见条目 133）。
       - 文档：`clocale_wrapper.h` 构造、拷贝、`clocale_user` 的注记，后端文件头，CHANGELOG（修订未发布条目里"分配失败抛 `io_error`"的说法，
         中英「修复」各加一条）。`clocale_on_own_thread` 的注释写明：起来了的线程若分配不到 CRT 的每线程数据，CRT 结束进程，库拦不住。
     - 测不到的：分配失败发生在 Windows NLS API 内部（走系统堆、不经 UCRT）时 errno 不变，与修前相同。
     - 两点注入矩阵（Wine 11 + 静态 UCRT，导入表注入；任意两次失败 n1 < n2 ≤ n1+30 外加单点；目标 `en-US`、`English_United States.1252`，
       调用线程全局或 per-thread `Japanese_Japan.932`，构造、复制、守卫、`clocale_native_name`，14 组，每点一个新线程）：

       | 判据 | 修前 | 修后 |
       |---|---|---|
       | 运行次数 | 132,956 | 141,317 |
       | 未抛异常，调用线程名字或 identity 变了（A-3 类） | 262 | 0 |
       | `clocale_native_name` 未抛异常、结果错（A-1 类） | 1146 | 0 |
       | 构造成功，造出的对象在别的线程复制不了 | 2 | 0 |
       | 分配失败被报成 `io_error` | 10992 | 0 |

       "复制不了"是报告之外的新形态：`en-US`，构造，全局 (48, 65)、per-thread (42, 59)，之后在别的线程复制报
       "copying the locale failed during copy construction"，对象永久不可用。
     - 用例 `test/common/crt_alloc_failure/`（单独一个套件：导入表注入作用于整个进程）：
       - 注入：改写程序导入表的 `HeapAlloc`/`HeapReAlloc`（`/MD` 时连 `ucrtbase.dll`、`ucrtbased.dll` 的一起改），UCRT 自己的 `_malloc_base`
         照常设 errno。先自检注入下 `malloc` 返回空且 errno 为 `ENOMEM`，不成立（ASan 的分配器不经 UCRT）即跳过。
       - `UcrtErrno.*`：判据本身的两个方向，注入失败必得 `ENOMEM`；系统全部 locale 名加 `""`、`.utf8`、`.1252`、`.932` 后缀不注入时从不得。
       - `ClocaleCrtAllocFailure/*`：上面的矩阵，14 组，间隔取 `IOV2_TEST_CRT_ALLOC_WIDTH`（缺省 30）。只查合约许诺的：守卫或抛出后的恢复
         不查（再失败一次就可能停在部分切换的 locale 上，注记允许）。
       - `ClocaleCrtAllocFailureHelper/*`：只让库起的帮手线程分配失败，每点一个进程（`EXPECT_EXIT`；谓词只在父进程里记下退出码，子进程
         重跑测试函数到自己那次 `EXPECT_EXIT`），4 组。被 CRT 结束的只计数不判错。
       - MSVC STL 迭代器调试下两组共 18 项跳过：`std::string` 的 `noexcept` 构造函数要分配 container proxy，失败即 `abort()`，同
         `alloc_failure` 套件（真机首轮在 debug 预设上因此失败，`/MTd` 下的调用栈确认）。Linux、macOS 列出同样 20 项并跳过。
       - 反证：同一用例换回修前的后端，大量报"分配失败却抛 `io_error`"，两点 (132, 134) 处进程终止（退出码 3）。
     - 真机（探针运行 49418646413、49422580605，只跑 Windows 的 portability 矩阵；其余 69 个套件各预设都通过）：

       | 预设 | 新套件 | 耗时（宽度 30） |
       |---|---|---|
       | windows-msvc（cl.exe `/W4 /WX`，`/MD`） | 20 项通过，帮手线程每组 132 点、被 CRT 结束 0 次 | 约 4 分钟 |
       | windows-clang-cl | 20 项通过；用户缺省为 quc-Latn-GT 时也通过 | 约 3 分钟 |
       | windows-msvc-x86 | 20 项通过，帮手线程每组 131 点、被结束 0 次 | 约 4 分钟 |
       | windows-msvc-debug | 2 项通过，18 项因迭代器调试跳过 | 2 秒 |
       | windows-msvc-asan | 1 项通过，19 项因分配器不经 UCRT 跳过 | 2 秒 |

       各组注入点数与 Wine `/MT` 一致，只有 `NativeName` 两组略多（427/562 对 423/558）。Wine 上帮手线程第 1 次分配失败即结束进程
       （退出码 9），真机上没有，是 Wine 特有的；条目 122 待办里"`clocale_on_own_thread` 新线程分配失败即结束进程"的真机表现由此答复。
     - 验证：Wine 下仓库 clocale 用例修前修后相同（37 项通过，失败 4 项均为 Wine `.utf8` 已知问题）；Linux `gcc-release` `ctest -L common`
       通过；新套件 Wine 上 `/MT`、`/MD` 都通过（宽度 30 时 `/MT` 约 11 分钟）。
     - 定了不做的：mock UCRT（审查员 A 的 `.review/tmp/A/mock/`）不补 errno 模型、不做成 Linux 用例，真 UCRT 上的注入用例已取代它。

131. **`std::hash<K>` 的拷贝、移动可抛时，`lru_cache` 与 `prefix_tree` 移动中途抛出，表与链表或树脱节，之后的调用释放后使用**（问题 B-1）：
     - 位置（`c13b223d`）：`metafunctions.h:364–369` 的 `unordered_key` 只约束哈希的调用与 `==`，不约束 `std::hash<T>` 对象自身的特殊成员；
       `lru_cache.h:133–142`（移动构造，`:140` 先交换 map、`:141` 再交换 list）、`:146–157`（移动赋值，`:154`、`:155`）；`prefix_tree.h:122–133`
       （`node::operator=`）。
     - 机理：两个移动操作的 `noexcept` 条件为假，异常可以逃出；标准库的 `unordered_map` 在哈希器移动或交换抛出时状态不作保证（libstdc++
       先释放节点和桶再移动哈希器；libc++ 先交出桶；MSVC STL 抛出后目标为空），裸 `unordered_map` 自己就已损坏，所以只能把这类键挡在概念外。
       触发：`lru_cache` 移动赋值三库都会，移动构造只有 libc++；`prefix_tree` 移动赋值 libstdc++ 已实测。库内实例触发不到。
     - 后果：libstdc++ 上 `get` 报 heap-use-after-free（`lru_cache.h:219`）；libc++ 上 `evict_lru` 走到 `erase(end())`；MSVC `/MTd` 页错误，
       `/MT` 静默出错；`prefix_tree` 移动赋值后 `add` 报 heap-use-after-free（`prefix_tree.h:287`）。条目 12、17、18、102 都隐含"哈希器的拷贝、
       移动不抛"这一前提。
     - 改法：`unordered_key` 另外要求 `std::hash<T>` 的拷贝构造、移动构造、拷贝赋值、移动赋值与交换都不抛出，两个容器一并受保护，容器代码不动。
       概念的中英注释与 CHANGELOG 同步。
     - 用例：`test_lru_cache.cpp` 的概念 `static_assert` 组加五种键，各自只在上述一种操作上可抛，都被拒；五种都不抛的对照被接受。`prefix_tree`
       用的是同一个概念，不另加。
     - 验证：下面两个最小探针修前在 g++、clang++（ASan/UBSan）上都报 heap-use-after-free，修后都因不满足概念而编译不过。标准库 34 种哈希
       （字符与算术类型、枚举、指针、字符串、`path`、智能指针、`optional`、`variant`、`bitset`、`vector<bool>`、`error_code`、`thread::id` 等）在 g++、
       clang++、clang++ + libc++ 与 clang-cl + MSVC STL（Wine）上都满足新加的五项；其中 `unique_ptr`、`vector<bool>`（libstdc++、libc++ 上还有
       `optional`、`variant`）的键仍不满足概念，是条目 123 要求哈希调用 noexcept 所致，与本条无关。
     - 当时漏了判等器一侧，条目 137 补上。
     - 探针：`.review/tmp/B/p1b_min.cpp`（公开接口；带 `ctor` 为移动构造）、`p1_hasher_move.cpp`（逐次注入）、`p1c_stdmap.cpp`（裸
       `unordered_map` 对照）、`.review/tmp/X/pt_hasher.cpp`（`prefix_tree`）。

### 只补文档

132. **退出时仍有 init 对象存活，单例的退出钩子就不执行；别的线程正持有块作用域 init 时 fork，子进程 `exit()` 是其中一种**（存疑 D-S1，
     `sing_temp.h:256–265`；维护者定：行为不改，只补 `@warning`）：
     - `s_init_count` 随 fork 原样复制，子进程里多出一个永远不析构的 init，计数减不到 0，钩子与 `~T()` 都不执行。对库内流：持有线程钉住
       `cout_t` 等，子进程 `sync_with_stdio(false)` 后写 cout 再 `exit`，输出丢失（`.review/tmp/D/p4_fork_count.cpp`，`hold=1` 时子进程
       不打 HOOK；`p3_fork_init.cpp`）。
     - 不列为确认问题：libstdc++ 的 `std::ios_base::Init` 丢法相同（`p5_std_init.cpp`），init 的注释本就说"与 `std::ios_base::Init` 相同"；
       子进程分不出计数里哪些属于已不存在的线程，没有干净的修法；只在 header-only 模式、用户自己构造块作用域 init 时出现。
     - 不 fork 也会发生：`exit()` 的调用者自己栈上有 init，或别的仍在运行的线程持有 init 时，结果相同（`.review/tmp/D/ds1_exit_hold.cpp`、
       `ds1_exit_hold3.cpp`）。`cout`、`cerr`、`clog` 的 init 都被持有时输出才丢，只持有 `cout` 的不丢。退出前自己 `flush()` 则都写得出。
     - 标准库对照：libstdc++ 在这三种情形下都丢，libc++ 都不丢。libc++ 的 `ios_base::Init` 不计数：构造函数里是一个函数内静态对象，由它的析构
       刷新，`~Init()` 为空（23.1.6 的 `src/iostream.cpp`）。MSVC STL 未对照。
     - 没有照搬 libc++（把钩子挪进函数内静态对象的析构）：只对登记了钩子的单例可行，没有钩子的会析构别人正在用的对象；函数内静态量在
       `-fvisibility-inlines-hidden` 下每个模块一份（条目 39），首个 init 在插件里时还可能随插件卸载提前执行；"最后一个 init 析构时执行钩子"
       的语义与用例也要改。这几点是推断，没有写原型。计数本身不能去掉：`e014bdd5` 删过，`a2764053` 因用户多构造一个 init
       会重建在用的单例而恢复（epoch-01 第 729 条）。
     - 改法：`init` 的中英注释各加一条 `@warning`，写明上述情形与退出前自行 `flush()`。没有加用例。

### 确认无误

以下行号以 `c13b223d` 为准。

133. clocale 后端（A，探针在 `.review/tmp/A/`）：
     - 条目 122 留下的 `clocale_forget` 其它调用点没有 P-1 式盲点：`:327` 认定的是线程自己切换前的 identity；`:371` 的 `loc.id` 构造时已从
       `"C"` 重建核对；`:583`、`:897`、`:1076` 读出的 identity 随后由修后的 `clocale_settle` 核对。Wine `/MT` 单点注入矩阵（4 个目标 × 3 种
       调用线程状态 × 构造、复制、守卫，36 组 11011 个注入点）无坏点；mock UCRT 加 ASan/UBSan，除 A-3 外无坏点。条目 130 之后这些调用点的
       写法已变，结论由新用例接着守。
     - `bf96885f`（条目 122）本身与其注释一致，修前修后都跑了对照；新加的设 `"C"` 失败的后果归入 A-2。
134. `lru_cache`、`unordered_key`（B，探针在 `.review/tmp/B/`）：
     - `eb3b0dc9` 删去 rehash 回滚后的异常安全（`p2_inject.cpp`）：对 operator new、键和值的拷贝、移动、赋值逐个抛点注入，按参照模型与
       内部不变式核对，容量 1、4、17 与会扩容的 65537、100000；g++、clang、libc++、MSVC `/MT` 都 `bad=0`，扩容点分别命中 27、32、20 处，
       ASan/UBSan 干净；删掉 catch 里 erase 的突变能被查出。注释 `lru_cache.h:308–311`、`:408–411` 的"各家先分配新桶再改动"有了运行证据。
     - 概念边缘（`p3_concept.cpp`）：`==` 返回 explicit-bool 类型或 `bool&`、哈希只有非 const 版本 noexcept、哈希按值取参而键拷贝会抛、
       哈希返回 `unsigned long long`，都被正确拒绝；`key == key` 选到非 const、会抛的 `==` 时，异常在任何改动之前交出。漏掉的只有 B-1（条目 131 已补上）。
     - 条目 102 只靠读码的"MSVC 移动赋值不分配、不破坏'表非空即已预留'"（`p4_move_reserve.cpp`）：四套工具链实测成立，前提是哈希器的
       拷贝、移动不抛（B-1）。
135. `prefix_tree`、`stamp_input_iterator`（C，探针在 `.review/tmp/C/`）：
     - operator new 失败时的不变式（`p1_oom.cpp`）：`add`（含反复 rehash）、向量构造、两种 `max_match`、树的移动；g++、clang、libc++、
       clang-cl `/MT`、`/MD` 都 `bad=0`，两个突变作阳性对照能查出。`/MTd` 在 MSVC STL 自己分配代理时 terminate，条目 53 已记。
     - 条目 123 的 R-S1：MSVC `_Forced_rehash` 先 `_Assign_grow`（`xhash:1747`）、后建 `_Clear_guard`（`:1751`），guard 期间只调用哈希与
       比较，概念收紧后两者都是 noexcept，R-S1 不再可能（源码逐行核对 + 实测）。
     - 哨兵比较 16 个 CASE（`p2_sent.cpp`）：g++、clang 各 16/16；clang-cl `/MT`、`/MD`、`/MTd`（Wine）各 16/16；libc++ 23.1.6 为 14/16，
       它没有 `std::basic_const_iterator`，那 2 个 CASE 编不过，与 stamp 无关。`W == optional<W>` clang 系报二义、g++ 编过，与条目 126 一致。
136. `sing_temp`、标记页、插件钉住与其余文件（D，探针在 `.review/tmp/D/`）：
     - `07357774` 的新分支 `sing_temp.h:236–244`（`p1_sing_cases.cpp`）：10 种组合在 g++、clang++ 的 ASan+UBSan 与 TSan 下都 `bad=0`；应 abort
       的 5 种都 abort（含经 join 的线程、`exit` 静态析构期间），合法的 5 种计数都对（钩子里建 init、析构后重建、嵌套、8 线程并发、计数归零
       与 6 线程交错时钩子只跑一次）。
     - 条目 95 标记页在本机 x86_64 复跑（`mark_probe.cpp`）：g++、clang++ × 默认、PIE、非 PIE、lld、O2、ASan、TSan，全部
       `PASS mark=page fails=0`，maps 都是匿名页；`fake_madvise.so` 让 `MADV_WIPEONFORK` 返回成功却不清零作阳性对照，得 `FAIL fails=3`。
     - 条目 110 插件钉住（`plugin.cpp`、`unload_host.cpp`、`stress2.cpp`）：插件四种配置都是 `kids_ok=50 unloaded=0`，不钉的对照 `unloaded=50`；
       压力测试钉住的 0/5 崩溃，不钉的 5/5 SIGSEGV。
     - `eb3b0dc9` 关于 `-static` 的说明（`p2_static.cpp`，glibc-static 2.44）：`-static` 与 `-static-pie`，两个编译器都是 `dlopen` 调用 0 次、
       `child_ok=1 mark=page`；结论成立，理由的措辞见下节。
     - `copyable_atomic.h`、`defs.h`、`iochannel_defs.h`、`iov2_export.h`、env 后端、Windows fork 后端：自 `e7f53943` 起未改，只读码复核。

### 与旧条目的出入

- 条目 122 说 `w_inject2` 修后 `silent_change=0`：只对单点注入成立，连续两次分配失败时有（A-3，条目 130）。
- 条目 123 Q-S2 与 `posix/fork_backend.h:152–155`、`:184–188` 说静态程序"名字为空就返回"：glibc 2.44 的 `-static`、`-static-pie` 里 `dladdr1`
  直接失败，函数在 `:194` 返回、走不到 `:197`。结论不变，理由应为"`dladdr1` 失败或名字为空"。
- 条目 12、17、18、102 隐含"哈希器的拷贝、移动不抛"，被 B-1 推翻（条目 131）。
- 行号漂移：条目 121 的 `sing_temp.h:271`（`get()`）现在在 `:295`；第七轮记的 `reserve_limit` `lru_cache.h:392` 现在是 `:401`；条目 125 的
  `prefix_tree.h:290`、`:499` 现在是 `:292`、`:501`（`eb3b0dc9` 在注释里加了两行）。
- 条目 126 称 `basic_const_iterator` 相关 CASE 在"四套工具链"上通过：本机 libc++ 23.1.6 没有这个类型，当时应是跳过了，结论不受影响。
- 第八轮协调人简报写错：`07357774` 只改了 `sing_temp.h` 与测试；`copyable_mutex.h`、`posix/fork_backend.h` 的改动来自 `eb3b0dc9`，且只是注释。

## 第九轮（2026-12-15，基于 `31c47b36`）：`common/`

前八轮按文件分工，本轮改按视角分工，另查头文件引用、空白与拼写。确认 6 项，存疑 3 项（条目 147–149），都已处理。确认项的主要探针由
协调人在 g++、clang++ 上复跑。

| 代号 | 视角 | 结果 |
|---|---|---|
| R1 | 并发与状态 | 确认 1（条目 140）、存疑 1 |
| R2 | 差分模糊测试（三个容器、迭代器头文件与真实调用方） | 确认 1（条目 139） |
| R3 | 隐含假设与类型 | 确认 3（条目 137、138、142）、存疑 1 |
| R4 | 注释契约 | 确认 4（条目 142）、存疑 1 |
| 协调人 | 头文件、空白、拼写 | 确认 1（条目 141） |

### 已修复

137. **`lru_cache`、`prefix_tree` 以 `std::equal_to<K>` 判等，它的特化不受 `unordered_key` 约束：条目 131 只补了哈希一侧**（问题 1）：
     - 概念查的是 `a == b`，`std::unordered_map` 缺省用的是 `std::equal_to<K>`，程序可以为自己的类型特化它。特化对象拷贝或移动时抛出，
       移动赋值后 `lru_cache::get`、`prefix_tree::add` 报 heap-use-after-free（libstdc++，g++、clang++），机理同条目 131；libc++ 上 `lru_cache` 的
       移动构造也会（R3 测）。特化的调用抛出时，MSVC STL 在容量 65537 的缓存扩容中途清空整张表（R3 在 Wine 上测）。库内实例触发不到。
     - 改法：两处 map 写明 `std::hash<K>, std::equal_to<>`。`std::equal_to<>` 调用的就是 `==`，与概念检查的是同一个表达式。没有选择在概念里
       再约束 `std::equal_to<T>`：C++ 查不出一个模板有没有被特化，只能约束其性质，那样会有两套判等标准（`lru_cache` 自己用 `key == key`）。
       代价是有意以特化改变判等规则的程序，其特化不再起作用；已写进概念注释与 CHANGELOG。
     - 用例：`LruCache.ASpecializedEqualToIsNotUsed`、`PrefixTree.ASpecializedEqualToIsNotUsed`。探针：`.review/r9/R3/p1_equal_to.cpp`、
       `p5_equal_to_call.cpp`。

138. **值类型重载一元 `&` 时，命中被报成未命中，或编译不过**（问题 2）：`lru_cache::get` 与 `prefix_tree::max_match` 两个重载共五处取值的地址用
     `&`，改为 `std::addressof`。用例 `LruCache.AHitOnAValueWithItsOwnAddressOfIsFound`、`PrefixTree.AMatchOfAValueWithItsOwnAddressOfIsFound`；
     探针 `.review/r9/R3/p3_constraints.cpp`。

139. **`timeio` 没有查重替代数字，抛出的是 `prefix_tree` 的 `std::runtime_error` 而不是 `io_error`**（问题 3，调用方）：构造函数对星期、月份、
     AM/PM 都先查重。自编译的 locale 或自定义 conf 才会触发，本机 892 个 locale 名字都不触发。加 `check_unique_alt_digits()`，空串仍合法。
     用例 `TimeioChar.DuplicateAlternativeDigitsAreRejected`；探针 `.review/r9/R2/p1_altdup.cpp`。

140. **fork 嵌套在另一次 fork 的 prepare 与 parent 回调之间，`forking` 从 0 减成 4294967295**（问题 4）：
     - 信号处理函数里 fork、其子进程从处理函数返回时，外层 `fork()` 的 parent 回调在这个子进程里执行，而子进程回调已把 `forking` 清零。此后它
       每次 fork，加一恰好回到 0，子进程不加代数，别的线程持有的锁永久阻塞。条目 129 的"`forking` 不下溢"只查了登记与 fork 交错。
     - 少见：2024 版 POSIX 已把 `fork` 移出异步信号安全的函数；且子进程通常直接 `_exit` 或 `exec`。
     - 改法：parent 回调改为不为零才减（CAS）。残留：该子进程里另有线程正在 fork 时，这一减会算到那一次头上。
     - 用例 `CopyableMutex.AParentHandlerRunAfterTheChildHandlerLeavesNoForkPending`；探针 `.review/r9/R1/p1_nested_fork.cpp`。

141. **头文件漏引**（问题 5）：`prefix_tree.h` 补 `<tuple>`（`std::tie`）、`<utility>`，`sing_temp.h` 补 `<new>`（placement new）；条目 137、138 另带来
     `<functional>`、`<memory>`。`sing_temp.h` 包含 `iov2_export.h` 而没用到其中的名字，但共享模式下它负责钉住模块，保留。

142. **注释与事实不符，只改文档**（问题 6）：
     - `iov2_export.h` 的漏宏自检：正确的插件与 `-rdynamic` 程序也输出 2 行（`copyable_mutex_fork_watch`、`runtime_cvt_null_err`，本该每个模块
       一份）。改为再与 `libiov2.so` 导出的名字求交。照注释原文跑 g++、clang++ × 可执行文件、`-rdynamic`、插件：正确的都是 0 行，漏宏的都是 14 行。
       CI 里的配方只查普通可执行文件，没有改。
     - `clocale_wrapper.h`：`""` 在 Windows 上取用户缺省 locale、不查环境（Wine 上测，真机未测）；glibc 上 `LC_CTYPE` 指向没有装齐各类别的 locale
       时，`ctype_name()` 的返回值交回本类会抛 `io_error`。
     - `metafunctions.h`：标准库的哈希并非都满足 `unordered_key`（见条目 131 的验证）；哈希"不声明这些成员"还要没有数据成员才自然满足。

### 确认无误

143. 头文件、空白、拼写（协调人）：11 个头文件的 include 分组与字母顺序、行尾空白、连续空行、以换行结尾都无误；英文以 hunspell 查，中文通读，
     没有错字；每个头文件单独包含在 g++、clang++ 下 `-Wall -Wextra -Werror` 编译通过。
144. 差分模糊测试（R2，探针 `.review/r9/R2/f1`–`f5`）：`lru_cache`、`prefix_tree`、`stamp_input_iterator` 与参考模型比对，含分配失败与异常注入，
     ASan/UBSan 下 0 差异；头文件副本上 4 处变异都在种子 1 查出。
     - 2026-12-16 基于 `90a626c3` 在另外两个标准库上补跑，并在 libstdc++ 上重跑：libstdc++、libc++ 23（都带 ASan/UBSan）、MSVC STL
       （clang-cl，`/MT`、`/MTd`，Wine）全部 0 差异。`f1`（参考模型为按最近使用排序的 `vector`）每个库 576000 步；`f2`（参考模型为
       `std::map`）14400 步；`f3`（参考模型为下标）470000 步；`f4` 对每个 locale 构造 `timeio`，把 `put` 的文本（含截断、变异）经六种迭代器
       `get`，结果、上下文、剩余输入须一致：Linux 892 个名字、46884 例，Wine 1183 个名字、22206 例（`/MTd` 7515 例）；`f5` 以自定义 facet
       核对 `ori_facet_buf`，单线程与 6 线程。
     - `f4` 里构造被拒绝的都是星期、月份名或 AM/PM 重复：Linux 上两个库的名单相同；Wine 上 208 次都是 `char` 版，`wchar_t`、`char8_t` 全部
       构造成功。
     - `/MTd` 下不能注入 16 字节的分配失败：迭代器调试在 `std::string` 移动构造、`unordered_map` 内部等 `noexcept` 函数里分配
       `_Container_proxy`，失败时标准库自己终止进程，与 IOv2 无关。这一组的注入跳过了 16 字节的分配。
145. 注释承诺逐句断言（R4）：Linux 2769 项、Wine 42 项，除条目 142 外相符；文档示例都能编译运行。
146. 并发与状态（R1，`.review/r9/R1/p3_matrix.cpp`）：moved-from、自赋值、交换、TLS 析构、钩子之后的多线程 init，ASan/UBSan 与 TSan 下 `bad=0`。

### 存疑项的处理

147. **比 IOv2 早登记的子进程回调先 fork 再加锁，仍永久阻塞**（R1-S1）：那次 fork 的 prepare 回调把标记（无标记页时为进程号）改写成本进程的，
     子进程就认不出自己，类注释"只有一种例外"不成立。没有找到真实程序这样用，但改动只有一行：prepare 回调开头先调
     `copyable_mutex_catch_up_fork()`。父进程里它什么都不做（标记为 1，或进程号与 `forker` 相同）。用例
     `CopyableMutex.AnEarlyChildHandlerThatForksFirstTakesALockAnotherThreadHeld`；探针 `.review/r9/R1/p2_child_forks.cpp 1`。
148. **`lru_cache::put()` 没有写明值须可赋值**（R3-S1）：带 `const` 成员的值调用 `put()` 时错误报在头文件内部。只给 `put()` 加
     `requires std::is_move_assignable_v<TV>`，不加在类上：只用 `try_put()`、`get()` 的用法合法。用例为 `test_lru_cache.cpp` 里的
     `static_assert`。
149. **`sing_temp` 类说明称单例"只被构造一次"**（R4-S1）：没有钩子的单例在计数归零后会重建（条目 120，
     `SingTemp.AnInitAfterTheSingletonWasDestroyedConstructsItAgain`）。只改类说明的中英文。

## 第十轮（2026-12-16，基于 `36ca0fa7`）：`common/`

范围：`include/IOv2/common/` 全部头文件、它们的 `platform/` 后端，以及库内使用者是否满足它们的前提；按文件分工，审查员 A–E。确认 6 项
（报告里的问题 1–6，条目 150–155），都已修；存疑 9 项，处理见「存疑项的处理」（条目 156–158）。没有一项存疑是 IOv2 代码里实际会触发的 bug。
报告与探针已于 2026-12-19 并入本轮各条目与「本清单未覆盖的范围」，条目里的 `.review/` 路径只是当时的出处。

### 已修复

150. **glibc 上并发首次使用不同的 locale，`numeric`、`monetary` 取到别人的标点，或段错误**（问题 1）：`localeconv()` 把结果写进全进程共用的
     一个 `lconv`，线程 locale 隔离不了；`ori_facet_buf` 在锁外构造 conf，取错的数据还会留在缓存里。glibc 上改为经 `nl_langinfo` 读，它直接
     返回线程 locale 数据里的指针；`'\377'` 转 `CHAR_MAX`、以 `\177` 或 `\377` 开头的 grouping 视为空，与 `localeconv()` 一致。用例
     `NumericChar.ReadingThePunctuationLeavesTheSharedLconvAlone`、`MonetaryChar.ReadingTheDataLeavesTheSharedLconvAlone`，旧头文件上失败。
     - 修前：`.review/tmp/C/p1_lconv.cpp` 80000 次中 22 次读到别的 locale 的标点；只用公开 `locale<char>` 的 `p2_lconv_pub.cpp` 285440 次错 10 次；
       目录形式的 locale（`p3_lconv_uaf.cpp`）g++ + ASan 两次都 `SEGV`，栈顶 `__strlen_avx2`。
     - 本机 892 个 locale 逐字段与 `localeconv()` 比对，`bad=0`；并发探针 g++、clang++ 各 3 次，每次 80000 例，`bad=0`；ASan/UBSan 下无报告。
     - macOS 与 Windows 不受影响，真机核实：两个线程拿到的是不同的缓冲区，Windows `/MT`、`/MD` 各模式 24000 次 0 错（运行 49942971998）。
151. **macOS 的 `newlocale()` 不是线程安全的，并发构造 locale 时进程崩溃**（问题 6，修条目 150 时查到）：Apple 的 `__monetary_load_locale`、
     `__numeric_load_locale` 各有一个不加锁的静态 `cache`，释放后仍会被另一线程读。`clocale_create` 载入有名字的 locale 时改为持进程级的
     `copyable_mutex`（`detail::clocale_load_mutex()`，永不析构，共享库模式下由 `libiov2` 导出）；`"C"`、`"POSIX"` 不载入数据，不加锁。
     `duplocale`、`freelocale` 不碰 `cache`，不用加。用例 `ClocaleWrapper.ThreadsBuildLocalesAtTheSameTime`。
     - `numeric` 原来每读写一个浮点值就构造一次 `"C"`，改为各线程共用一个永不析构的 `detail::c_clocale()`，浮点读写不再调用 `newlocale`。
       切换加一次 `strtod`，Linux 由 287 ns 降到 210 ns，Wine `/MT` 由约 162 µs 降到 2.2 µs。`numeric_conf` 构造时先建好它，避免首次构造与
       别的线程的 `fork()` 重叠而使子进程卡在静态量的守卫上。用例 `ClocaleWrapper.TheSharedCLocaleIsOneObject`。
     - 修前真机（运行 49943829078，8 线程、每线程 10000 次，arm64 与 Intel 各 5 次）：不含 IOv2 的 `newlocale`+`freelocale` 5/5 与 5/5 崩溃，
       所有线程同一个 locale 时 3/5 与 1/5，单线程、只给 `newlocale` 加锁的对照 0/3。ASan 报 heap-use-after-free，读在
       `__monetary_load_locale`、`__numeric_load_locale` 的 `strcmp`；Apple Libc 源码 `lmonetary.c:108–112`、`:168–170`，`lnumeric.c:72–76`、`:103–105`。
     - 修后真机（探针分支 `probe/r10-realmachine`，macOS arm64 与 Intel，8 线程）：每台 30 次、每次 80000 例，
       单模块与共享库各半，0 崩溃、0 错值，ASan/UBSan 无报告，同机不加锁直接调 `newlocale` 的对照仍崩溃（运行 49945874279）。
     - 残留：程序别处直接调 `newlocale`、`setlocale` 或构造有名字的 `std::locale`，仍会与 IOv2 竞争，IOv2 管不到，已写进 `clocale_wrapper`
       的文档。尚未报 Apple。
152. **输入没到末尾却已没有字符时，提取丢掉已解析的值，流仍报告成功**（问题 2）：解析器写成 `while (beg != end) { c = *beg; …; ++beg; }`，
     `ichannel_iterator` 比较时只问 `is_eof()`，而剩下的输入可能解不出字符（ISO-2022-JP 结尾的 `ESC ( B`，IOv2 自己写出的文件就是这样）、设备
     可能要读一次才知道到了末尾（打开后变短的文件）。`*beg` 于是抛 `eof_error` 穿过整个 facet，流只置 eofbit，`if (is >> v)` 为真而 `v` 没写过。
     改三处：`at_end` 在 `is_eof()` 为假时再以 `getc()` 预读；`operator>>` 把 `sread` 里逃出的 `eof_error` 按 `stream_error` 报告；`ignore(n)`
     在 `is_eof()` 为假时再看 `bumpc()` 有没有取到字符，不再多算一个。用例 `IstreamEndWithoutACharacter.*`。
     - 没有改 `code_cvt::is_eof_impl()`：它只管得到移位序列一种，`at_end` 一处三种都解决。第二轮「未覆盖」里"数值等提取遇 `eof_error` 时的稳健性"
       由本条了结，第二轮"库内已无此触发路径"的说法不成立。
     - `eof_error` 的改判不能放进 `handle_exception`：`peek()` 与跳空白靠它只置 eofbit。`operator>>` 里也要分清来源：异常掩码含 eofbit 时，
       成功读到末尾的 `setstate(eofbit)` 也抛 `eof_error`。`ignore` 里的 `is_eof()` 不能省：设备说已到末尾时再读它可能抛出。后两点各有一条用例防着。
     - 行为变化：转换错误从 `*it` 提前到比较时抛出，`boolalpha` 的 `true` 后紧跟坏字节时这次读取即失败（与整数相同）。定宽字符串、`char[N]`、
       `char`、`%H`、`%B` 的结果不变。
     - 按设计如此，不修（维护者定）：读完最后一个字符、结尾的移位序列还没读时直接转写，`code_cvt::switch_to_put_impl()` 拒绝并置 cvtfailbit，
       内容不变。移位序列也是流的内容，没读完就不算到末尾。先 `peek()` 把它读掉，再 `clear()` 掉 eofbit，即可写，实测写出的字节正确。
     - 交互输入不多等：Linux 管道分批喂 `cin`、`wcin` 共 256 种（含只到了半个多字节字符），值、状态位、等待时间、之后 `getchar()` 取到的字符与改前
       相同。
153. **macOS 共享库模式下，fork 的子进程一调 `exit()` 就以 SIGABRT 结束**（问题 3，`465f3a04` 引入，未发布）：fork 记录 `fork_state` 里的
     `std::mutex refresh` 随记录在退出时析构，Apple 的 `~mutex` 不是空操作；之后标准流的退出钩子刷新、加锁，`refresh_slow` 锁已析构的
     `refresh`，抛出穿过 `noexcept`。改为把 `refresh` 放进匿名 union，`fork_state` 给 `constexpr` 构造函数与空析构函数，永不析构；子进程里仍以
     `construct_at` 重建。只挪 `iov2_objects.cpp` 里的定义次序修不了 header-only 的变体（比记录更早构造的静态对象析构时加锁）。用例
     `IoObjectsChar.AForkedChildThatCallsExitEndsNormally`（此前的 fork 用例子进程都以 `exec` 或 `_exit` 结束）。
     - 本机以 libc++ 23 模拟（`.review/tmp/B/cxxapple`，`_LIBCPP_HAS_TRIVIAL_MUTEX_DESTRUCTION` 改为 0）：共享库模式 `b1_modes.cpp` 修前 `child signal 6`、
       修后 `child exit 0`；header-only 的 `b1_early.cpp` 修前 `LOST: mutex lock failed`、修后正常。真机由 PR 的 CI（macos-clang 的两种模式）跑新用例。
     - 修前真机（2026-12-16，运行 49942971998、49943829078）：macOS 26.7.3 arm64 与 15.8.3 Intel 上共享库模式都是 `child signal 6`
       （`mutex lock failed: Invalid argument`），header-only 正常；header-only 的变体 `b1_early.cpp` 两台都报 `LOST: mutex lock failed`。
154. **Windows：静态析构里构造 wrapper 时用到已析构的 `thread_local` 缓存**（问题 5，v1.0.1 起）：`clocale_can_put_back` 每线程缓存几个答案，放在
     `thread_local std::vector` 里；主线程的 `thread_local` 先于静态对象析构，per-thread 模式的主线程在静态析构里构造 `clocale_wrapper`（或经宽字符
     转换）就对已析构的 `vector` 查找、`push_back`。改为另设一个平凡析构的 `thread_local` 标志，由持有 `vector` 的小结构在析构时置位；见标志已置
     就不查、不存，直接问帮手线程。用例 `ClocaleWrapperWindows.AWrapperBuiltInAStaticDestructorAfterTheThreadLocalsAreGone`（在子进程里跑，单放在
     `test_clocale_wrapper_exit.cpp`：那里的 `<windows.h>` 与 `support/test_child.h` 的声明冲突）。
     - `clocale_user` 不经过这个缓存，只用守卫的写法触发不了；审查时的复现经宽字符转换，等价于构造 wrapper。
     - Wine + clang-cl `/MTd`：用例修前子进程异常退出、修后通过；`w_tls4.cpp` 修前 per-thread 模式丢了析构里的输出，修后打出 `logged: hello bye`。
       审查时修前的 per-thread 模式退出码 9，`w_tls7.cpp` 的断言为 `vector(116) : cannot seek invalidated vector iterator`。
       cl.exe 与真机由 PR 的 CI（windows-msvc-debug，`/MDd`）跑。
155. **单例的构造函数在共享库里时，它登记的退出钩子丢失，单例退出时被析构**（问题 4，v1.0.0 起）：`sing_temp(exit_hook)` 写静态量 `s_exit_hook`，
     这段代码随派生类的构造函数编进库；`init` 内联在构造它的模块里，读的是该模块自己那份。静态量每模块一份时（ELF 上以 `-fvisibility-ms-compat`
     或 hidden 编译、`RTLD_LOCAL` 的插件，Windows 的 DLL）读到空值，`~init()` 便析构单例：钩子不执行，"退出后既有引用仍然有效"不成立。库自己的
     单例构造函数都在类内内联，不触发。
     - 修法：删去 `s_exit_hook`，钩子存为单例的非静态成员 `m_exit_hook`，`init()` 与 `~init()` 经 `s_instance` 读（`registered_hook()`）。审查时提的
       "构造后从成员抄进本模块的静态量"会让两份并存，维护者定为只留成员。`init()` 里"在 `~T()` 中又构造 init"的检查在 `~T()` 函数体内读基类
       成员，析构尚未完成，转换合法（[class.cdtor]）。私有继承时 `init` 本就不可访问，转换不增加限制。
     - 用例 `SingTempModules.AHookRegisteredByAConstructorInALibraryRunsAndTheSingletonStays`：构造函数在新加的共享库 `test_lib_sing_temp_hook`
       （`test/common/sing_temp_modules/libs/`，`-fvisibility-ms-compat`；Windows 上是 DLL）里，套件程序构造 init。所有平台都跑。
     - 修前 g++ 下用例失败（钩子 0 次、析构 1 次），修后 g++、clang++ ASan/UBSan、Wine + clang-cl `/MTd`（DLL）通过；审查时的 `.review/tmp/D/split/`
       修后执行钩子、ASan 干净。cl.exe、真 Windows、macOS 由 PR 的 CI 跑。

### 存疑项的处理

156. **注释与事实不符，只改文档**（存疑 1、3、5、7、8、9 的文档部分）：
     - `metafunctions.h` 的 `unordered_key`、`locale/ori_facet_buf.h` 的 `msg_key` 哈希：libstdc++ 上 `path("/") == path("//")` 为真、哈希不同
       （GCC 16.2.1 实测，主干 `fs_path.cc` 的 `hash_value` 仍按分量原文哈希），写明本概念不查这一点；`msg_key` 至多把同一目录缓存两份。
       只有纯斜杠的根目录如此：`/a`↔`//a`、`a/`↔`a//`、`a/b`↔`a//b` 哈希一致；libc++、MSVC STL 没有。原因（读码推断）：`path::compare` 按
       [LWG 2936](https://cplusplus.github.io/LWG/issue2936) 只比 `has_root_directory()`，`hash_value` 却哈希根目录分量的原文；GCC 12 起 `std::hash<path>`
       转调 `hash_value`（LWG 3657），同样受影响。
     - 上游已有报告：GCC [PR 126730](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=126730)（2026-08-08，UNCONFIRMED，未指派，例子正是 `"/"`、`"//"`），
       经 gcc-bugs 邮件存档查到（bugzilla 拦截自动访问），此后没有回复或补丁。维护者定（2026-12-19）：不评论、不另报。没有记入
       `notes/upstream-bugs/`：那里只收 IOv2 报的。
     - 维护者定不改代码：库里以 `path` 为键的只有 `ori_facet_buf.h` 的 `lru_cache<detail::msg_key, …, 256>`，容量 ≤ 65536 时开头即预留桶、
       不重新分桶，走不到下面的释放后使用。`lru_cache` 是通用工具，不为 `path` 另写哈希或加哈希模板参数。
       - 机制（只有大容量才出事）：两个相等的键哈希不同，`put` 时落在不同桶，表里存两项；容量 > 65536 时扩容重新分桶，两项可能落进同一个桶
         （libstdc++ 对 `path` 不缓存哈希值，桶内只按 `==` 找），驱逐其一时 `find` 找到另一项而删错，留下的映射项指向已释放的链表节点，之后
         `get` 即释放后使用。审查时 `lru_cache<path, int, 65537>` 跑出了 heap-use-after-free（`lru_cache.h:236`），容量 65536 时干净。
     - `copyable_mutex.h` 类说明的"只有一种例外"：条件由"内核早于 4.14"改为"没有 fork 标记页"（另含沙箱拒绝 `MADV_WIPEONFORK`、页大于
       storage）。用例 `AnEarlyChildHandlerTakesALockAnotherThreadHeldWhenTheChildHasItsParentsId` 在没有标记页时失败而不是跳过，属测试，这里未改（条目 157 改为跳过）。
     - `platform/posix/fork_backend.h` 与 CHANGELOG 中英文：`dlclose` 不等待进行中的 fork，除 2.36 起外还有带 BZ #24595 回补（主干
       `52a103e2`，2.34 分支 `ff450cdb`、2.35 分支 `6abb4002`）的稳定分支；Ubuntu 22.04 的 2.35 没带（细化条目 123）。
     - `iov2_export.h`：漏宏自检的漏报加上 `-fvisibility-ms-compat`（漏宏插件 0 行，与 hidden 相同；默认可见性 15 行）；"Linux 上不受影响"改为
       "libstdc++ 上不受影响"，并写明 Linux + libc++ 时 `RTLD_LOCAL` 插件的绕法（`RTLD_GLOBAL` 或主程序链接 `libiov2.so`）。libc++ 在 ELF 上
       默认按地址比较 `type_info`，按 ABI 的取舍，不修。
     - `platform/windows/clocale_backend.h` 中已改名的 `clocale_readable_ctype_name`（`32a71a47`）改为 `clocale_pick_ctype_name`。
157. **存疑 2、3、4：一处内存序与两条用例的跳过条件**：
     - 存疑 2：`copyable_mutex_catch_up_fork` 以 relaxed 读 `mark` 指针，改为 acquire。它前面对 `forking` 的 acquire 只与配对的那次 prepare 回调
       同步；那次回调建页失败、而另一线程的回调同时建成时，指针来自另一线程，按标准可能读到标记的旧值 0，父进程把自己当作子进程。没有复现，
       x86、ARM 的地址依赖次序下也不会发生；x86 上 acquire 没有代价。子进程回调里那处只有一个线程，不改。
     - 存疑 3：`AnEarlyChildHandlerTakesALockAnotherThreadHeldWhenTheChildHasItsParentsId` 在没有标记页时跳过（问 `detail::copyable_mutex_fork_mark()`，
       比照抄探测更准：页大于 storage 也算）。没有标记页正是类说明写明的例外。`LD_PRELOAD` 让 `madvise(MADV_WIPEONFORK)` 失败
       （`.review/tmp/B/fakemadv.c`）时，此前 19 过 1 败，现在 19 过 1 跳过。
     - 存疑 4：`AnEarlyChildHandlerThatForksFirstTakesALockAnotherThreadHeld`（条目 147）先在子进程里试"多线程程序的子进程回调里 fork"，超时就跳过。
       glibc 2.36 以前（及未带 BZ #24595 回补的 2.34、2.35）跑回调时一直持着登记表的锁，回调里 fork 再取即死锁，与 IOv2 无关。探测的 C 版
       （`.review/tmp/coord/doubts/chf.c`）在 Ubuntu 22.04（2.35-0ubuntu3.18）上为否、Debian bookworm（2.36）与本机（2.44）上为是；用例本身没有
       在 22.04 上编译跑过（宿主编出的测试程序要更新的 glibc 符号）。探测须在子进程里另起一个线程：单线程时 glibc 不加这把锁。
     - 本机 gcc-release 与 clang ASan/UBSan 下 `CopyableMutex.*` 20 条通过。
     - PR #651（`9f44c9f4`）是条目 156，PR #652（`a7781b05`）是本条，都已于 2026-12-19 合并。
158. **clang-cl 把同一翻译单元的静态对象排在它前面定义的 inline 变量之前初始化，工具链缺陷，IOv2 不改**（存疑 6）：违反
     [basic.start.dynamic]/3。对用户的后果：header-only 模式下用 clang-cl 编译，命名空间作用域的静态对象在构造函数里用 `IOv2::cout` 等标准流，
     流依赖的 inline 单例（如 `ori_facet_buf.h` 的 `s_ori_facet_buf`）还没构造，`main` 之前崩溃（审查时 `.review/tmp/C/w_tls3.cpp`，页错误，rc=5）。
     不含 IOv2 的程序（`.review/tmp/coord/doubts/wo2.cpp`）以 `clang-cl /std:c++17` 编译，先打印 `static B, a.v=0 ra=0000000000000000`，后打印
     `inline A`；应当反过来，且 `a.v=7`：
     ```cpp
     extern "C" int puts(const char*); extern "C" int printf(const char*, ...);
     struct A { int v; A() : v(7) { puts("inline A"); } };
     inline A a;
     inline A& ra = *new A(a);
     struct B { B() { printf("static B, a.v=%d ra=%p\n", a.v, (void*)&ra); } };
     static B b;
     int main() { puts("main"); }
     ```
     - 原因：clang 的 `llvm.global_ctors` 次序正确（`a`、`ra`、本文件的 `_GLOBAL__sub_I`），写成 COFF 时，`a`、`ra` 的初始化指针放在与各自 `.bss`
       associative 的 COMDAT `.CRT$XCU` 段里，编号（`llvm-readobj` 的 23、24）大于本文件那个普通 `.CRT$XCU` 段（14）；链接器按段号拼接同名段，
       CRT 于是先跑 `b`。上游 PR [llvm#229174](https://github.com/llvm/llvm-project/pull/229174)（"[MC][COFF] Number sections in creation order"，
       2026-10-05，open，未审）指出编号在 `llvm/lib/MC/WinCOFFObjectWriter.cpp` 的 `assignSectionNumbers`：为避免 link.exe 不认的前向引用，先编
       所有非 associative 段、再编 associative 段，打乱了同名段的次序。所以是 LLVM 的 COFF 写出，不是 clang 前端，也不是 lld。
     - 真机（2026-12-19，探针分支 `probe/r10-init-order`，运行 50547022418，windows-latest，cl 19.52.37032、link 14.52.37032）：cl 编的目标文件
       交给 link.exe 或 lld-link 都对；clang-cl 20.1.8、22.1.8 编的交给二者都错，驱动默认（link.exe）与 `-fuse-ld=lld` 也错。本机 clang 23.1.6
       + lld-link + Wine 同样错，`/O2` 也是。CI 的 windows-clang-cl 只设 `CC/CXX=clang-cl`，CMake 4.5.0 选的链接器是 lld-link。探针分支已删，运行保留。
     - 上游已有报告 [llvm#233752](https://github.com/llvm/llvm-project/issues/233752)（2026-10-20，open，clang:codegen），与此相同，另说跨翻译单元
       也会发生（本轮未测）。2026-12-19 在其下评论，补了 20.1.8、22.1.8 真机、类类型的 inline 变量与上表，并链接 #229174。没有另开报告，
       也没有记入 `notes/upstream-bugs/`。#229122 是另一个 PR（修 #110975：MS ABI 下类内 inline 静态成员在 IR 的 `global_ctors` 里就排错），与本条无关。
     - IOv2 不规避：标准保证的次序，库内无从补救；用户可把这类对象改为函数内的局部静态量。

### 与旧条目的出入

- 第二轮「未覆盖」的"库内已无此触发路径"（数值等提取遇 `eof_error`）不成立，见条目 152。
- 条目 105 的"条目 39 的分家已不存在"只对单个模块内的符号绑定成立；静态量每模块一份时仍会分家，见条目 155。
- 条目 131 把 `std::filesystem::path` 列为合格的键：libstdc++ 上 `"/"` 与 `"//"` 相等而哈希不同，语义不成立，见条目 156。
- 条目 110、123 的"glibc 2.36 起"不全，还有带回补的 2.34、2.35 稳定分支，见条目 156；条目 147 所说的例外，条件应为"没有标记页"而不是
  "内核早于 4.14"，见条目 156、157。
- 「本清单未覆盖的范围」（七）把哨兵比较 16 个 CASE 的三种 CRT 都列为未跑，条目 135 其实已用 clang-cl 跑过，只剩 cl.exe；已在该项改正。

## 第十一轮（2026-12-19，基于 `4b248fbf`）：`common/`

范围：`include/IOv2/common/` 下 11 个头文件（不含 `platform/` 后端）；A–D 按文件分工，E 以"契约破坏者"视角、F 查 include 与拼写，各看全部
11 个。确认 13 项（代码 5、约束 2、注释 6）、排版 2 处、存疑 6 项，都已处理（条目 159–169）。没有一项在库的正常用法里造成可见的错误结果；
条目 159 是形式上的 UB，MSan 下每次退出都报。三个 PR 的 CI（Linux、macOS、Windows 各作业）都通过：PR #654（条目 161、162、164）、
PR #655（条目 160、163、165–169）、PR #656（条目 159），都已于 2026-12-20 合并。

| 代号 | 分工 | 确认 | 存疑 |
|---|---|---|---|
| A | `lru_cache.h`、`prefix_tree.h` | 3 | 2 |
| B | `copyable_mutex.h`、`copyable_atomic.h`、`sing_temp.h` | 3 | 1 |
| C | `clocale_wrapper.h`、`iov2_export.h`、`defs.h` | 3 | 1 |
| D | `stamp_input_iterator.h`、`metafunctions.h`、`iochannel_defs.h` | 2 | 2 |
| E | 全部，"契约破坏者"视角 | 3 | 0 |
| F | 全部，include 与拼写 | 1 | 1 |

E-3 与 A-1 是同一问题，合并；B-3 降为排版，协调人另补一处同类。

### 已修复

159. **fork 记录的析构函数非平凡，退出时登记析构；之后的退出钩子加锁，读已结束生存期的原子量**（问题 1，B-1；条目 153 引入）：条目 153 把
     `std::mutex refresh` 放进匿名 union、给 `fork_state` 写了空析构函数，可空析构仍是用户提供的，记录照样登记析构。共享库模式下
     `iov2_objects.cpp` 里记录定义在六个标准流的 init 之后，先析构，之后各流的退出钩子 `try_flush` → `try_lock`/`lock` →
     `refresh_after_fork` 读它；header-only 模式下比记录更早登记的退出函数加锁也一样。字节没被改写，读到的值是对的；但 MSan
     （`-fsanitize-memory-use-after-dtor`，默认开）下链接共享 libiov2 的程序每次退出都报。
     - 修法：`refresh` 改为 `fork_refresh_lock`（在 `std::atomic_flag` 上自旋，等待时调 `fork_yield()`）；`fork_state` 只剩带默认成员初始值的
       成员，去掉构造、析构、拷贝删除与 union，`static_assert` 它平凡析构：平凡析构的静态对象退出时不登记析构。子进程回调把锁放开，不再
       `construct_at`。`fork_yield()` 是 fork 后端新加的第四个函数（POSIX 上 `sched_yield`，Windows 上是空函数、不会调用），免得
       `copyable_mutex.h` 引入 `<thread>`。记录的声明与定义（`constinit`，共享库模式下导出）不变。
     - 没选审查时提的 union 持有者：持有者的析构同样登记，之后经它访问成员形式上仍是 UB，只能事先绑定引用；共享库模式下那个引用要
       `constinit`，而 Windows 上 dllimport 对象的地址不是常量表达式。也考虑过去掉全局锁、每个互斥量以 CAS 抢重建权：fork 时正在重建的锁，
       子进程里它的标记没人清，要把代数编进标记，改的是 `copyable_mutex` 的核心，为删一个成员不值。
     - 代价：自旋不是阻塞。fork 的子进程里，同一处理器上的实时线程（`SCHED_FIFO`）高优先级的等低优先级的持锁者，会永远等下去；已写进文档，
       不支持。争用只在子进程里几个线程同时首次加同一把过期锁时出现，临界区只有一次 `construct_at`。
     - 用例：`test_copyable_mutex.cpp` 的 `static_assert`（记录与锁平凡析构）；`CopyableMutex.TheForkRecordsRebuildLockExcludes`（8 线程）；
       `CopyableMutex.ARebuildLockAnotherThreadHeldAtForkIsReleasedInTheChild`（删掉子进程回调里放开锁的那一行即超时失败）。
     - 验证：gcc-release、clang ASan/UBSan、TSan 的 `common`、`common.fork_unload`、`common.sing_temp_modules`、`concur`、`concur.streams`
       通过，Valgrind 下 `CopyableMutex.*` 22 条通过。clang `-fsanitize=memory`：header-only 探针 `.review/tmp/B/p1_msan_exit.cpp`
       （`constructor(101)` 里 `atexit` 一个加锁函数）与共享库模式的镜像 `.review/tmp/B/shared/mirror_lib.cpp`（析构时 `try_lock` 的对象定义在
       记录之前，与 `iov2_objects.cpp` 同序）修前都报 `use-of-uninitialized-value`（`refresh_after_fork`，rc=1），修后 rc=0。B 另在真
       libiov2.so 上用 gdb 数到 16 次这样的读取，header-only 的标准流 0 次。
     - 条目 153 的 Apple `~mutex` 问题随之不再可能：记录里已没有析构非平凡的成员。
160. **`stamp_input_iterator<ichannel_iterator>` 的拷贝赋值中途分配失败，目标丢掉已读未回滚的字符**（问题 2，D-2）：拷贝赋值原是
     `= default`，先换 `m_internal`（指向的通道），再拷 `forward_list` 记录；拷记录时分配失败，目标已指向源通道、只带半份源记录，原通道上的
     字符永久丢失，连基本保证都没有。库内只用移动赋值，触发不到。改为先拷贝构造临时量、再 `noexcept` 移动赋值，失败时目标原样不动。用例
     `StampInputIteratorAllocFailure.ACopyAssignmentThatFailsLeavesTheTargetAsItWas`（新文件
     `test/common/alloc_failure/test_stamp_input_iterator_alloc_failure.cpp`，依次让第 n 次分配失败）。
     - 修前 `.review/tmp/D/p2_copyassign.cpp` g++、clang++ ASan/UBSan 都是 `bad=2`（D 另在 clang-cl `/MT` + Wine 上相同），修后 `bad=0`。
     - Valgrind 以自己的 `operator new` 顶替套件替换的那个，注入不起作用；用例在套件的 `operator new` 一次都没被调用时 `GTEST_SKIP`。
       第一版没有这一步，CI 的 memcheck 作业失败。
161. **`sing_temp::init()` 判断"是否在 `~T()` 中构造"时读已析构的基类子对象**（问题 3，B-2；条目 155 引入）：`registered_hook()` 经
     `s_instance` 读 `m_exit_hook`。init 若构造在比 `sing_temp<T>` 更晚析构（更早声明）的基类的析构函数里，`sing_temp<T>` 子对象已经析构，
     条目 155 引用的 [class.cdtor] 论证不成立。这条路径按契约本就以 abort 结束，错的是走到 abort 的方式。
     - 修法（与审查时提的"改判 `s_hook_ran`"不同，更简）：有钩子时 `~init()` 以 CAS 循环把计数减 1、遇 1 不减，执行钩子的最后一个 init
       把计数留在 1，此后不再回到 0。于是"计数为 0 而单例还在"只能是无钩子的单例正在析构，`init()` 只看计数与 `s_instance` 是否为空，
       不读单例；`s_hook_ran` 删去，`registered_hook()` 只在 `~init()` 里、单例活着时读。钩子里或之后构造的 init 只在计数上来去，不再
       执行钩子。`@warning` 改为也涵盖各基类的析构函数。
     - 用例 `SingTemp.AnInitMadeInTheExitHookDoesNotRunItAgain`、`SingTemp.InitsOnManyThreadsRunTheExitHookOnce`（8 线程、2000 轮）、
       `SingTempDeathTest.AnInitMadeInABaseDestructorEndsTheProcess`。
     - 修前 `.review/tmp/B/p3_base_dtor.cpp` clang MSan 报 `use-of-uninitialized-value`（`registered_hook` ← `init()`），修后直接 abort
       （rc=134）、不再报；合法情形 `p3b_legit.cpp` rc=0。gcc-release、clang ASan/UBSan、TSan 的 `common`、`common.sing_temp_modules`、
       `concur` 通过，TSan 无报告。
162. **`prefix_tree` 的 `TValue` 只约束 `std::equality_comparable`，成员却要复制赋值**（问题 4，A-1、E-3）：只能移动的值、带 `const` 成员的值、
     `const int` 都能实例化类，`add`、`max_match` 在头文件深处报错，又没有 `lru_cache::try_put`（条目 148）那样的替代成员。与条目 148
     同型，这里收紧类约束为 `std::copyable<TValue> && std::equality_comparable<TValue>`，`@tparam TValue` 中英文写明。用例为
     `test_prefix_tree.cpp` 里以概念探测的 `static_assert`。修前 `.review/tmp/A/p2_tvalue_kinds.cpp` 的 `CASE=1..5` 在 `prefix_tree.h:305`、
     `:366` 报错。
163. **`steppable_back` 接受只能移动的迭代器，以它为约束的 `timeio::get`、`get_time` 函数体却按值拷贝迭代器**（问题 5，D-1）：requires
     探测得到"可调用"，按它选重载后在 `timeio.h` 内因拷贝构造被删除而硬错误。`prefix_tree::max_match` 对只能移动的迭代器确实可用，概念本身
     不改，中英文 `@note` 写明它不要求可拷贝；`timeio.h` 三处约束与 `io_manip.h` 的 `sread` 补 `std::copyable<TIter>`，`timeio::get` 的
     `@tparam TIter` 写明可复制。用例：`test_timeio_char.cpp`、`test_io_base_manipulators_time.cpp` 以只能移动、能后退的迭代器探测，都不再
     接受。修前 `.review/tmp/D/p1_moveonly.cpp -DWITH_TIMEIO` 探测为 1，加 `-DCALL_IT` 在 `timeio.h:2985` 报错。
     - 测试里的迭代器把 `operator==` 写成成员：写成只在概念探测里用到的隐藏友元，clang 报 `-Wunneeded-internal-declaration`，第一版在
       CI 上 `-Werror` 失败。
164. **`copyable_mutex::try_lock()` 没有约束**（问题 6，E-1）：`TMutex` 只满足 BasicLockable 时包装仍自称 Lockable，`std::scoped_lock`
     多把锁、`std::try_lock` 据此选中后在头文件内硬错误；同文件 `lock_shared` 一族都有 `requires`。加
     `requires requires (TMutex& m) { m.try_lock(); }`。用例为 `test_copyable_mutex.cpp` 的 `static_assert`：只有 `lock`/`unlock` 的
     `TMutex` 包出来没有 `try_lock`。维护者定：`lock`/`unlock` 与类模板本身不加约束。
165. **`prefix_tree::add(TIter, TIter, v)` 注释说按 `static_cast` 转换，代码是复制初始化**（问题 7，A-2）：`std::byte`、只能显式转换的
     字符单元编译不过；宽字符串插进字节树，用户开 `-Wconversion -Werror` 时在 IOv2 头文件内报错。改为 `static_cast<CharT>(*b++)`。用例
     `PrefixTree.AddConvertsAForeignValueTypeByStaticCast`（`std::byte` 键插进 `char` 树，另有只能显式转换的字符单元）。修前
     `.review/tmp/A/p3_add_conv.cpp` 在 `prefix_tree.h:289` 报错。
     - 用例第一版用 `prefix_tree<unsigned char, int>`：macOS 的 libc++ 弃用 `char_traits<unsigned char>`，`-Werror` 下编译失败，改为 `char` 树。
166. **`sing_temp.h` 多 include 了 `iov2_export.h`**（问题 9，F-1）：从第一个版本起没用到它的任何名字，共享库模式下的副作用是钉住包含它的
     模块，注释没说明。删去。用到 `IOV2_API` 等的 6 个头文件都直接包含 `iov2_export.h`，`messages.h`、`objects.h` 经它们间接包含；包含
     `sing_temp.h` 的 9 个头文件单独编译（加或不加 `IOV2_SHARED`）都通过。只包含 `sing_temp.h` 的模块在共享库模式下不再被钉住。

### 只补文档

167. **注释没写出代码依赖的前提，或与事实不符**（问题 8、10–13 与排版）：
     - 问题 8：`iov2_export.h` 说 `IOV2_EXPORTS` 只在 Windows 上有意义，实际各平台都以它决定是否定义 `s_module_pin`（`16bc71c9` 加入时
       没改注释）；照注释给消费者也定义它，模块不再被钉住，卸载插件后缓存悬空。改为：只能在构建库时定义，各平台都是。
     - 问题 10：`prefix_tree` 类说明写"不是线程安全的"，库内却并发调用同一棵树的 `max_match`（`timeio_details.h` 全进程一份的
       `s_timezone_tree`，locale 之间共享的 timeio facet 里的树）。改为 thread-compatible：const 成员可并发调用，修改须独占，并写明库内
       依赖这一点。A 的 `p6_concurrent_match.cpp` TSan 干净。
     - 问题 11：`clocale_wrapper::ctype_name()` 说交回本类会抛的只有 glibc 上以 `""` 构造一种；以复合名字构造、`LC_CTYPE` 指向没装齐各类别的
       locale 时也抛（`.review/tmp/C/c1_partial.cpp`）。细化条目 142。
     - 问题 12：`clocale_user` 守卫期间本线程调 `setlocale`，POSIX 上改的是全局 locale、守卫结束后仍在，Windows 上只改本线程、守卫结束即丢；
       守卫期间查询的结果也相反（C 在 glibc 与 Wine `/MT` 上实测）。类说明加 `@warning`，两者都写。
     - 问题 13：子进程里重建锁时 `construct_at` 不先析构旧对象（有意，第一期第 10 项），类说明却说任何 BasicLockable 的 `TMutex` 都可用；
       拥有堆资源的 `TMutex` 每个子进程泄漏一份（E 手动推进代数模拟，LSan 报 40 字节）。类说明要求 `TMutex` 的析构没有对象之外的副作用。
     - 排版：`copyable_mutex.h` 一行 151 列（`a7781b05` 漏了重排）、`clocale_wrapper.h` 一行 143 列（`32a71a47`），都已重排。

### 存疑项的处理

168. **只改文档**（存疑 1、2、4、5、6）：
     - 存疑 1：`lru_cache::get` 复制值时抛出，失败的 `get` 已把该项提到最前。`get` 加 `@note`（不用 `@throw`：Doxygen 要异常类型）；`put` 的
       `@note` 按抛出的步骤分别写。`.review/tmp/A/p5_get_copy_throws.cpp` 证实。
     - 存疑 2：`ori_facet_buf` 持锁插入时会驱逐一项，缓存若是被驱逐 conf 的最后一个持有者，conf 就在 `m_mutex` 持有期间析构，它的析构函数
       再调本缓存即自锁死（`.review/tmp/A/p4_evict_lock.cpp` 超时）。库内唯一的调用方 `locale::init` 放入的 conf 析构都是 `= default`。
       维护者定：不支持，类说明加 `@warning`。要改代码就得让 `lru_cache::put` 交出被驱逐的值，为不支持的用法改接口不值。
     - 存疑 4：`shared_ptr_to` 的注释写"指向可转换为 T 的类型"，实际判定的是 `U*` 能否转成 `const T*`（`shared_ptr<int>` 对 `long` 为假，
       `shared_ptr<const Derived>` 被接受）。库内四个使用者都存 `shared_ptr<const X>`，行为正确；改注释。
     - 存疑 5：`stamp_input_iterator` 第三特化的副本共用通道、各带一份记录：两个都回滚，字符放回两次；以 `internal()` 建的内层戳后于外层回滚，
       次序颠倒（`.review/tmp/D/p5_copies.cpp` 剩余输入分别为 `"ababcdef"`、`"cdabef"`）。库内 7 处调用都把返回值赋回原变量，`%EY` 不嵌套
       （条目 65），都满足。类说明补上这两条。
     - 存疑 6：`sing_temp` 的计数不发布单例。main 之后首建的单例，别的线程只经计数或 relaxed 标志得知就构造 init，读 `s_instance` 是数据竞争
       （`.review/tmp/B/p4_publish.cpp` 的 `MODE=1` TSan 报，互斥量交接的 `MODE=0` 干净）。按标准这已在"首建不并发"的 `@warning` 之内，
       但 `s_init_count` 的说明"原子的，因为 init 可能在任意线程上来去"容易让人以为计数能同步。不改代码：把 `s_instance` 改成原子量，
       弱内存序下别的线程仍可能读到空指针而 abort，只是把数据竞争换成 abort。`@warning` 写明之后在别的线程上构造 init 须与首建有
       happens-before，计数的说明写明原子只保证计数正确。
169. **macOS 上 `clocale_load_mutex()` 的首次构造可能与 fork 重叠**（存疑 3，C-S1，后端）：它是函数内静态量，初始化中途别的线程 fork，
     子进程里守卫永远停在"初始化中"，之后载入有名字的 locale 即卡死。与条目 151 给 `c_clocale()` 预建的理由相同，它却没有预建：`"C"`、
     `"POSIX"` 走不加锁的快路径，不碰它，标准流的 locale 为 `"C"`（没设 `LANG` 等，launchd 服务与 GUI 程序常见）时启动不会顺带建好。快路径
     改为先调一次 `clocale_load_mutex()`（只建、不加锁），启动时 `c_clocale()` 即顺带建好。没法让它常量初始化：`copyable_mutex` 的构造要读
     fork 代数，不是 `constexpr`。机制在 Linux 上注入 300 ms 延迟演示过（`.review/tmp/C/f1_guard_fork.cpp`，子进程卡死）；改动在
     `#if defined(__APPLE__)` 里，本机编不到，由 PR 的 macOS CI 编译并跑用例，卡死本身没有在真机上复现。

### 确认无误

- 11 个头文件单独包含（加或不加 `-DIOV2_SHARED`）在 g++、clang++ `-Wall -Wextra -Wpedantic -Wshadow -Werror` 下零警告；没有行尾空白、
  连续空行、CRLF，都以 `\n` 结尾；include 次序与分组合规；hunspell 与通读没有错拼（E、F、协调人）。
- `unordered_key` 文档列出的 33 个类型，g++、clang++、`c++23` 与 `gnu++23` 下判定与文档相符（E）。
- `lru_cache`、`prefix_tree`、`stamp_input_iterator`、`sing_temp` 类注释里的示例原样运行，与注释一致（E）。
- `c_clocale()` 8 线程共用，TSan、ASan 干净（E）；`IOV2_HAS_CHRONO_TZDB`、`IOV2_NO_UNIQUE_ADDRESS` 在各标准库下的判定与注释一致（C）。
- `copyable_atomic` 与 `defs.h` 的承诺没有打出新问题（C、E）。

### 与旧条目的出入

- 条目 153 说 fork 记录"永不析构"：只对 `refresh` 成员成立，记录本身仍登记析构，见条目 159。条目 159 之后记录平凡析构，条目 153 的
  union、空析构函数与子进程里的 `construct_at(&refresh)` 都已删去。
- 条目 155 说 `~T()` 里经 `s_instance` 读 `m_exit_hook` 合法（[class.cdtor]）：在 `sing_temp<T>` 之后析构的基类里不成立，见条目 161；
  现在 `init()` 不读单例。
- 条目 142 所说 `ctype_name()` 交回时会抛的唯一情形不全，见条目 167。
- 行号漂移（A）：`lru_cache` 压回循环现在在 `:500–508`，`reserve_limit` 在 `:408`。（第十二轮更正：那段循环在 `prefix_tree.h`，见第十二轮
  「与旧条目的出入」。）

## 第十二轮（2026-12-20，基于 `447c936a`）：`common/`

范围：`include/IOv2/common/` 下 11 个头文件，顺调用链看 `platform/` 后端；A–D 按文件分工，范围互不重叠，四人用了不同类型的 agent。
上一轮之后的修复提交 `ed61cffe`、`9dab5b90`、`4ed13b32`、`c02ed878`、`b1301095`、`6e6a11d2`、`c0dd1481`、`d8956883`、`4e8fbcd4` 都逐行
核对、跑了探针，没有发现修复引入的问题。确认 5 项（C-1、C-2、C-3、D-1，以及协调人在 Windows clocale 重构的 PR 0 差分探针里查到的 C-4），
存疑 4 项都已在真机上定案（并入 C-1、C-2，或升为 C-3，或确认无误）。全部已修（条目 170–176），PR #658–#664 都已于 2026-12-21 至 12-22 合并。

| 代号 | 分工 | 确认 | 存疑 |
|---|---|---|---|
| A | `lru_cache.h`、`prefix_tree.h` | 0 | 0 |
| B | `copyable_mutex.h`、`copyable_atomic.h`、`sing_temp.h`（含 fork 后端） | 0 | 0 |
| C | `clocale_wrapper.h`、`iov2_export.h`、`defs.h`（含 clocale/env 后端） | 3（含由存疑升级的 C-3） | 4，都已定案 |
| D | `stamp_input_iterator.h`、`metafunctions.h`、`iochannel_defs.h` | 1（由存疑 D-S1 升级） | 0 |

C 的三项与 C-4 的修法，是把 Windows clocale 后端改成不切换、也不起任何线程（条目 175）：维护者定删除公开类 `clocale_user`；locale 在调用
线程上以 `_wcreate_locale` 构造，名字、代码页等读 UCRT 未公开的内部数据 `__crt_locale_data`（方案 2）；布局自检不符时抛 `io_error`，
不设后备。

### 已修复

170. **`stamp_input_iterator` 的步数 `m_pos` 用被包装迭代器的 `difference_type` 计数，差值类型很窄时回绕，回滚方向随之反了**（D-1，原存疑
     D-S1）：`std::weakly_incrementable` 允许 `difference_type` 是 `signed char` 一类，净前进 128 步后 `++m_pos` 回绕成负数，`rollback()` 改为
     继续往前走；`int` 时越过 `INT_MAX` 是有符号溢出（不现实，但同一根因）。两个特化（steppable_back、双向）都有。`.review/tmp/D/p5_edges.cpp`
     (b)：前进 128–290 步后回滚都落在偏移 256，正确应为 0。
     - 修法（PR #658，`163f0d45`）：内部计数改用 `detail::stamp_steps_t`，只在内建整数类型比 `ptrdiff_t` 窄时换成 `ptrdiff_t`，否则沿用原类型
       （`iota_view<long long>` 一类的差值是比 `ptrdiff_t` 更宽的整数类类型，无条件改反而变窄）。双向特化的 `ranges::advance(m_internal, -m_pos)`
       改为分段前进。对外的 `difference_type` 不变。
     - 用例 `RollbackCountsPastANarrowDifferenceType`，两个特化各测一次，在旧头文件下失败。
     - 第一版写了 `std::numeric_limits<…>::max()`，CI 的 windows.h-first 检查失败（`<windows.h>` 的 `max` 宏），补提交 `bffe3d4a` 改成
       `(std::numeric_limits<…>::max)()`。此后推送改了公开头文件的分支前，本机先用 clang-cl `/Zs` 先包含 `<windows.h>` 复现这一步。
171. **Windows：`ctype<wchar_t>::narrow` 把映射到字节 0xFF 的字符当成"无法窄化"**（C-4，`facet/` 里，不在 C 的原始范围）：UCRT 的 `wctob`
     把结果当带符号的 `char` 返回，字节 0xFF 得 -1，与 `EOF` 相同；其它高位字节经 `static_cast<char>` 恰好还原，只有 0xFF 出错。几乎所有单字节
     代码页都有这个字符（1252 的 ÿ、1251 的 я；真机 151 个可用 locale 与代码页里 141 个）。glibc、macOS 按标准返回 `unsigned char` 的值，
     不受影响。真机 run 50715328335（windows-2022/2025，`/MD`、`/MT` 一致）：`wctob` 对 1252 的 U+00FF、1251 的 U+044F 返回 -1，`wcrtomb_s`
     给出单字节 0xFF。
     - 修法（PR #659，`410f8569`）：不看 `wctob` 的返回值，改用 `wcrtomb_s`，结果恰为 1 个字节时取它。用例 `CtypeWchar.CodePageLocalesNarrowToByteFF`。
     - 条目 175 之后经 `detail::clocale_ops::wctob`（`_wctomb_s_l`），写法相同。
172. **Windows：处于 per-thread 模式的线程 `LoadLibrary`/`FreeLibrary` 一个含标准流对象的 DLL 会死锁；`clocale_user` 同样**（C-1，含原存疑
     C-S1）：后端在调用线程处于 per-thread 模式时，起帮手线程确认它的 locale 放得回（`clocale_can_put_back` → `clocale_on_own_thread`），持有
     加载器锁时 `join` 即死锁。条目 113 把这写成构造函数的已知限制，只列了"自己在 `DllMain` 或静态初始化里构造"，下面四种落在契约之外：
     - (a) header-only 的 DLL 只要包含 `<IOv2/io/objects/objects.h>`，CRT 就在 `DLL_PROCESS_ATTACH` 里构造标准流，经 `c_clocale()` 与数值、货币
       facet 的守卫走到后端；DLL 作者没写构造代码，也管不了宿主线程的模式。
     - (b) `clocale_user` 在 per-thread 模式下同样起线程，文档没有加载器锁的警告。
     - (c) `FreeLibrary` 时的静态析构、`DLL_PROCESS_DETACH` 也持锁，注释没有列出。
     - (d) 共享库模式：插件链接 `iov2.lib`，`LoadLibrary` 插件时连带载入 `iov2.dll`，其静态初始化（`src/iov2_objects.cpp`）构造标准流，同 (a)。
     - 证据：Wine 11 矩阵（`.review/tmp/C/dll/`）与真机（probe/r12-doubts，run 50709298137，windows-2022、windows-2025，cl.exe，与 Wine 逐格一致）：
       `/MD`、宿主 per-thread 时，只含标准流的插件载入即挂住，`FreeLibrary` 时 mode 1–8 全部挂住；`/MT` 只有 DLL 自己进入 per-thread 模式的
       mode 7、8 在卸载时挂住；共享库 `s1_plugin.dll` 在 `pt=1`、`pt=2` 时挂住。微软推荐的线程安全用法正是 per-thread locale，这类插件宿主常见。
     - 修法：PR #660（"C" 的格式化与解析经 `_l` 函数，不进守卫）、PR #661（构造在调用线程上以 `_wcreate_locale` 完成，不切换、不起线程，修 (c)
       里的构造）、PR #663（numeric、monetary 读 locale 自己的 `lconv`，标准流的初始化不再进守卫，修 (a)(d)）、PR #664（删 `clocale_user`，修 (b)）。
       维护者没选报告给的"只改文档""让 `"C"` 免检""检测加载器锁""推迟标准流的 locale 构造"。
     - 用例：新套件 `io.objects.loader_lock`（`test/io/objects/loader_lock/`，只在 Windows）：宿主在全局模式、per-thread 模式加 `Japanese_Japan.932`、
       单纯 per-thread 模式下载入并可选卸载只含标准流的 DLL，60 秒未结束算挂住；只有 `/MD` 会挂，所以在 windows-msvc 各配置里有效。
     - 真机对照（探针分支 `probe/pr4-loader-lock`，run 51132286258、51132135087，windows-2022、windows-2025，均已删除）：main 当时的头文件在 `/MD`、
       `/MDd` 下 per-thread 两种模式载入与卸载都挂住，PR 4 全部正常，全局模式两者都正常。Wine 上 `/MD` 的 DLL 一载入就 abort（内置 msvcp140 缺
       `__std_tzdb_get_sys_info`），本机验证不了挂住。
173. **链接 `threadlocale.obj` 后，`_configthreadlocale(0)` 报全局模式，线程却各有各的 locale；构造、复制、守卫之后调用线程的 C locale 被
     改掉**（C-2，含原存疑 C-S3）：`threadlocale.obj` 是微软"Link options"文档列出的链接选项，CRT 启动时以 `_configthreadlocale(-1)` 让每个
     线程用自己的 locale（新线程从 `"C"` 起），模式却一直报 2，`_configthreadlocale(2)` 也回不到跟随全局。后端认定"报 2 即跟随全局"，不保存
     名字、恢复时只改模式，线程停在后端最后设的 locale 上，之后 `printf`、`strtod` 等都按它运行，没有异常可查；库内每次数值格式化都会走到。
     其它取值（`_ENABLE/_DISABLE_PER_THREAD_LOCALE_GLOBAL`、`_NEW`）在 UCRT 里是无效参数，造不成这种状态（`.review/tmp/C/glob/g2.cpp`）。
     - 证据：`.review/tmp/C/glob/g1.cpp` 以 `/MT` 在 Wine 下（静态链入的是真 UCRT 代码）与真机 `/MD`、`/MT` 逐行相同：主线程设
       `German_Germany.1252`，构造 `"Japanese_Japan.932"` 的 wrapper 后读回 `LC_COLLATE=C;LC_CTYPE=Japanese_Japan.932;…`，守卫与复制之后都
       停在那里；链接 `threadlocale.obj` 与显式 `_configthreadlocale(-1)` 一样。Wine 自己的 ucrtbase（`/MD`）不实现 `-1`，看不出问题。
     - 修法：PR #664，库不再切换任何线程，报告给的"不论旧模式都记名字""判出 `-1` 状态""文档写明不支持"都不再需要。
     - 用例：新套件 `common.threadlocale`（`test/common/threadlocale/`，Windows 上链接 `threadlocale.obj`，别处跳过）：先确认 CRT 处在上述状态
       （模式报 2、新线程从 `"C"` 起），再在 `German_Germany.1252` 的线程上构造、复制 wrapper，读 numeric、monetary、timeio 的数据，在 `"C"`
       下格式化浮点数，经 `clocale_ops` 转换 932 的字符，每步之后线程 locale 都不变。
174. **header-only DLL 被 `FreeLibrary` 时，其它仍在运行的线程里的 `thread_local answer_list` 不再析构，每个线程每次卸载泄漏一份**（C-3，
     原存疑 C-S4）：`clocale_can_put_back` 在 per-thread 线程上首次问询时构造 `static thread_local answer_list`（`std::vector`，每项一个名字与
     五个 `std::wstring` 的标识）。MSVC 把它的析构登记在本模块的线程退出回调里，`DLL_PROCESS_DETACH` 只析构调用 `FreeLibrary` 的那个线程的
     一份，别的线程之后退出时模块已不在。插件反复载入卸载时泄漏随"卸载次数 × 碰过它的存活线程数"增长；不崩溃。
     - 证据：真机 `.review/tmp/C/real/s4_host.cpp` + `s4_plugin.cpp`（`/MDd`，`_CrtMemCheckpoint`，200 轮）：先让线程退出再卸载为 0；先卸载再
       让线程退出 `leaked_blocks=1800 leaked_bytes=83200`，每轮 9 块、416 字节。
     - 修法：PR #664，问询与缓存随切换机制一起删除。
175. **Windows clocale 后端改为不切换、不起任何线程**（条目 172–174 的共同修法，连同条目 171 的写法；PR #660–#664）：
     - 构造（PR #661）：调用线程上 `_wcreate_locale`，各类别的 NLS 名、代码页、读回的名字从 `_locale_t` 的 `__crt_locale_data` 读出（镜像为
       `clocale_ucrt_data`；Windows SDK 10.0.10240 到 10.0.26100 的 UCRT 源码里布局相同）。每进程第一次构造时在 `"C"`、`"en-US"` 上自检一次
       （PR #663 起连同两者的 `lconv`；不查 `"C"` 的 `frac_digits`：程序里只要有一个目标文件以无符号 `char` 编译，UCRT 就把它设成 255 而不是
       `CHAR_MAX`，第一版因此在 Wine 上自检失败），不符即抛 `io_error`，不设后备。Wine 自带的 `ucrtbase.dll` 布局不同：以 `/MD` 在 Wine 下运行的
       程序构造有名字的 locale 都抛，`/MT` 不受影响。复制不再调用 CRT，以引用计数共用建好后不变的 locale。
     - 名字规则不变：每次解析前先让 CRT 忘掉调用线程上次解析的名字（`clocale_forget_parsed`，解析一次 `"en-US"`），CRT 拒绝的类别即拒绝整个
       名字；复合名字按 `clocale_categories` 的次序重新拼好、去掉修饰符再交给 CRT，仍有 131 个字符以上的值即拒绝（CRT 的解析器会终止进程）。
       名字一律用宽字符（quc 的 `Kʼicheʼ` 窄化后读不回）。分配失败只经 `clocale_crt_create` 看 errno，一律抛 `std::bad_alloc`（条目 130 的做法）。
     - 转换（PR #662）：`code_cvt` 与宽字符 `ctype` 经 `detail::clocale_ops`，Windows 上把 locale 交给 `_mbtowc_l`、`_isleadbyte_l`、`_wctomb_s_l`。
       PR 0 真机差分（run 50715328335）：全部 140 个已装代码页的全部一、二字节输入与全部宽字符，结果都与切换线程时相同；用例
       `CodeCvtCrtOps.TheLocaleFunctionsAreTheThreadLocaleOnes` 在 Windows CI 上对照新起的 per-thread 线程重复这一比对。per-thread 模式下每次
       `narrow` 从约 115 µs 降到约 15 ns。
     - 数值（PR #660、#663）：`"C"` 下的浮点格式化与解析经 `__stdio_common_vsprintf`（C99 `snprintf` 语义）与 `_strto*_l`（真机 282 例与线程
       locale 版相同；每个值约 0.8 µs（全局）、13 µs（per-thread）降到 0.2 µs）。numeric、monetary 的标点读 `__crt_locale_data::lconv_data`
       （`clocale_lconv`），即切换后 `localeconv()` 给的那一份；timeio 本就经 NLS 按名字读。后端读取函数改为接受 `clocale_wrapper`，
       `numeric_snapshot`、`monetary_snapshot` 删去。
     - 删除（PR #664）：公开类 `clocale_user`（源代码不兼容，不经弃用期；替代为 POSIX 的 `uselocale(wrapper.handle())`、Windows 的
       `_configthreadlocale` 与 `setlocale`），以及 `clocale_saved`、`clocale_enter_thread_mode`、`clocale_put_back*`、`clocale_restore`、
       `clocale_switch_to`、`clocale_on_own_thread`、`clocale_can_put_back`、`clocale_crt_set`、`clocale_forget` 与 `windows_clocale` 的
       `all_name`、`all_read_back`、`id`（共享库模式下布局再次改变）。POSIX 后端的五处改用库内部的 `detail::posix_locale_scope`（`uselocale`）。
     - 构造时不再为切换准备 LC_ALL 名字（协调人在 PR 5 里定，PR 说明中写明）：那个名字只供切换，去掉后构造少三次 `_wcreate_locale`，也不再
       因找不到"任何线程都切得回"的名字而拒绝 locale。仍保留 `ctype_name()` 的那一步：候选依次为读回名、调用方给的名字、`clocale_bcp47_name`、
       缩写，须在任何线程里构造得回同一个 `LC_CTYPE`，否则 `io_error`。
     - clang-tidy（两个作业共用的 `bugprone-unsafe-functions.CustomFunctions`）：PR #662 禁线程 locale 的多字节函数，PR #663 禁 `localeconv`，
       PR #664 禁 `setlocale`、`_wsetlocale`、`_configthreadlocale`；POSIX 后端在 scope 下的调用 NOLINT。
     - 用例改动：`EverySystemLocaleIsTheOneSetlocaleGives` 逐个核对全部系统 locale（BCP-47 名、`.utf8`、缩写）与新线程上 `setlocale` 的结果；
       `ClocaleCrtAllocFailureNoThread.TheLibraryStartsNoThread` 查构造、复制、解析原生名不在别的线程上分配；守卫的用例与帮手线程的分配失败
       套件随 PR #664 删去，分配失败扫描改查"调用线程不变、在别的线程上复制得到同一个 locale"。
176. **重构途中另外查到的两个 Windows 问题**（PR #662）：
     - `code_cvt` 以双字节代码页（932、936 等）读入时读到输入末尾之外：UCRT 的 `mbrtowc` 遇到前导字节按 `strlen(s)` 算输入长度，`in_helper`
       交给它的数据不以 NUL 结尾，一直读到内存里某处的零字节，数据之后紧接着不可读页时崩溃。`clocale_ops` 至多读一个字符的两个字节；用例
       `CodeCvtCrtOps.ACharacterAtTheEndOfTheInputIsReadNoFurther`（旧头文件崩溃）。前导字节后跟无效尾字节时先把 `*wc` 置 U+0000：UCRT 不管
       `MultiByteToWideChar` 留下什么都返回 2，真 Windows 上留下的是缺省字符，Wine 上什么也不留，`in_helper` 会把两个字节当移位序列放过。
     - GB18030（54936）与 ISCII（57002–57011）：`_wcreate_locale` 接受它们，Windows 却拒绝 UCRT 交给 `MultiByteToWideChar`/`WideCharToMultiByte`
       的标志，这样的 locale 里连 `'A'` 也转换不了。PR #661 之前是碰巧被拒（`setlocale` 设上之后窄化不了它报出的名字，返回空），由上面的
       差分用例在 Windows CI 上查出（参照线程的 `setlocale` 返回空）。现在构造时把 `L'A'` 经 `_wctomb_s_l` 转出再经 `_mbtowc_l` 转回，回不来
       即拒绝（不比较字节 0x41：EBCDIC 里那不是 `'A'`）。用例 `ACodePageTheCrtConvertsNothingInIsRefused`，Windows 确实能转换时（Wine）跳过。

### 存疑项的处理

177. **C 的四项存疑都在真机上定案**（probe/r12-doubts，run 50709298137，windows-2022、windows-2025，cl.exe，每次运行套 20 秒超时、C-S4 为
     300 秒；源码、驱动与结果当时存在 `.review/tmp/C/real/`）：
     - C-S1，共享库模式下动态载入 `iov2.dll`：成立，per-thread 线程载入时挂住，并入条目 172 作 (d)。
     - C-S2，进程退出（不 `FreeLibrary`、从 `main` 返回）时在 DLL 析构里起帮手线程：不会死锁。到了 DLL 的静态析构与 `DLL_PROCESS_DETACH`
       里，原处于 per-thread 模式的宿主线程 `_configthreadlocale(0)` 报全局模式，就地完成、不起线程；DLL 自己在退出期进入 per-thread 模式时
       `std::thread` 失败、换成 `std::bad_alloc` 抛出，构造函数的注释已写明。条目 175 之后已无帮手线程。
     - C-S3，C-2 在 `/MD` 下：成立，与 `/MT` 逐行相同，并入条目 173 的证据。
     - C-S4，卸载 DLL 时 `thread_local` 缓存泄漏：成立，升为条目 174。

### 确认无误

- A：`lru_cache` 大容量扩容时分配失败（（八）待办）：`.review/tmp/A/p2_big_rehash.cpp`，`<long,long,100003>`、`<string,long,70001>`（都大于
  `reserve_limit`，映射不预留、多次 rehash），每次 put 逐点注入，失败后查 bucket_count 不变、未满时原样、已满时原样或恰好少了 LRU 项，rehash
  失败时全量交叉检查链表与映射。g++/libstdc++、clang++/libstdc++、clang++/libc++ 23.1.6，clang-cl `/MT`、`/MD`（Wine）都 `bad=0`；把 `catch`
  里的 `erase` 删掉即段错误。仓库里仍没有用例（见「本清单未覆盖的范围」）。
- A：`lru_cache` 逐点注入（第八轮 `p2_inject` 的重写，`.review/tmp/A/p1_inject.cpp`）：9 种实例、容量 1–5、4 个种子 × 1500 次随机操作，含两种
  值别名与移动往返，与参考模型比对，失败后只接受注释允许的状态。Linux 三种配置 `points=44049 bad=0`，clang-cl `/MT`、`/MD` 也是 0；两个突变
  都被查出。边界容量 1 与 `SIZE_MAX` 正确（后者不预留，避开条目 68 的 2^64 转换）。
- A：`prefix_tree` 向量构造的上界恰在边界（`bool` 2/3、`signed char` 128/129、`unsigned char` 256/257、`char16_t` 65536/65537）按预期，中途抛出时
  LSan 无泄漏；条目 165（`static_cast`）、条目 162（`std::copyable`）逐行核对。`std::byte` 能作 `add` 的外来值类型、不能作 `max_match` 的输入，
  只是编译期不对称。（七）`-ffast-math` 一项成立，细化：g++ 在 -O0 下就折叠 `!(key == key)`，clang 只在开优化时折叠；fast-math 下 NaN 的 `==`
  本身不可预期，被驱逐时不一定走到 `erase(end())`。仍属调用方违约。
- B：条目 159 的修复：`.review/tmp/B/msan_exit.cpp`（header-only，含 `FORK=1` 的子进程变体）与共享库镜像 `msan_lib.cpp` + `msan_main.cpp`，修前
  三种情况都在 `copyable_mutex.h:460` 报未初始化读，修后干净。
- B：`copyable_mutex` 的内存序（（十）待办）关闭，两种独立证据都做了变异对照：TSan（`.review/tmp/B/tsan_order.cpp`）真头文件 0 报告，把
  `:503`/`:523` 或自旋锁 `:52`/`:55` 改成 relaxed 即报 49–85 条 race；GenMC v0.20（`.review/tmp/B/genmc/m1_rebuild.c`、`m2_parent.c`）在 RC11、
  IMM、ARMv8 下全部 `No errors`，把 `:193`/`:277` 改成 relaxed 6 种组合全部断言失败，只改 `:282` 仅在"一个线程建标记页失败、另一个成功"时于
  RC11 下失败，与 `:279–281` 的注释一致。
- B：`fork_refresh_lock` 子进程回调放锁的时机、比 IOv2 早登记的回调加锁时的次序都正确，acquire 与 release 都必需，常量初始化与平凡析构在两种
  模式下成立，父进程从不取这把锁。跨 fork 的多线程重建压力（`.review/tmp/B/stress.cpp`：父进程 3 线程 × 4 种 `TMutex`，fork 200 轮，子进程
  6 线程同时重建，重建中再 fork 孙进程）clang ASan、无消毒器版各 5×200 轮 0 失败、0 卡死；g++ ASan 版偶发卡死，是 GCC 16 libasan 的问题。
- B：自旋锁遇实时线程（（十一）待办）实际跑出（`.review/tmp/B/rt_spin.cpp`，经 rtkit 拿 `SCHED_RR`）：自旋版 322 ms 后被 `RLIMIT_RTTIME` 杀掉，
  持锁的低优先级线程一直没再跑；阻塞对照 153 ms 结束。文档已写明不支持，不列为问题。条目 164、161 逐行核对；`copyable_atomic.h` 没有改动。
- D：用户设备"末尾要读一次才知道"（（十）待办，限 stamp）：`.review/tmp/D/p1_lazy_eof.cpp`，两种设备 × 分块大小 × 是否缓冲 × 每个停止位置共
  17220 例，比较、`saw_eof` 的置位与撤回、`--`、回滚都正确；在末尾解引用或自增抛 `eof_error`、之后回滚抛 `cvt_error`，类注释已写成契约。
- D：`%EY` 经 stamp 两个单趟特化回滚，逐前缀与双向参照一致（`p2_era_scan.cpp`，`runs=6180 bad=0`，不回退的突变 `bad=180`）。流级逐位置扫描
  （（十）待办，只覆盖经过 stamp 的 `%E` 路径）：libstdc++ 与 libc++ 23.1.6（含 `_LIBCPP_HARDENING_MODE_DEBUG`）p3（6 个纪元 locale，4880 例）、
  p4（rigged 纪元，1020 例）`bad=0`；MSVC STL（clang-cl + Wine）p1、p2、p4 的 `/MT`、`/MTd` 与 p1 的 `/MD` `bad=0`。
- D：`rollback()` 抛出后再调一次可接着压回（`:572–585` 的承诺，此前无人实测）：`p6_rollback_retry.cpp` libstdc++ `throws=36 bad=0`、libc++
  `throws=26 bad=0`，"先出记录再压回"的突变 `bad=18`。条目 160 的拷贝赋值（自赋值、跨通道）、条目 163 的 `std::copyable` 约束（`TSent == TIter`
  经 `%EY` 递归也能编译、停点正确）、ichannel 特化 `++` 的步骤顺序都核对过；三个头文件单独包含在 `-Werror` 下零警告。
- C：条目 169 的修法在 Linux 镜像上实测有效（`.review/tmp/C/f169/probe.cpp`：`__APPLE__` 分支换成探针宏，`clocale_load_mutex()` 首次构造时注入
  300 ms 延迟后 fork；g++、clang++ ASan/UBSan 下改后 PASS、改前 HANG）。不建 `"C"` 的变体改前改后都挂住，是注释写明的前提。
- C：当时的 Windows 后端（条目 175 之前）的多点分配失败在真 UCRT 上做了宽度内穷举（`.review/tmp/C/p3/p3_exhaust.cpp`，首点全量）：`/MT` 用例 0
  宽度 30 约 26 万次、用例 0–3 宽度 12 约 14 万次、用例 4–13 宽度 6 约 16 万次，`/MD` 用例 0–13 宽度 4 约 1.9 万次，全部 `bad=0`。错误路径的
  内存安全在 Linux 上用 mock UCRT 原样编译仓库的 Windows 后端（`.review/tmp/C/mock/`，模拟 errno 与三种失败形状，另替换 `operator new`）：
  1454 次运行在 ASan/UBSan/LSan 下干净，帮手线程 32 次 `bad=0`；只覆盖 IOv2 一侧。条目 175 之后后端已不调 `_wsetlocale`，这两项的对象已不存在，
  分配失败由仓库用例 `test/common/crt_alloc_failure/` 承担。
- C：加载器锁下的全局模式线程，在 DllMain attach/detach、DLL 静态构造与析构里构造、复制 wrapper、建守卫，全部正常（Wine，`/MD`、`/MT`）。复合名字
  交给 CRT 解析器的只会是 CRT 自己读回的名字，NLS 名字上限 85，远小于会终止进程的 131（读码与推理）。`77bee910` 的注释改动与代码一致；
  `defs.h`、`env_backend.h` 没有改动。

### 与旧条目的出入

- 条目 113 的切换机制（LC_ALL 名字的 settle、按名字切回、帮手线程确认放得回）随条目 175 全部删除；它写下的已知限制"per-thread 线程第一次遇到
  某个 locale 要起线程，持有加载器锁时会死锁"不再存在，构造函数的注记改为持有加载器锁时也可以构造。仍成立的只有"同一线程刚解析过的名字
  总能往返"这一 UCRT 行为：`ctype_name()` 的候选仍要先 `clocale_forget_parsed` 再核对。
- 条目 122 的 `clocale_settle`（以 `"en-US"` 冲缓存、凭 `clocale_is` 认定）已改为只为 `LC_CTYPE` 核对候选，用 `_wcreate_locale` 与内部数据，
  不再切换线程；`clocale_is`、`clocale_identify` 已删除。
- 条目 130 的 errno 判别仍是做法，但只剩 `_wcreate_locale` 一处（`clocale_crt_create`），`clocale_crt_set` 与 `_wsetlocale` 的调用都已删除。
- 条目 154 的 `thread_local` 缓存与 `answers_gone` 标志随条目 174 删除。
- 条目 167 问题 12（`clocale_user` 守卫期间调 `setlocale` 的 `@warning`）随 `clocale_user` 删除。
- 第十一轮「与旧条目的出入」末项"`lru_cache` 压回循环 `:500–508`"有两处不对：那段循环在 `prefix_tree.h`，第十二轮时在 `:507–515`；
  `reserve_limit` 当时在 `lru_cache.h:416`。（A）
- 条目 156 引用的 `lru_cache.h:236`，第十二轮时在 `:240`。（A）
- 第八、九轮记录的行号漂移（B）：`sing_temp.h:256–265`、`:236–244` 现对应 `:258–265`；`get()` 原记 `:295`，现在 `:319`；
  `posix/fork_backend.h:152–155`、`:184–188` 现为 `:269–270`（代码）与 `:222–224`（注释）。
- 第七轮记录的 stamp ichannel 特化行号漂移（D）：成员哨兵比较 `:547` 现在 `:566`；`default_sentinel_t` 构造 `:485` 现在 `:494`。
- （十）一项的 `.review/tmp/B/stress.cpp`，条目 159 的 `p1_msan_exit.cpp`、`shared/mirror_lib.cpp`，条目 169 与（十一）的
  `.review/tmp/C/f1_guard_fork.cpp` 都已随旧的 `.review/` 删除；第十二轮重写为 `stress.cpp`、`msan_exit.cpp`、`msan_lib.cpp`、`msan_main.cpp`、
  `tmp/C/f169/probe.cpp`。（B、C）
- 条目 75、77、86 等提到的 `clocale_readable_ctype_name` 已不存在，对应逻辑是 `clocale_pick_ctype_name` 与 `clocale_ctype_spellings_of`。（C）
- （十一）把 DllMain 一项写成"加锁、起帮手线程是否死锁"：Windows 后端从不加锁（`clocale_load_mutex` 只在 macOS 分支），当时只有起帮手线程
  一途；条目 175 之后连这一途也没有了。（C）

## 第十三轮（2026-12-22，基于 `292bda17`）：`common/`

范围：`include/IOv2/common/` 下 11 个头文件，顺调用链看 `platform/` 后端；A–D 按文件分工，E 看全部 11 个文件的 include、格式、拼写与注释
引用，五人用了不同类型的 agent。上一轮之后的提交（PR #658–#664）逐行核对过：Windows clocale 重构引入了 C-1、C-2 与 C-S2，D-1、D-S1 在
PR #658 之前就有。确认 9 项、存疑 12 项，都已处理（条目 178–186），PR #666–#669 于 2026-12-22 至 12-24 合并。

| 代号 | 分工 | 确认 | 存疑 |
|---|---|---|---|
| A | `lru_cache.h`、`prefix_tree.h` | 1 | 1 |
| B | `copyable_mutex.h`、`copyable_atomic.h`、`sing_temp.h`（含 fork 后端） | 1 | 3 |
| C | `clocale_wrapper.h`、`iov2_export.h`、`defs.h`（含 clocale 后端） | 2 | 2 |
| D | `stamp_input_iterator.h`、`metafunctions.h`、`iochannel_defs.h` | 1 | 1 |
| E | 全部，include、格式、拼写、注释引用 | 4（都是注释） | 5（E-S1–E-S5） |

### 已修复

178. **Windows：用户改过 en-US 的区域格式时，布局自检失败，此后每个有名字的 locale 都抛 `io_error`**（C-1，含存疑 C-S1；PR #661、#663
     引入）：自检把 en-US 的 `lconv` 与代码页同写死的值（`","`、`"$"`、`frac_digits == 2`、1252 等）比较。UCRT 构造 en-US 时调 `GetLocaleInfoEx`
     不带 `LOCALE_NOUSEROVERRIDE`，en-US 是用户缺省 locale 时拿到的是用户在"区域 → 其他设置"里改过的值。改了千位分隔符或货币位置，
     自检即为假，结果按 static 缓存到进程结束，`de-DE`、`""` 等全部抛出，报错还把原因指向 UCRT 版本。
     - 证据：Wine `/MT`（`.review/tmp/C/p3_user_override.cpp`）与真机（探针分支 `probe/r13-user-override`，run 51213099933，均已删除；
       windows-2022、windows-2025 × `/MT`、`/MD`，cl.exe，四格相同）：初始四个名字都建成；`LOCALE_STHOUSAND` 改为空格、或 `LOCALE_ICURRENCY`
       改为 `"1"` 后四个都抛；改回后恢复。CRT 读出的就是改后的值，说明布局读对了，错的是期望值。
     - 修法（PR #666，`15eeb5e0`）：en-US 的宽字符小数点、千位分隔符、货币符号与 NLS 同一时刻的回答比较，三个代码页与 `clocale_ansi_code_page(L"en-US")`
       比较；`frac_digits`、`p_cs_precedes` 由 UCRT 自己换算，不再核对；另加核对 `"C"` 的宽字符小数点。系统级"Beta: 使用 Unicode UTF-8"
       打开后 en-US 的代码页可能是 65001（C-S1），也由此一并解决，但没有在真机上验证（见「本清单未覆盖的范围」）。
     - 用例 `ClocaleWrapperWindowsDeathTest.TheLayoutCheckTakesTheUsersOwnEnUsFormats`：改当前用户的设置，在新进程里构造，再改回。会动用户
       设置，所以只在 `GITHUB_ACTIONS=true` 且用户缺省为 en-US 时运行；在旧头文件下失败。
179. **`copyable_mutex` 的构造无条件 `noexcept`，`TMutex()` 抛出即终止进程；对 `TMutex` 又是默认初始化**（B-1，存疑 B-S2）：
     - B-1：默认、拷贝、移动构造都写死 `noexcept`，`boost::mutex` 一类构造会抛的 `TMutex` 遇资源不足时走 `std::terminate`，类型特性也报错。
       改为 `noexcept(std::is_nothrow_default_constructible_v<TMutex>)`（PR #667，`6357db9d`）。libc++ 的 `std::recursive_mutex` 默认构造
       没有声明 `noexcept`，macOS 上 `copyable_mutex<std::recursive_mutex>` 因此不再是 nothrow；`detail::io_lock` 自己的构造仍写 `noexcept`，
       流类型不变，那里互斥量创建失败仍会终止进程。用例 `CopyableMutex.AThrowingMutexConstructorReachesTheCaller` 与一组特性断言。
     - B-S2：fork 后的重建（`construct_at`）是值初始化，构造函数却是默认初始化，默认构造平凡的 `TMutex`（只有一个整数成员的自旋锁）读到
       内存里原有的内容，可能一开始就像是锁着的；MSan 报 use-of-uninitialized-value（`.review/tmp/B/b2_msan.cpp`）。改为 `m_mutex()`
       （PR #668，`cb905374`）。用例 `CopyableMutex.ATrivialMutexStartsUnlockedInUsedMemory`。
180. **`lru_cache` 的值类型约束放行引用类型，实例化在头文件内部报错**（A-1，与条目 148、162 同型）：`std::copy_constructible<int&>` 为真，
     类内的 `const TV*` 成了指向引用的指针。加 `std::is_object_v<TV>`（PR #667）；没有改用 `std::copyable`，那会挡掉条目 148 有意保留的 const 值。
     用例是 `test_lru_cache.cpp` 的概念断言。
181. **`stamp_input_iterator` 双向特化的 `rollback()` 有两处边界错误**（D-1，存疑 D-S1；steppable_back 与 ichannel 两个特化没有）：
     - D-1：`-m_pos < most ? -m_pos : most` 先取负再比较，计数为类型最小值时有符号溢出（理论性，要净后退 `LLONG_MAX + 1` 步）。改为
       `m_pos > -most ? -m_pos : most`（PR #667）。用例 `StampInputIterator.RollbackFromTheMinimumCountDoesNotOverflow`，旧头文件下 UBSan 报错。
     - D-S1：步数在 `std::ranges::advance` 返回后才扣，非随机访问的迭代器中途抛出时，已退的步数留在计数里，再调一次会退过起点（从 100 出发
       停在 96、97）。改为非随机访问时逐步移动、逐步计数，随机访问时直接 `+=`/`-=`，文档写明抛出后可再调一次接着移动（PR #668）。库内没有
       重试的调用方，CHANGELOG 不列。用例 `StampInputIterator.ARollbackThatThrewCarriesOn`。
182. **注释与代码不符**（C-2、E-1–E-4；PR #666、#667）：
     - Windows 后端 `time_cp` 的说明与 `clocale_widen_name` 的"在线程的 locale 改变之前调用"都是 PR #661 重写前的旧做法。
     - ichannel 特化的说明提到并不存在的"ichannel_iterator 概念"（实际约束是 `specialization_of<ichannel_iterator>`），又说 `putbackc()`
       永不失败（实为不因回退区满而失败，扩容时内存耗尽仍会抛出）。
     - `c_clocale()` 的 `@throws` 后面没有异常名，Doxygen 把说明文字当成异常名；`defs.h` 里的 `honours` 改为美式拼写。

### 存疑项的处理

183. **`clocale_lconv` 不经布局自检就读 `"C"` 的内部数据**（C-S2，PR #669，`77202baa`）：`clocale_create_c` 有意不自检，布局不符的 UCRT 上
     `"C"` 照样能用；但 `clocale_lconv` 对任何句柄都按镜像去读，Wine 自带的 `ucrtbase.dll`（`/MD`）上读到野指针、page fault。库内 numeric、
     monetary 遇到 `"C"` 直接用内置缺省，没有公开路径走得到。
     - 修法：`clocale_lconv` 先调 `clocale_check_layout`，不符时抛 `io_error`，不再是 `noexcept`。构造 `"C"` 仍不自检。自检的 static 每个模块
       一份，注释与 CHANGELOG 的"每个进程一次"改为"每个模块一次"。
     - 用例 `ClocaleWrapperWindows.TheLconvOfCIsReadOnceTheLayoutIsChecked` 只覆盖布局相符的情形；不符的情形只有探针
       （`.review/tmp/C/p1_c_layout.cpp`，Wine `/MD`：改前崩溃，改后抛 `io_error`），CI 上没有布局不同的 UCRT。
184. **`copyable_mutex` 不转发限时加锁**（B-S1，PR #669）：用例与类说明都把 `std::timed_mutex` 当作可用的 `TMutex`，包装后却不满足 TimedLockable。
     加 `try_lock_for`、`try_lock_until`、`try_lock_shared_for`、`try_lock_shared_until`，`TMutex` 有哪个就有哪个，与 `try_lock` 一样先
     重建 fork 前的锁。写成模板，没有包含 `<chrono>`，免得带进每个流头文件。属新功能，CHANGELOG 列在"新增"。用例
     `CopyableMutex.TimedFlavorForwardsTheTimedLocks`、`ATimedLockAnotherThreadHeldAtForkIsUsableInTheChild`（后者在 glibc 与 macOS 上跑）。
185. **`prefix_tree` 要求 `std::char_traits<CharT>`，说明没写**（A-S1，PR #669，只补文档）：标准只为 `char`、`wchar_t`、`char8_t`、`char16_t`、
     `char32_t` 提供它。`add(std::basic_string_view<CharT>, …)` 是普通成员函数，只要实例化 `prefix_tree<unsigned char, …>` 这个类就要用到，与调不调用
     `add` 无关；libc++ 对这样的类型或是弃用（`-Werror` 下是错误），或是没有。
     - 第一版改了代码：向量构造自己找结尾的 NUL，再调迭代器版 `add`。这只解决"没有"的那种 libc++；Xcode 26.6 的 libc++ 是"弃用"，
       macos-clang 作业编译失败，于是撤回（`ec6e005e`）。
     - 要让类本身不碰 `char_traits`，得把 `add` 写成带占位参数的模板，维护者认为不值得：库内的树都用标准字符类型。
186. **include、平台判断与排版**（B-S3、E-S1–E-S5，PR #669）：
     - `posix/fork_backend.h` 的 `<array>`、`<cstddef>` 移到 `__linux__` 分支，只有那里用到；`posix/clocale_backend.h` 的 macOS 分支补上
       `<cstddef>`。
     - 共享库模式钉住模块的判断（`iov2_export.h`、`src/iov2_objects.cpp`）补上 `defined(__unix)`，与平台后端一致；此前只定义 `__unix` 的平台上不钉。
     - `iov2_export.h` 的 `@lang` 补 `@endif`，术语统一为"发布模式 / distribution mode"（README 同改）；`common/` 统一用 `@throw`，
       `#pragma once` 之后空一行，重排残留的短行合并。

### 确认无误

- A：`lru_cache` 遇用户特化的 `std::hash` 全部碰撞（容量 1、3、5、7、65537、`SIZE_MAX`，4 个种子 × 3000–4000 次随机操作）与参考模型逐步一致；
  `put(k, *get(k))`、键或值引用正被驱逐的项都安全；`±0.0` 视为同一个键；`const` 值、`reference_wrapper` 值、带 `const` 成员的键都能用。
  g++、clang++（libstdc++、libc++）ASan/UBSan `bad=0`。
- A：`prefix_tree` 的同值与异值重复键、前缀键、空键、非 ASCII 输入都合契约；两个 `max_match` 重载不会歧义（`ichannel_iterator` 没有
  `operator--`）；`steps_back` 转回 `difference_type` 不会截断（读码）。库内用法满足前置条件：`ori_facet_buf` 在锁下使用 `lru_cache`，timeio 不会给
  树加空键或异值的重复键（读码）。
- B：`copyable_mutex` 与 `lock_guard`、`unique_lock`、`scoped_lock`、`shared_lock`、`condition_variable_any` 配合正确。vfork、posix_spawn、popen 的
  子进程只 exec，不运行 IOv2 代码。fork 进行中登记或注销回调不会让 prepare 与 parent 失配：glibc `register-atfork.c` 以 `lastrun` 跳过
  中途登记的回调，而登记了回调的模块都被钉住。
- B：`sing_temp` 有退出钩子时，CAS 与并发 `init` 交错仍只执行一次钩子；`exit`、`quick_exit` 与 @warning 一致；销毁后在同一存储上重建
  按 [basic.life]/8 透明替换。`copyable_atomic` 的自赋值、拷贝与移动语义与注释一致。
- C：条目 175 之后的 Windows 后端，三点分配失败扫描（`.review/tmp/C/alloc3/p8_alloc3.cpp`，改写导入表，六种操作，首点全量、后两点各在前一点
  之后 12 次以内）158688 次 `bad=0`；每进程第一次构造（含自检）的单点 290 次、两点 1728 次也是 0，自检抛出后下次构造会重做。只在 Wine
  `/MT` 上跑过。
- C：8 个线程同时第一次构造、跨线程复制与移动共享句柄，结果与参照相同，引用计数归一；成功、拒绝、复制之后 errno 都不变；条目 176 的 `'A'`
  往返检查在 037、500（EBCDIC）、932、20127 上不误拒；POSIX 的 `posix_locale_scope` 嵌套、异常展开、空句柄都正确。
- D：`stamp_steps_t` 对 `signed char` 到 `__int128` 及两家标准库的整数类差值都选对；分段回滚的边界（净步数 0、±1、±M、±(M+1)、2M、3M+7 等，
  M 为差值类型最大值）96 例全部回到起点，clang-cl + MSVC STL 相同；`-Wconversion`、`-Wsign-conversion`、`-Wuseless-cast`、clang-cl `/W4` 在头文件里
  零警告。
- E：11 个文件的 include 没有缺失或多余，分组与字母序正确；没有行尾空白、连续空行、CRLF、制表符与错拼；注释里引用的名字都存在。

### 与旧条目的出入

- 条目 170 说"`int` 时越过 `INT_MAX` 是有符号溢出（同一根因）"，读来像已一并修好：Windows x86 上 `ptrdiff_t` 就是 `int`，计数没有放宽
  （2^31 步不现实，不改代码）。（D）
- 条目 175 说"每进程第一次构造时自检一次，不符即抛"，有三处不准：自检每个模块各做一次；构造 `"C"` 不自检（条目 183）；布局相符时也曾因
  用户改过的格式误判（条目 178）。自检项目也已按条目 178 改过。（C）
- 条目 165 已记下 macOS 的 libc++ 弃用 `char_traits<unsigned char>`，条目 185 的第一版又踩了一次，见「方法提示」。

---

## 第十四轮（2026-12-24，基于 `4ad7b395`）：`common/`

问题、存疑与"确认无误"由 `/review-decide` 归档到 `notes/review/common/`，这里只更正旧条目，免得检索时被误导。

### 与旧条目的出入

- 条目 51 说 `sing_temp` 单例在插件卸载后悬空"在 glibc 上不可触发（12 种组合）"：插件首建单例、又加 `-fvisibility-inlines-hidden` 构建时可以触发（存疑 E-S1）。
- 条目 88 盘点自移动赋值时漏了 `stamp_input_iterator` 的 steppable_back 特化（D-1）；现在的说明把它列为例外。
- 条目 116 说 `""` 的代码页是 ANSI 默认的，"BCP-47 写法总能表达"：不成立，那是系统的代码页，不是该 locale 自己的（C-2）。现在最后还试只写代码页的名字
  （`".1252"`）。
- 条目 129 的"prepare 与 parent 回调次数始终相等"、条目 147 以 prepare 回调开头的 `catch_up` 解决早登记回调先 `fork`：都只在 glibc 上成立，musl 上不成立（B-1，
  已写明不支持）。
- 条目 175 的"持有加载器锁时也可以构造"：当时若与另一线程的第一次构造重叠，会互等（C-1）；`919ef5b1` 之后才成立。
- 条目 181 没有写 `rollback()` 抛出后重试的前提：抛出的那一步须没有移动底层迭代器（D-2）。
- 第十三轮「确认无误」A 的"`steps_back` 转回 `difference_type` 不会截断（读码）"：差值类型比回退的步数窄时会截断（A-1）；现在的说明要求它装得下。
- `checked-epoch-01.md` 第 724 条 C 说不经过 `iov2_export.h` 的头文件"不构成崩溃路径"：只含这些头文件的插件卸载时曾把 `libiov2` 一起带走，之后宿主 `fork` 即崩溃
  （E-1，`1e46e18d` 修）。同一文件里"`tie_graph_mutex()::m` 没有守卫变量"也不再成立（存疑 B-S2/E-S2）。

## 本清单未覆盖的范围

第五轮（2026-12-09，基于 `fc7edb4a`）结束时写下，第六轮（2026-12-12，基于 `d305b01c`）接手后改写：做完的项已删去，第六轮新产生的
方向放在各段末尾并标「（六）」。第六轮的报告、审查员记录与探针都已并入第六轮各条目与本节，`issues.md` 与 `.review/` 已于 2026-12-13
删除；第六轮真机核实见该轮同名小节，其探针分支 `probe/r6-realmachine` 已于 2026-12-14 删除，以条目的描述为准。第二轮、第三轮「未覆盖」
小节里的旧项仍有效，第五轮对它们的推进见第五轮「真机核实」末项。

第七轮（2026-12-13，基于 `e7f53943`，代号 M–R）新产生的方向放在各段末尾并标「（七）」；本轮对旧项的推进已并入各旧项，了结的已删去。
第七轮的报告、审查员记录与探针都已并入第七轮各条目，`issues.md` 与 `.review/` 已于 2026-12-14 删除。

第八轮（2026-12-14，基于 `c13b223d`，审查员 A–D）新产生的方向放在各段末尾并标「（八）」；本轮了结的旧项已删去。报告已处理的部分并入
第八轮各条目，`issues.md` 与 `.review/` 已于 2026-12-16 删除。

第九轮（2026-12-15，基于 `31c47b36`，按视角分工，R1–R4）新产生的方向标「（九）」。报告与探针都已并入
第九轮各条目，`issues.md` 与 `.review/` 已于 2026-12-16 删除，条目里的 `.review/` 路径只是当时的出处。

第十轮（2026-12-16，基于 `36ca0fa7`，按文件分工，审查员 A–E）新产生的方向放在各段末尾并标「（十）」；本轮对旧项的推进已并入各旧项，
了结的已删去。确认 6 项都已修（条目 150–155），存疑 9 项都已处理（条目 156–158）。报告与探针已并入第十轮各条目，`issues.md` 与 `.review/`
已于 2026-12-19 删除，条目里的 `.review/` 路径只是当时的出处。

第十一轮（2026-12-19，基于 `4b248fbf`，A–D 按文件分工，E、F 看全部）新产生的方向放在各段末尾并标「（十一）」；（十）里条目 153 的
header-only 变体一项随条目 159 了结（记录里已没有析构非平凡的成员），已删去。确认 13 项、存疑 6 项都已处理（条目 159–169）。报告与探针
已并入第十一轮各条目，条目里的 `.review/` 路径只是当时的出处。

第十二轮（2026-12-20，基于 `447c936a`，A–D 按文件分工）新产生的方向放在各段末尾并标「（十二）」。本轮做完的旧项已删去：（十）`copyable_mutex`
内存序、（十）三点分配失败、（八）大缓存扩容分配失败的探针、（十一）自旋锁遇实时线程、（十一）DllMain（结论为条目 172）、（六）条目 113 的
加载器锁限制（条目 175 之后不存在）；只做了一部分的（十）`deof()`、（十）流级扫描已在原项里注明。确认 5 项、存疑 4 项都已处理（条目 170–177）。
报告与探针已并入第十二轮各条目，条目里的 `.review/` 路径只是当时的出处。

第十三轮（2026-12-22，基于 `292bda17`，A–D 按文件分工，E 看全部）新产生的方向放在各段末尾并标「（十三）」；（八）（十二）的 clocale 三点
分配失败一项做完，已删去。确认 9 项、存疑 12 项都已处理（条目 178–186）。报告与探针已并入第十三轮各条目，条目里的 `.review/` 路径只是当时的
出处。

第十四轮（2026-12-24，基于 `4ad7b395`，A–E 按文件分工）新产生的方向放在各段末尾并标「（十四）」。确认的 7 项都已处理（PR #672，2026-12-25 合入：
E-1 `1e46e18d`、C-1 `919ef5b1`、C-2 `b7471a00` 与 `024e121f` 改了代码，A-1、B-1、D-1、D-2 只写文档 `d075fc60`），存疑 6 项未处理；两者都不并入编号条目，
归档到 `notes/review/common/`。因此了结的（十四）各项也已删去：C-1 在真 Windows、E-1 在真 macOS 上的验证，C-1、C-2、E-1 的用例，修后重跑
`crt_alloc_failure`。本轮做完的旧项已删去：条目 95 标记页的 16K/64K 页内核与（六）（七）的 aarch64 COPY 重定位、`p_align`（qemu-system
真内核与 bookworm 容器，都通过）、（八）没有 gold、（十）支持下限 GCC 15 与 Clang 19、（十二）`threadlocale.obj` 变体的流与完整 facet、（十二）早登记回调的
单线程路径（引出 B-1）、（十三）自检与加载器锁互等（造出来了，即 C-1）、（十三）stamp 探针在 libc++ 上跑；只做了一部分的在原项里注明。

**需真机**

- 条目 93 的白名单语法：第六轮真机 `grammar6`（六类 × 每类 5 万）已无问题；UCRT 终止的确切机制没有源码定不下来，修法已不依赖它。
- （六）条目 113、114 的最终代码只在 Wine 上跑过；真机上由 PR 的 CI 跑新用例。真机全量枚举（`sthelena.cpp` 的问题）已由条目 113 的
  `probe/fixpoint` 探针回答，`realmachine-r6/J/sthelena.cpp` 不再需要。自定义 locale（`Register-LocaleFromLdml`，英文名含 `,`、`.` 或语言名
  为空）作触发源仍未在真机上造过；条目 113 的修法不依赖名字形状，预期同样处理。
- （六）条目 113 依赖 UCRT 未公开的行为：每线程只记一个名字、设另一个有名字的 locale 即冲掉。只在 Server 2022、2025（`windows-2022`、
  `windows-latest`）与 Wine 11 上验证；将来 UCRT 改了，最多退回条目 113 之前的表现。Windows 10/11 客户端、更早的 UCRT 未查。（十二）条目 175
  之后只剩 `ctype_name()` 的候选核对（`clocale_forget_parsed`）依赖它。
- （十二）条目 175 读 UCRT 未公开的 `__crt_locale_data`：布局依据 SDK 10.0.10240 到 10.0.26100 的 UCRT 源码，CI 在 windows-2022、windows-2025
  上跑，32 位布局由 windows-msvc-x86 作业覆盖；Windows 10/11 客户端、更早或将来的 UCRT 未查，arm64 没有 CI，只按与 x64 同为 LLP64 推断。布局
  变了时，每个模块第一次构造有名字的 locale 即抛 `io_error`（自检），读 `"C"` 的 `lconv` 也先自检（条目 183），不会读错数据。
- （六）条目 116 的缩写写法：真机上只试了 nb-NO（`.850`、ISCII）。Wine 上第七轮已枚举 1184 个 locale，建成的 101 个 `bad=0`（条目 128）；
  真机统计见下面（七）一项。
- （六）条目 106–108 的用例在 MSVC STL 上只用 clang-cl + xwin `/MT` 在 Wine 下跑过；cl.exe 与 `/MD` 未跑，可与其它真机项同批。
- （七）条目 116 的第四个候选（缩写）在真机上的覆盖面：统计缩写为通用 `ZZZ`、或缩写解析到中性名的 locale 有多少（Wine 1184 个里有 5 个
  非 ANSI 代码页因此被拒）。数量多时可考虑再加"语言缩写 + 英文国家名"等写法，属设计取舍，先看数据。
- （七）cl.exe 前端与 `/MD` 未跑的几组单文件探针（都在 Wine 下以 clang-cl 跑过），可与上面各项同批：
  - `stamp_input_iterator` 的哨兵比较 16 个 CASE（`3ca68bca`）：clang-cl 的 `/MT`、`/MD`、`/MTd` 已跑（条目 135；第十轮重写为单文件
    `.review/tmp/E/p1_sent.cpp` 又跑一遍，各 97/97），只剩 cl.exe；`W == optional<W>` 在各编译器上本就分歧，只记录不判。
  - 条目 106–108 与存疑 M-S1 的单文件版（不依赖 googletest）。M-S2 与 `prefix_tree` 的可抛键注入随条目 123 失效：这样的键已不满足
    `unordered_key`。
- （七）hppa 等以函数描述符表示函数指针的 glibc 架构上，`pin_image_of(&prepare)` 拿到的可能是 ld.so 管理的描述符地址而非模块内地址，
  钉不住插件；只是读码推测，没有机器。
- （八）条目 130 以 errno 判别分配失败，所依据的 UCRT 行为已在 windows-2022、windows-2025 的 `/MT`、`/MD` 上实测，runner 的用户区域都是
  en-US（新套件另在用户缺省 quc-Latn-GT 下跑过）。自定义 locale 与 Windows 10/11 客户端未测；`UcrtErrno.*` 可原样复用。（十四）其它用户缺省与
  自定义格式在 Wine `/MT` 上跑过：1184 个用户缺省没有一次误报，de-DE、ja-JP 与两套自定义格式下的注入 `bad=0`；真机未跑。
- （八）第八轮 B 的 `p2_inject.cpp`（lru_cache 逐点注入，不依赖 googletest）可与上面 cl.exe 各项同批（`p1b_min.cpp` 在条目 131 之后已编译不过）：
  只剩 cl `/MT`、`/MD`、`/MTd`。clang-cl 的三种 CRT 第十轮已跑（`.review/tmp/A/p2_inject.cpp`，`/MT`、`/MD` 各 1342 点、`/MTd` 1052 点，`bad=0`）。
- （十）条目 158 的上游修复 llvm#229174 合并后，用新版 clang-cl 复跑条目 158 里的程序（本机 xwin + Wine 即可），并看 #233752
  是否随之关闭。（十四）2026-12-24 查：两者都还开着，#229174 未合并；本机 clang-cl 23.1.6 上条目 158 的程序仍然出错。跨翻译单元的情形已测，也会
  发生，且取决于目标文件的链接次序。
- （十一）条目 169 的卡死只在 Linux 上以注入延迟演示过，macOS 真机上没有复现；改后只由 CI 编译并跑用例。真机上可照
  `.review/tmp/C/f1_guard_fork.cpp` 的做法，在 `clocale_load_mutex()` 的首次构造里注入延迟后 fork，比较改前改后子进程是否卡住。
  （十二）Linux 镜像已按当前代码复跑（`.review/tmp/C/f169/probe.cpp`：改后 PASS、改前 HANG），只差 macOS 真机。
- （十二）C-1 矩阵、C-2 的 `/MD`、存疑 C-S1–C-S4 已在 windows-2022、windows-2025 上用 cl.exe 跑过，结果见条目 172–174、177（探针分支
  `probe/r12-doubts`，run 50709298137）。未查：Windows 10/11 客户端、更早的 UCRT。
- （十二）A 的 `p1_inject.cpp`、`p2_big_rehash.cpp` 未在 cl.exe 上跑。探针用"显式实例化绕过访问检查"读私有成员，cl.exe 是否接受未验证。
- （十二）D 的 `p2_era_scan.cpp`、`p4_stream_rigged.cpp` 的 `/MD` 版未跑：Wine 内置 `msvcp140_atomic_wait.dll` 缺 `__std_tzdb_get_sys_info`。
- （十二）arm64 真机跑 `copyable_mutex` 的 `stress.cpp`，可作补充，已不是唯一证据。
  - 内存序已由 TSan 与 GenMC（RC11/IMM/ARMv8）的变异对照关闭。
  - qemu-user 在 x86 宿主上无意义：TSO 宿主只会出现 TSO 允许的重排。
- （十三）系统级"Beta: 使用 Unicode UTF-8 提供全球语言支持"打开后，条目 178 的自检能否通过：修法按 NLS 当场给的代码页比较，预期通过，没有
  实测。Wine 模拟不了，CI runner 不能重启，要用能重启的虚拟机：打开设置、重启，构造 `en-US`、`de-DE`、`""`，应都不抛。
- （十四）C-2（用户缺省 locale 的代码页与系统的不同）：修后的代码在真机上只把用户区域切到 quc-Latn-GT、hi-IN、ru-RU、ja-JP 跑过（CI 的 windows-msvc
  作业），没有枚举全部。修前在真机上枚举过（分支 `probe/user-default`，运行 51842214153，`/MT`、`/MD` 一致）：系统代码页 1252 时，Server 2025 上 927 个里
  拒绝 223 个，2022 上 871 个里 211 个。再枚举时照「方法提示」替换 `GetUserDefaultLocaleName`，预期拒绝数为 0。系统代码页不是 1252 的机器没有测。
- （十四）C-D2：`reg add "HKCU\Control Panel\International" /v sCurrency /d xxxxxxxxxxxxxxxx /f` 后构造任一有名字的 locale，看真机的 NLS 给不给 16 个字符以上的值。
- （十四）D 的 stamp 探针（逐点抛出、视图迭代器、判定表、随机模型）没有在 cl.exe 上跑；`wchar_t` 转换通道的随机模型没有在 MSVC STL 上跑（Wine 下 `.utf8` locale
  不可用，且 Windows 的 `wchar_t` 是 16 位，四字节字符的期望值要改成代理对）。

**本机可做、未做**

- CI 没有 Linux + libc++ 的作业：条目 91 的用例只在那种构建里对改前的代码失败。第六轮 K、第七轮 Q 用 libc++ 23 复现（修前 2 项失败、修后
  18 条全过，条目 129），是否加作业待维护者决定。K 拟的命令（ubuntu-latest，未在 CI 上跑过；googletest 由工程 FetchContent 随 `CMAKE_CXX_FLAGS` 一起用 libc++ 编）：
  ```
  sudo apt-get update && sudo apt-get install -y clang libc++-dev libc++abi-dev cmake ninja-build
  cmake -S . -B build-libcxx -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++ \
        -DCMAKE_CXX_FLAGS=-stdlib=libc++ -DCMAKE_EXE_LINKER_FLAGS=-stdlib=libc++ -DCMAKE_SHARED_LINKER_FLAGS=-stdlib=libc++
  cmake --build build-libcxx --target test_common test_common_fork_unload
  ctest --test-dir build-libcxx -L common --output-on-failure
  ```
- （六）K-1（条目 110，已改为钉住）：glibc 上游对"atfork 回调执行期间 `dlclose` 不等待"的修复是主干 `52a103e2`（2.36；BZ #24595、#27054），
  第十轮经 GitHub 镜像 `bminor/glibc` 查到，回补见下面（七）一项。第七轮已在容器里测 2.31、2.35、2.36（条目 129）。"接受 `MADV_WIPEONFORK` 却不清零"的沙箱仍未找到实例（gVisor 主干返回 EINVAL，Firecracker、Kata、WSL1 未查）。
- （七）上面 libc++ 作业的命令有两处错：`cmake -S .` 配出的是库工程、没有测试目标，应为 `-S test`；「方法提示」里的 libc++ 封装整树构建时
  撞上 `-Werror`，要加 `-Wno-unused-command-line-argument`。第七轮 Q 照改后的做法在本机整树构建，`ctest -L common` 4/4 通过。
- （七）glibc 2.34、2.35 稳定分支对 BZ#27054 一类修复（fork 执行回调时不再持有登记表的锁）的回补：第十轮查到，`52a103e2` 回补进
  `release/2.34/master`（`ff450cdb`）、`release/2.35/master`（`6abb4002`），不在 2.34、2.35 正式发布里，也不在 2.31 分支；Ubuntu 22.04 的
  2.35 没带，这就是它"实测不崩"的原因。注释与 CHANGELOG 已按此细化（条目 156）。还没查的只有其它发行版是否带了回补。
- （七）未做、只记录：`-ffast-math`（`-ffinite-math-only`）下 `lru_cache` 的 `!(key == key)` 会被折叠为假，NaN 键不再被挡住（调用方违约，
  不在四类内）；`sing_temp` 在 Windows DLL + header-only 多模块下的行为（`iov2_export.h` 的 @warning 已把它排除在契约外）。
- （七）Wine 自带的 builtin `ucrtbase.dll`（`/MD`）有 LC_ALL 读回名簿记错误与 EBCDIC 乱码，`ALongCompositeNameBuilds`、
  `AnEbcdicCodePageIsNamedInAscii` 等 5 条用例在其下失败或退出，属环境问题；将来若在 Wine `/MD` 下跑 CI，需排除这几条。
- （八）`lru_cache` 的"大缓存扩容时分配失败"在仓库里没有用例（`alloc_failure/test_lru_cache_alloc_failure.cpp` 只用容量 4；eb3b0dc9 删去的
  `ALargeCacheStaysConsistentWhenARehashThrows` 等原先覆盖）；第八、十二、十四轮由探针跑过（第十四轮三种标准库各约 85 万个注入点），无问题。是否补用例
  待维护者定，补时注意条目 160 的 Valgrind 跳过条件。
- （八）`test/common/crt_alloc_failure/`（条目 130）在 debug 预设下因迭代器调试只跑 errno 两项，ASan 下只跑不注入的一项，这两种构建
  里 clocale 后端的分配失败路径没有覆盖。导入表注入（改写 `HeapAlloc`/`HeapReAlloc` 的导入项，`/MD` 时连 `ucrtbase.dll` 的一起改）比顶替
  `_malloc_base` 更贴近实际：失败时 UCRT 自己的 `_malloc_base` 照常设 errno。今后 Windows 上的分配失败注入都用这种做法（见「方法提示」）。
- （八）vcruntime 在线程第一次抛 C++ 异常时才分配该线程的异常处理数据，这次分配失败即结束进程（Wine 上实测：新线程不预热即在 (1, 2)
  处终止，退出码 9）。后端在帮手线程里抛 `bad_alloc` 时会碰上它。另外，Wine 上帮手线程的第一次分配失败也会结束进程（退出码 9）；真 Windows
  上没有这个现象。（十二）条目 175 之后后端不再起帮手线程，这只与探针自己起的线程有关（见「方法提示」的预热）。
- （八）逐进程注入扫描（`sweep.sh` 一类）不要用 `$(...)` 读 Wine 的输出：Wine 中途拉起的后台服务会继承管道，脚本就永远等下去。
  改为把输出写进临时文件。
- （十）条目 151 的 `char8_t` 数值用例没有在 macOS 真机探针里跑（Homebrew 的 googletest 缺 `PrintU8StringTo`，链接不上），由 PR 的 CI 覆盖。
- （十）条目 152 的交互输入只在 Linux 管道上对照过，真终端、Windows、macOS 未测；"打开后变短的文件"只有探针（`.review/tmp/E/p4b_more.cpp`），没有用例。
- （十）用户自定义设备与转换器的 `deof()`/`is_eof()` 能否"末尾要读一次才知道"，`device_concepts.h`、`cvt_concepts.h` 都没有写明。条目 152 之后
  提取与 `ignore` 已容得下，直接调用 `is_eof()` 的其它地方（如 `code_cvt`、`newline_cvt` 切换到写）没有查。（十二）与 stamp 的配合已查，
  无问题（第十二轮「确认无误」）；文档与其它调用处仍如上。
- （十）zh_HK.big5hkscs 的字节 `88 62` 一次解出两个码位，`code_cvt` 交出第一个后报 cvtfailbit（`.review/tmp/E/p7_hkscs.cpp`；裸 `mbrtowc` 第二次返回 0 并写出
  U+0304）。只看到现象，归 `cvt/` 的审查。
- （十）流级提取的逐位置扫描（`.review/tmp/E/p3_stream.cpp`）没有在 libc++、MSVC STL 上跑；带消毒器的只跑了时间 3 个 locale、数值与货币 1 个。
  （十二）经过 stamp 的 `%E` 路径已在 libc++、MSVC STL 上跑过（第十二轮「确认无误」）；数值与货币提取不经 stamp，仍没跑。
- （十一）真库的全量 MSan 构建被未插桩的 libstdc++/glibc 误报淹没（B 试过，约 30 万条），条目 159、161 的证据都来自真头文件的探针与同序的
  镜像。要在真库上跑 MSan，得连同 MSan 插桩的 libc++ 一起构建。
- （十二）构建 `iov2.dll` 本身不需要 zlib、Botan（只有测试需要）：`cmake -S . -DIOV2_BUILD_SHARED=ON` 加 cl + Ninja 即可。审查员 C 以为要 `/MD` 版依赖，所以没在本机构建；真机探针在 runner 上现场构建。
- （十二）Windows 后端在 ASan 下的分配失败路径只在 Linux mock 上跑过，而且是条目 175 之前的后端；clang-cl `/fsanitize=address` 要 Windows 版
  compiler-rt，本机没有。CI 的 windows-msvc-asan 作业跑 `crt_alloc_failure` 时只跑不注入的一项（见上面（八））。
- （十二）B 的 GenMC 模型（`.review/tmp/B/genmc/`）：
  - 以后改 `catch_up_fork` 或 prepare 的写序，可在 `m2_parent.c` 上加线程复跑：`podman run --rm -v $PWD:/w:Z docker.io/genmc/genmc genmc --rc11 -- /w/m2_parent.c`。
- （十二）GCC 16 的 libasan：多线程进程 fork 出的子进程再起线程、线程退出时，会卡在分配器区域锁上（`AsanThread::Destroy → … → Semaphore::Wait`）。与 IOv2 无关，可报上游。
- （十三）条目 186 给只定义 `__unix` 的平台补了钉住模块的分支，手头没有这样的平台。（十四）在 Linux 上以 `-U__unix__ -U__linux__ -D__unix=1` 近似编译并运行
  （共享库、插件、`fork_backend.h`），分支走得到，`dlclose` 后模块仍在；真平台仍没有。
- （十四）A-1、B-1 只在文档里写明限制，代码没改，也没有用例。将来若要支持 B-1 的情形（musl 上早登记的子进程回调里先 `fork`），用例要先 `malloc` 再 fork
  （否则卡在 musl 自己的锁上），而 CI 没有 musl 作业。
- （十四）自定义格式下"每个模块第一次构造"的分配失败注入没有做。
- （十四）"子进程回调里再 fork"只在 glibc 2.36、2.44 与 musl 1.2.6 上跑通；macOS、bionic、FreeBSD 的登记表在嵌套 fork 时是否执行全部 prepare 回调没有查。glibc 2.31、
  2.35 上有几组卡住，归因于 glibc 自己的登记表锁（依据条目 157），没有另做不含 IOv2 的对照。
- （十四）aarch64 的装载与标记页用的是 `libiov2.so` 的镜像（只含 fork 记录与 `pin_module_of`），真库没有在 aarch64 上构建过；模块钉住的 15 种装载方式也没有在
  aarch64 与 glibc 2.31 以前的版本上跑。
- （十四）条目 51 说 `sing_temp` 单例在插件卸载后悬空"在 glibc 上不可触发"：插件首建单例、又以 `-fvisibility-inlines-hidden` 构建时有反例（E-S1）。Xcode 默认开这个开关，macOS 上没有跑。
- （十四）`iov2.dll` 自己被卸载的情形没有验证：Windows 没有 fork 回调，E-1 的后果不适用，还有没有别的悬空登记没有查。
- （十四）CI 的 clang 一格实际用的是 Debian 带进来的 libstdc++ 14.2 头文件，不是 `gcc:15` 的 15（`gcc15.Dockerfile:10`、`ci.yml:128–129` 的注释与此不符）；要覆盖
  "Clang 19 + libstdc++ 15"得加 `--gcc-install-dir`。本轮在容器里以这个组合跑过 `test/common/`，`io/`、`facet/`、`cvt/` 没有跑。是否改 CI 由维护者定。
- （十四）`facet/facet_helper.h:320` 的 `step_back` 与 A-1 同型（把 `k` 一次转成迭代器的差值类型），要千位分隔符或小数点长过 127 个字符才出错；只读了码。
- （十四）yi_US、yi_US.cp1255 的 `timeio_conf` 在 `wchar_t`、`char8_t`、`char32_t` 上构造失败（"code_cvt::get fail: invalid external sequence"），`char` 上成功。没有查是 glibc 的数据
  还是 `code_cvt` 的问题，归 `cvt/`。
- （十四）`io/`、`facet/` 里带守卫的函数内静态量与 `fork` 重叠（B-S2/E-S2 的 `tie_graph_mutex()`，另有 `facet/messages.h:300` 的 `empty_msgid`）没有逐个排查，归那几层的审查。
- （十四）状态依赖编码（结尾带移位序列）的通道与 stamp 的随机模型没有跑。
- （十四）macOS 上 `LC_ALL`/`LANG` 指向缺类别的 locale（如 `UTF-8`）时，以 `""` 构造仍抛 `io_error`，直接给该名字却能建；与系统的 `setlocale(LC_ALL, "")` 一致，只读了码。

**方法提示**

- 本机未装 libc++：第五、六轮 `dnf download` 了 Fedora 45 的 `libcxx`、`libcxx-devel`、`libcxx-static`、`libcxxabi`、`libcxxabi-static`
  23.1.6，`rpm2cpio | cpio -id` 解包到某个 `<root>` 下使用，编译封装为
  `clang++ -stdlib=libc++ -nostdinc++ -isystem <root>/usr/include/c++/v1 -L<root>/usr/lib64 -Wl,--disable-new-dtags,-rpath,<root>/usr/lib64 "$@"`。
  链接须用 RPATH（`--disable-new-dtags`），RUNPATH 不传给 libc++.so 对 libc++abi 的依赖。解包里没有 `cxxabi.h`，googletest 要加
  `-DGTEST_HAS_CXXABI_H_=0` 并用同一封装重编。
- clang-cl + xwin 单文件编译要 `/winsysroot ~/.cache/xwin`，单给 `/imsvc` 找不到 `<concepts>`。第六轮的封装：
  `clang-cl --target=x86_64-pc-windows-msvc -fuse-ld=lld-link /winsysroot ~/.cache/xwin /std:c++latest /EHsc /Zc:__cplusplus "$@" /link`
  后接 `/libpath:` 三个目录：`VC/Tools/MSVC/14.44.17.14/lib/x86_64`、`Windows Kits/10/Lib/10.0.26100/ucrt/x86_64`、`…/um/x86_64`（都在
  `~/.cache/xwin` 下）。修前对照编译时，旧头文件的 `/I` 必须排在仓库 include 之前。
- Wine 与真机在 UCRT 名字解析上可以不同：问题 5 的终止形状 Wine 上一个都不复现（同一份静态 UCRT 代码，Wine 的 kernel32 更早拒绝），
  涉及"CRT 对某名字是否终止"的结论必须上真机，Wine fuzz 的 0 崩溃不能当作真机无问题。
- Wine 11 的 NLS 已把 quc 的英文名写作 `Kʼicheʼ`，"CRT 报出读不回的窄名字"在本机 `/MT` + Wine 就能复现（`.review/tmp/D/p6_quc.cpp`）；
  quc 作用户缺省仍只能在真机上用 `Set-Culture` 造。
- （六）本机解包的 libc++ 23.1.6 带时区数据库，要 `-fexperimental-library` 才会让 `IOV2_HAS_CHRONO_TZDB` 判为 1；不加时 `%Z` 走不到 `max_match`。
- （六）Windows 上 UCRT 的 `std::tm` 没有 `tm_zone`，流级 `get_time("%Z")` 按字面量处理，打不到 `prefix_tree`；要在 MSVC STL 上测 `%Z` 的匹配，
  直接构造 `ichannel` 与 `ichannel_iterator(ch, &saw_eof)`，用 `tz_level::zone` 的 `time_parse_context` 调 facet（`.review/tmp/I/r6x/p2_facet.cpp`）。
- （六）验证 Windows locale 名字能否往返，先冲掉 UCRT 的名字缓存（设另一个有名字的 locale，`"C"` 不行）或在新线程里做，否则同一线程
  刚解析过的名字总是"往返"（条目 113）。
- （六）Wine 复现不了的 CRT 名字行为，可在 Linux 上用 mock UCRT 原样编译真实的 Windows 后端头文件，演示 IOv2 一侧的逻辑（可开
  ASan/UBSan）；CRT 一侧的事实仍以真机为准。第六轮 J 的做法：
  - 一个头文件 `mockcrt.h`：`#define __declspec(x)`、`__stdcall`、`_ENABLE_PER_THREAD_LOCALE` 等宏，`_locale_t` 是保存五个类别名字的结构体，
    再用 inline 函数实现 `_configthreadlocale`、`_wsetlocale`、`_get_current_locale`、`_free_locale`、`___lc_codepage_func`、
    `___lc_collate_cp_func`、`___lc_locale_name_func` 与后端用到的 Win32 函数。全局状态一份，per-thread 状态 `thread_local`。
  - 行为按各轮真机数据建模：单类别名里 `,` 起修饰符、被丢弃，`.` 后是代码页，已知的 `语言_国家` 查表；LC_CTYPE 拒绝 10001、50220–50229、
    52936、55000–55004、57006（条目 61）；终止形状（第一个 `.` 后 ≥16 个字符，条目 93；复合值 ≥131 个字符，条目 42；`LC_ALL` 里某类别
    给两次，条目 62）直接 `abort()`，用来断言 IOv2 从不交出这些名字；`LC_ALL` 读回：五类相同给一个名字，否则给复合名。另记下每个交给
    `_wsetlocale` 的名字，供不变式检查。
  - 一个 shim 目录，内含 `IOv2/common/platform/clocale_backend.h`，先 `#include` mock，再 `#include` 仓库的
    `platform/windows/clocale_backend.h`；编译时 shim 的 `-I` 排在仓库 include 之前。
- 每轮审查的简报（第五、六轮相同，第六轮另附协调人核对的现状）要点：
  - 只看四类问题：内存安全、UB、边界条件、明显逻辑 bug；不要风格、命名、结构、性能意见。
  - 开工前读完本笔记：编号条目用于去重；本节是上一轮留下的待办，落在自己范围内的必须做，是首要目标。条目里写着"读码与推理""未运行验证"
    "只做了编译期探针"的，只验证了一半，应当用运行去打；"没有测试覆盖"等于"结论只是推理"。行号以当前代码为准，对不上就记下来。
  - 先读注释：注释已写成契约的行为不算问题。
  - 上一轮之后的修复提交（`git show <提交> -- include/`）是重点：修复引入的新边界、新分支、与注释契约不符、换平台或标准库不成立。
  - 每名审查员只写自己的结果文件与探针目录，不改仓库、不提交、不动现有构建目录；边分析边写，约 10 次工具调用至少更新一次结果文件。
  - 每条结论要有证据：精确行号、调用链、可编译运行的最小探针（`-fsanitize=address,undefined -fno-sanitize-recover=all -g`，
    g++ 与 clang 都跑，`-std=c++23`），能做修前修后对照就做；编译单进程（`-j1`）。需要真机的，做成单文件探针加 README（编译命令、期望输出、
    判定标准），先在本机试跑，由协调人统一上真机。不确定的单列「存疑」。
  - 结果文件结构：范围与计划、确认问题（文件与行号、类型、描述、触发条件、为什么危险、修改方案（只给方案）、证据）、存疑、验证后确认
    无问题、待办线索处理情况、新产生的未完成方向、与笔记不符之处。
  - 协调人逐条复核确认问题（本机复跑探针），汇总成仓库根目录的 `issues.md`；处理时逐项移入本笔记、从报告中删去，报告只留未处理的项，
    全部处理完再删。
- （七）改动 `platform/windows/clocale_backend.h` 时，分配失败注入是必跑项，不能只跑正常路径（条目 122 就是条目 113 漏了这一步）。（八）
  起这一项由仓库用例 `test/common/crt_alloc_failure/` 承担（条目 130），Windows CI 每次都跑；本机用 clang-cl + xwin 编译、Wine 下跑
  （`/MT` 宽度 30 约 11 分钟，调试时用 `IOV2_TEST_CRT_ALLOC_WIDTH=3`，约 1.5 分钟）。另写探针时照它的做法：
  - 改写导入表里的 `HeapAlloc`/`HeapReAlloc`（`/MD` 时连 `ucrtbase.dll` 的），不要顶替 `_malloc_base`：后者绕开了 UCRT 设 errno 的代码。
    先自检注入下 `malloc` 返回空且 errno 为 `ENOMEM`。
  - 每个注入点用一个新线程，先在里面 `throw`/`catch` 一次预热（vcruntime 第一次抛异常时分配每线程数据，失败即结束进程）。
  - 名字至少取 `en-US`、某类别为 `en-US` 的复合名、`English_United States.1252`、`""`、`"C"`；调用线程分全局与 per-thread 两种模式。
    （十二）条目 175 之后不再有帮手线程与"按原名恢复"，判定改为调用线程的 locale 不变、结果在别的线程上复制得到同一个 locale。
  - mock UCRT（见上）原先只模拟名字的行为；第十二轮 C 重写的 `mockcrt.h` 模拟了 errno，在 ASan 下查 IOv2 一侧的错误路径，结论只限
    IOv2 一侧。它模拟的是 `_wsetlocale`，条目 175 之后的后端要改模拟 `_wcreate_locale` 与 `__crt_locale_data` 才能再用。
- （七）只用 gcc 编过不够：clang 23 的 `-Wunused-but-set-global` 等警告在 `-Werror` 下是错误（条目 121 的第一版用例即如此），提交前至少再
  用 clang 或 clang-cl 编一次改到的测试。
- （十一）给 PR 加用例时，本机只跑 gcc 漏了两处 CI 才发现的错：macOS 的 libc++ 弃用 `char_traits<unsigned char>`，
  `prefix_tree<unsigned char, …>` 一类在 `-Werror` 下编译失败（条目 165）；CI 的 memcheck 作业在 Valgrind 下跑套件，Valgrind 顶替套件替换的
  `operator new`，分配失败注入不生效，断言"有失败"的用例要在注入不生效时跳过（条目 160）。加了这类用例的，提交前在本机用 Valgrind 跑一遍
  改到的套件；只用在概念探测里的隐藏友元另见条目 163。
- （十一）查退出期的 use-after-dtor：真库的全量 MSan 不可行（见上），用真头文件写 header-only 探针（`constructor(101)` 里 `atexit` 一个
  加锁函数），共享库模式写与 `iov2_objects.cpp` 同序的镜像 `.so`，都以 clang `-fsanitize=memory` 编译（条目 159）。
- （十二）多线程 fork 的压力探针不要用 g++ 的 ASan 判断卡死（见上面 libasan 一项），改用 clang 的运行时或无消毒器版。
- （十二）`dnf download` libc++ 时加 `--arch=x86_64`，否则 i686 包一起下来，解包时报文件冲突的警告。
- （十二）验证内存序：
  - GenMC 有现成镜像 `docker.io/genmc/genmc`（podman 可用），把同步抽成 C 模型，用 `--rc11`、`--imm`、`--arm8` 穷举。
  - TSan 要能看见重建，可让 `TMutex` 的构造函数写一个普通字段、`lock()` 读它。
  - 两者都要做削弱内存序的变异对照（第十二轮 B）。
- （十二）实时优先级：本机没有 `CAP_SYS_NICE` 时，可经 rtkit 的 D-Bus `MakeThreadRealtimeWithPID` 拿到 `SCHED_RR`。rtkit 强制的 200 ms `RLIMIT_RTTIME` 正好当看门狗（`.review/tmp/B/rt_spin.cpp`）。
- （十二）推送改了公开头文件的分支前，本机复现 CI 的两步：
  - windows.h-first：写一个先 `#include <windows.h>`（不定义 `NOMINMAX`）、再包含全部公开头文件的 .cpp，跑
    `clang-cl --target=x86_64-pc-windows-msvc /winsysroot ~/.cache/xwin /std:c++latest /permissive- /Zc:__cplusplus /utf-8 /EHsc /Zs`（条目 170）。
  - Doxygen：CI 用 1.14.0（`DOXYGEN_VERSION`），本机 1.18.0 规则不同，本机过了 CI 照样可能失败。到 doxygen 的 GitHub Releases 下
    `doxygen-1.14.0.linux.bin.tar.gz` 解包即可用，照 CI 把 `WARN_AS_ERROR = FAIL_ON_WARNINGS` 接在 `Doxyfile.en`、`Doxyfile.zh` 后跑。1.14 的两个坑
    （PR #664 时各踩一次）：反引号代码段不能跨行；代码段里有单引号（`` `"K'iche'_…"` ``）时在单引号处提前结束、之后的 `_` 被当成强调，要写成
    双反引号。反过来，1.18 会把 `\ref` 后紧跟的全角括号读进名字（`io_manip.h` 两处），升级 CI 的 doxygen 前要先改这些。
- （十二）本机 clang-tidy 是 23，CI 是 22：23 新增的 `bugprone-signed-bitwise`、`bugprone-unsafe-to-allow-exceptions` 在 main 上就有上千条，本机
  判断有无新问题要与 main 的头文件（`git archive origin/main include`）逐条比对，不能看是否为零。配置从 `ci.yml` 的 `IOV2_TIDY_CONFIG` 转成
  `--config-file`，免得 shell 引号出错。
- （十二）条目 175 之后，以 `/MD` 在 Wine 下运行的程序构造有名字的 locale 都抛 `io_error`（Wine 的 ucrtbase 布局不同）。本机 Windows 构建用
  `/MT`、`/MTd`；涉及 `/MD` 的现象（如条目 172 的挂住）只能上 CI 或真机。
- （十三）用到非标准字符类型的 `char_traits`（`unsigned char` 等）时，libc++ 有两种：弃用（Xcode 26.6）与没有（本机解包的 23.1.6）。不要按
  `_LIBCPP_VERSION` 分辨：条目 185 以 `>= 190000` 当作"没有"，Xcode 26.6 也满足。推送前两种都查：
  - 本机解包的 libc++ 直接用，即"没有"。
  - 复制一份，给 `__fwd/string.h` 里 `char_traits` 的主模板声明加 `__attribute__((__deprecated__("…")))`，即"弃用"；以
    `-nostdinc++ -isystem <副本> -Werror -fsyntax-only` 编译改到的测试，能复现 macOS CI 的那个错误。
- （十三）Windows 上要核对 UCRT 给的格式数据，期望值取自 NLS 当场的回答，不要写死：用户缺省 locale 的数据带着用户自己的设置（条目 178）。
- （十四）不改系统设置也能测别的用户缺省 locale：静态 UCRT 经 `GetProcAddress` 取 `GetUserDefaultLocaleName`，改写导入表里的 `GetProcAddress`，遇到这个名字就交出自己的
  函数，即可把任意 locale 当成用户缺省，逐个枚举。C-2 就是这样查出来的。**但代码页的结论不能取自本机的 Wine**：本机链接的
  `libucrt.lib` 是 2015 年的 10.0.10240，`""` 用该 locale 自己的 ANSI 代码页，真机上用系统的（`GetACP()`）；差别在 UCRT 的版本，不在 Wine。C-2 因此把范围误判成
  "没有 ANSI 代码页的 locale"，第一版修法在本机全部通过、在真机上无效。同一个程序在真机上也能这样枚举。
- （十四）16K、64K 页的 arm64 内核不需要真机：`qemu-system-aarch64`（TCG）直接引导发行版的内核（Ubuntu 的 `generic-64k`、Debian 的 `arm64-16k`），探针静态编译后由
  自写的 `/init` 逐个运行。`qemu-user` 不行，它对任何 `madvise` 都返回 0 且不清零。TCG 也不能说明内存序。
- （十四）复核"不经过某头文件"一类结论时，先用 `-M` 列出探针实际包含的头文件：`copyable_mutex.h` 会间接带进 `iov2_export.h`，插件因此被钉住，E-1 第一次复核就这样误判为
  没有复现。同理，Debian trixie 的 `libbotan-3` 带 `STB_GNU_UNIQUE` 符号，会把 `libiov2` 一起留在内存里；g++ 编的 `libiov2` 自己也有。查卸载要用 clang 编、不带 Botan 的库。
- 审查的中间产物放在不受版本控制的 `.review/`，一轮处理完即并入本笔记并删除；下一轮的探针按各条目与本节的描述重写。
