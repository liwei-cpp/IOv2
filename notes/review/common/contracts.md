# common/ 的契约

2026-12-25 由 `/review-decide` 首次建立，行号以 `c9efb04c` 为准。只收上层看不出来、容易违反或曾经出过问题的；完整说明在各头文件的注释里。
括号里的编号：1–186 见 `notes/checked-epoch-02.md`，187 起见 `archive.md`。

## 对调用方的要求

### 线程
- `clocale_wrapper`、`lru_cache` 的同一个对象不能并发使用，由调用方加锁（`clocale_wrapper.h:30`、`lru_cache.h:46`）。
- `prefix_tree` 的 `max_match` 可以并发，`add` 与赋值须独占（`prefix_tree.h:49`）。timeio 的时区树依赖这一点。
- `copyable_atomic` 的拷贝、移动只保证本原子量自身没有数据竞争，不管外层对象的其他成员（`copyable_atomic.h:34`）。
- macOS：程序别处的 `newlocale`、`setlocale`、有名字的 `std::locale` 不得与 `clocale_wrapper` 的构造同时进行（`clocale_wrapper.h:94`）。

### fork
- 不支持同一线程在持有 `copyable_mutex` 期间调用 `fork()`（`copyable_mutex.h:372`）。
- `copyable_mutex` 的 `TMutex` 的析构不得有对象之外的副作用：子进程重建锁时不析构旧的（`copyable_mutex.h:365`）。
- 持锁的函数内静态量，首次构造若与别的线程的 `fork` 重叠，子进程会永久等待。这类锁要在载入时先建好（169）。

### 模块与单例
- 进程里有多个模块用到 IOv2 时，都要用共享库模式；不支持 header-only 多模块，也不支持混用（`iov2_export.h:86`、README「使用方式」）。
- 凡登记 fork 回调的模块，登记之前必须已经钉住。登记点只有一处，`copyable_mutex.h:320`（38、110、190）：
  - header-only 模块与 `libiov2` 自己：`posix/fork_backend.h` 登记时钉住（glibc、macOS）。
  - 共享库模式的消费者：`copyable_mutex.h` 包含 `iov2_export.h`，由后者钉住。
  - musl 从不卸载模块；Windows 没有 fork，不登记。
  - 钉住失败时不报错，照样登记，退回没有钉住的行为（`posix/fork_backend.h:220–231`）。glibc 上实测只在内存耗尽时失败；macOS 上没有测过（209）。
- 新增 fork 回调、线程或别的进程级登记时，要重新核对上面这一条。改 `posix/fork_backend.h` 的 `__GLIBC__` 一支时，要用 clang++ 建 `libiov2`
  手工跑 `common.fork_unload`：Linux 的 CI 用 g++ 建库，查不出回退（205）。
- 共享库模式下不要自行构造标准流、`ori_facet_buf` 的 init 对象（`sing_temp.h:174`）。
- `sing_temp`：单例的构造、无钩子时的析构里不得构造 init，否则 `abort`；首次构造假定没有并发（`sing_temp.h:178–182`）。

### 类型
- `lru_cache` 的键：哈希与 `==` 不抛出，结果就是 `size_t` 与 `bool`。值必须是可复制的对象类型；用 `put()` 还要可移动赋值（`lru_cache.h:41–43`、`:342`）。
- `lru_cache` 的成员运行期间，用户代码不得再调用同一缓存，违者抛 `logic_error` 或终止进程；被驱逐、被替换的值析构时可以（`lru_cache.h:51–59`）。
- `prefix_tree` 的字符类型要有 `std::char_traits`；`unsigned char` 在 libc++ 上不行（185）。
- 随机访问迭代器的 `difference_type` 要能表示树中最长键的长度（`prefix_tree.h:340`，191）。
- `steppable_back` 的 `--` 要能一路退回到本次读过的任意位置，只能退一步的不满足（`metafunctions.h:416`）。

## 对调用方的保证

- `clocale_wrapper`：拷贝、赋值是强异常保证。Windows 上构造、复制不改任何线程的 locale，也不起线程，持有加载器锁时也可以构造（`clocale_wrapper.h:72`，175、188）。
- `clocale_wrapper::ctype_name()` 报的名字，在任何线程里都构造得回同一个 `LC_CTYPE`（`clocale_wrapper.h:379`，113、187）。以 `""` 或只写代码页的名字构造的见下一节。
- `copyable_mutex` 跨 `fork()` 可用：子进程里别的线程持有的锁会在第一次加锁或析构时重建。只救回锁，不修复它保护的数据（`copyable_mutex.h:348`）。
- `lru_cache` 插入失败时缓存仍一致；`get()` 给的指针在替换该项的值之后仍有效（`lru_cache.h:265`、`:339`）。
- `sing_temp` 登记了退出钩子时，钩子只执行一次，单例的存储一直有效。
- 自移动赋值不改变对象，例外见 README「自移动赋值」。

## 容易用错的地方

- Windows 上 `clocale_wrapper("")` 用的是**系统**的 ANSI 代码页，不是用户区域自己的。`ctype_name()` 这时可能只是 `".1252"`，它随用户的区域设置而变，
  不要存下来换台机器用（`clocale_wrapper.h:305–310`，187）。`detail::clocale_native_name` 同样会返回它。
- Windows 上不要改线程的 locale，也不要用读线程 locale 的多字节函数或 `localeconv`；转换与标点走 `detail::clocale_ops`、`clocale_lconv`（175，clang-tidy 会拦）。
- UCRT 记着本线程上次解析的 locale 名。验证名字能否往返，要先冲掉或换线程（113）。
- 核对 UCRT 的格式数据时，期望值取自 NLS 当场的回答，不要写死：里面带着用户自己的设置（178）。
- 代码页的结论不能取自本机的 Wine（187）。原因在 UCRT 的版本，不在 Wine：本机交叉编译的 `/MT` 程序链接的是 xwin 的 `libucrt.lib`，
  目标文件时间戳 2015-07（10.0.10240），不认 65001 与 `.utf8`，`""` 先用 locale 自己的代码页。经过这些路径的分支，只能由 CI 与真机证明。
- 会让 CRT 终止的名字，也必须在真机上下结论。
- 以 `".850"` 或复合名字 `LC_CTYPE=.850` 构造时，`ctype_name()` 报出的 `".850"` 也随用户的区域设置而变，与 `""` 的 `".1252"` 同理（`windows/clocale_backend.h:785`）。
- 改 `windows/clocale_backend.h` 里选名字的部分（`clocale_pick_ctype_name`）时，要在真机上重新枚举全部用户缺省区域：系统代码页为 65001 的一支没有仓库用例（187、207）。
- `stamp_input_iterator::rollback()` 抛出后，只有抛出的那一步没有移动底层迭代器时才能再调用（`stamp_input_iterator.h:313`，194）。
- 包装单趟、能后退的迭代器时，`stamp_input_iterator` 不支持自移动赋值（`stamp_input_iterator.h:392`，192）。
- macOS 上 `LC_ALL=UTF-8` 这类缺类别的 locale：直接给名字能建，以 `""` 构造则抛 `io_error`，与系统的 `setlocale` 一致。
- `-ffast-math` 会让 `lru_cache` 挡不住 NaN 键，属调用方违约。

## 已接受的风险与维护者裁决

- musl 上不支持在早登记的子进程回调里再 `fork`（`copyable_mutex.h:378`，193）。
- 没有 fork 标记页，又 fork 进另一个 PID 命名空间且进程号恰好相同时，早登记的子进程回调里加锁不受保护（71）。
- 读 UCRT 未公开的 `__crt_locale_data`：布局不符时抛 `io_error`，不会读错数据。Server 2022、2025 有 CI，10.0.10240 到 10.0.26100 的源码布局相同；
  Windows 10/11 客户端没有直接跑过（175）。
- 指定了非 ANSI 代码页、几种写法又都交不回的 locale，构造时抛 `io_error`。
  本机（Wine 加 2015 年的 UCRT）枚举 1184 个，有 5 个因三字母缩写是通用的 `ZZZ` 或解析为中性名而被拒；真机没有统计过（116、128）。
- macOS 上 `clocale_load_mutex()` 的修法只在 Linux 镜像上对照过，真机只跑用例（169）。
- `crt_alloc_failure` 在 debug 与 ASan 构建下只跑一部分，分配失败路径由 release 构建覆盖（130）。
- en-US 的小数点、千位分隔符或货币符号达到 16 个字符时，有名字的 locale 全部抛 `io_error`；Windows 给的上限是 4 与 13（200）。
- `lru_cache::put()` 约需 `2 * sizeof(TV)` 的栈，值很大时会栈溢出；库内的值都是 `shared_ptr`（201）。
- `copyable_mutex` 在子进程里重建时 `TMutex()` 抛出，析构里重试又抛出，成员析构就作用在没有构造成的对象上（202）。
- 用户拿 `sing_temp` 写的单例：首建它的模块要留在内存里，直到最后一个 init 析构。以 `-fvisibility-inlines-hidden` 构建时违反它会崩溃（203）。
- macOS 上在早登记的子进程回调里再 `fork`，没有验证过；同类情形在 glibc 上正常，在 musl 上不支持（204）。
- 登记 fork 回调的模块由谁钉住，维持现有设计，以"登记之前必须已经钉住"为契约，不改成只由 `libiov2` 登记（190，2026-12-25 裁决）。
