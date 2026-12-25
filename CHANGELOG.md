# Changelog

[中文](#中文) | [English](#english)

---

## 中文

本文件记录 IOv2 主线（`main` 分支，tag 形如 `vX.Y.Z`）的版本变化，版本号遵循
[语义化版本](https://semver.org/lang/zh-CN/)，格式参照
[Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)。

`book-v1.*` 是《重构C++ IO流》（李伟 著，中文版第 1 版，人民邮电出版社，2026 年 6 月）
配套代码的独立发布线（GPL-3.0-or-later），代码冻结在出版时的状态，版本号与本库无关，
不在本文件记录。此后的书籍直接基于本库主线 1.x，不另设发布线。

### [Unreleased]

#### 新增

- `clocale_wrapper::handle()`：底层 C 库 locale 的句柄，供平台后端调用接受 locale 参数的函数。
  POSIX 上是 `locale_t`；Windows 上是库内部的结构体指针，只能交还给 IOv2 的后端。`ctype`、
  `collate`、`timeio` 的配置类改用它，不再是 `clocale_wrapper` 的友元。
- `clocale_wrapper::ctype_name()`：本 locale 的 `LC_CTYPE` 类别解析后的名字，即原来 `name()`
  报的那个，名字取自哪个类别从函数名上就看得出。
- `copyable_mutex<TMutex>` 转发限时加锁 `try_lock_for()`、`try_lock_until()`、`try_lock_shared_for()`、
  `try_lock_shared_until()`，`TMutex` 有哪个就有哪个（如 `std::timed_mutex`、`std::shared_timed_mutex`）。

#### 变更

- **共享库模式不兼容**：`libiov2` 不再导出 `detail::copyable_mutex_fork_state()` 与
  `detail::copyable_mutex_watch_fork()`，改为导出数据 `detail::copyable_mutex_fork_state`，即
  `copyable_mutex` 的进程级 fork 记录。按 2.0 以共享库模式编译的程序须重新编译；header-only
  模式不受影响。`pthread_atfork` 的回调改在模块载入时登记，`copyable_mutex` 构造时不再调用任何
  函数。`lru_cache` 也多了一个成员（见「修复」），导出的 `s_ori_facet_buf` 布局随之改变。
- `stamp_input_iterator` 注明供库内部使用。它包装 `ichannel_iterator` 时，后置 `++` 不再返回值，
  后置 `--` 删去，也不再声明 `iterator_category`，只满足 C++20 的 `std::input_iterator`。所有副本
  共用同一个通道，后置 `++`、`--` 返回的副本读到的是步进之后的字符：`*it++` 取到下一个字符，
  在最后一个字符上抛 `eof_error`。`timeio` 改为不经后置 `++` 读 `%z` 的数字，此前纪元格式里的
  `%z` 从流中解析会因此出错（真实 locale 的纪元格式不含 `%z`）。包装双向迭代器时不变。
- `timeio::get` 解析 `%EY` 时，双向迭代器不再包进 `stamp_input_iterator`，改为在它的副本上逐个
  试纪元格式。含日期的解析因此不再为包装后的迭代器再实例化一份解析代码，目标代码与编译时间都随之
  减少。调用方自己传入的双向 `stamp_input_iterator`（按 `std::bidirectional_iterator` 判定）也因此
  能解析 `%EY`，此前一律失败；单趟的仍然失败。只有四个关系运算符、没有 `<=>` 的随机访问迭代器，以及
  差值为整数类类型的迭代器，此前交给 `timeio::get` 做含日期的解析即编译失败（包装后的迭代器比较大小、
  回退都编不过），现在不再包装，随之可用。
- `ichannel_iterator` 声明 `iterator_concept` 为 `std::input_iterator_tag`，不再满足
  `std::forward_iterator`。它没有声明迭代器标签，C++20 的概念于是按随机访问判定，它又有前置、后置
  `++` 与 `==`，便被当成多趟的前向迭代器，而它的所有副本共用一个通道。把它当前向迭代器用的代码（如
  要求 `forward_range` 的 ranges 算法）此前能编译、结果却不对，现在编译不过。C++17 的
  `iterator_category` 仍是 `input_iterator_tag`，不变。
- Windows 上，`clocale_wrapper` 只接受五个类别各给一次、每个都是 CRT 认得的名字的复合名字
  （`"LC_COLLATE=…;LC_CTYPE=…;…"`），否则抛 `io_error`，与 glibc 一致。与 CRT 一样，以 `LC_` 打头的
  名字才算复合名字，末尾可以有一个 `;`。此前 CRT 只要有一个类别认得就接受，缺的和不认得的类别沿用
  调用线程原来的 locale：`"LC_CTYPE=C"` 的结果随调用线程而变，含不认得类别的名字悄悄得到别的 locale。
- Windows 上，`clocale_wrapper` 读 UCRT 未公开的内部数据 `__crt_locale_data`（Windows SDK 10.0.10240 到
  10.0.26100 的 UCRT 源码里布局相同），每个模块第一次构造时核对一次，不符时构造抛 `io_error`。Wine 自带的
  `ucrtbase.dll` 布局不同：以动态 CRT（`/MD`）在 Wine 下运行的程序，构造有名字的 locale 与解析用户缺省
  locale 都抛 `io_error`；静态链接 UCRT（`/MT`）的程序不受影响。共享库模式下 `clocale_wrapper` 的内部
  结构随之改变，已在上面「共享库模式不兼容」一条之列。
- Windows 上，`clocale_wrapper` 不再因为找不到一个在任何线程里都切得回这个 locale 的名字而拒绝构造：库
  不再切换线程，这样的名字没有用处了。仍须有一个在任何线程里都构造得回同一个 `LC_CTYPE` 的名字供
  `ctype_name()` 报告，否则照旧抛 `io_error`。构造因此少调三次 `_wcreate_locale`。
- header-only 模式下，Linux（glibc）上包含 `copyable_mutex.h`（几乎所有流头文件都会间接包含）的模块
  载入后不可卸载，与 macOS 和共享库模式相同：`dlclose` 之后它仍留在内存里，再以同一路径 `dlopen`
  得到的仍是这一份，要载入新版本须换一个文件名。原因见「修复」里 Linux 插件卸载一条。为此 Linux 上
  要链接 libdl（`-ldl`，glibc 2.34 起是空库）：CMake 包与 `iov2.pc` 已带上，不经它们构建的须自行加上。
  以 `-static` 链接时 glibc 的链接器会对其中的 `dlopen` 告警（加 `-Wl,--fatal-warnings` 即链接失败），
  可以忽略：静态程序里运行时从不调用它。
- **源代码不兼容**：概念 `unordered_key<T>` 收紧，`std::hash<T>` 的调用与 `T` 的 `==` 须为 `noexcept`，结果分别
  就是 `std::size_t` 与 `bool`，不再接受只能转换过去的类型；`std::hash<T>` 对象自身的拷贝、移动与交换也须为
  `noexcept`。`lru_cache` 的键与 `prefix_tree` 的字符类型随之。两者比较键一律用 `==`，
  不再使用程序对 `std::equal_to<T>` 的特化（特化对象拷贝或移动时抛出，同样使容器此后释放后使用）。
  内建类型、`std::string` 等都满足；此前接受、现在编译不过的有：哈希或 `==` 可能抛出的键（含标准库里哈希
  没有声明 `noexcept` 的，如 `std::unique_ptr`、`std::vector<bool>`）、
  哈希返回浮点数的键（转换成 `size_t` 越界即未定义行为）、哈希返回整数类型而非 `size_t` 的键、哈希对象拷贝或
  移动可能抛出的键（移动 `lru_cache`、`prefix_tree` 时在其中抛出，此后再用它们即释放后使用）。理由：扩容时
  标准库对每个键重新求哈希、比较，其中抛出时 libstdc++ 在若干路径上终止进程，MSVC STL 清空整张表；
  `lru_cache` 为此做的预留与回滚都靠猜标准库的实现，几次猜漏。现在 MSVC STL 上 Capacity 大于 65536 的
  缓存扩容中途也不会清空。哈希或 `==` 里调用同一个缓存时，拒绝的异常逃出 `noexcept`，进程终止。
- `lru_cache::put()` 约束值可移动赋值。不可赋值的值（如带 `const` 成员的）此前调用它就编译不过，只是错误报在
  头文件内部；`try_put()` 不要求。
- `lru_cache` 注明供库内部使用。

#### 废弃

- `clocale_wrapper::name()`：改用 `ctype_name()`，两者相同。名字只取自 `LC_CTYPE` 一个类别，叫
  `name` 容易误以为是整个 locale 的名字。已标为 `[[deprecated]]`，计划在 3.0 中删除。

#### 移除

- **源代码不兼容**：`clocale_user`，临时切换调用线程 C locale 的守卫。库内部已不再使用它：Windows 上各处
  改为把 locale 交给 UCRT 的 `_l` 函数、读它的内部数据或按名字调 NLS，不切换任何线程；POSIX 上改用库内部的
  `uselocale` 作用域。它在 Windows 上要让线程进入 per-thread 模式、按名字切换再恢复，持有加载器锁时可能
  死锁，链接 `threadlocale.obj` 的程序里恢复不了线程的 locale（见「修复」），名字只在本线程收得回的 locale
  还要起临时线程确认。需要临时切换的代码请直接使用平台接口：POSIX 的 `uselocale(wrapper.handle())`，
  Windows 的 `_configthreadlocale` 与 `setlocale`。本节其余各条里关于 `clocale_user` 的修复随之不再适用。
  共享库模式下 `clocale_wrapper` 的 Windows 内部结构再次改变，已在上面「共享库模式不兼容」一条之列。

#### 修复

- Windows 上，`ctype<wchar_t>` 的 `narrow` 不再把映射到字节 0xFF 的字符当作没有单字节表示，例如 1252 的
  ÿ、1251 的 я（俄语常用字母）。UCRT 的 `wctob` 把字节当带符号的 `char` 返回，0xFF 得到 -1，与 `EOF` 相同；
  现在改用 `wcrtomb`，结果恰为一个字节时取那个字节，其余字符的结果不变。glibc 与 macOS 不受影响。
- glibc 上，多个线程同时首次使用不同的 locale 时，`numeric` 与 `monetary` 不再可能取到别的线程那个 locale 的标点与
  货币格式，或读到已卸下的 locale 数据而崩溃。取错的数据此前还会留在缓存里，此后用这个 locale 的流都写错、读错。
  原因是 glibc 的 `localeconv()` 把结果写进全进程共用的缓冲区；现在改为经 `nl_langinfo` 读取，取到的数据与
  `localeconv()` 相同。macOS 与 Windows 不受影响。
- macOS 上多个线程同时构造 locale（`clocale_wrapper`、`locale<T>`、宽字符流的转换器）不再使进程崩溃。Apple 的
  `newlocale` 不加锁地使用静态数据，IOv2 现在逐个载入有名字的 locale；程序别处直接调用 `newlocale`、`setlocale` 或
  构造有名字的 `std::locale` 仍须避免与之同时进行。共享库模式下 `libiov2` 为此多导出 `detail::clocale_load_mutex()`。
- 浮点数的输出与输入不再每次构造一个 `"C"` locale，改用各线程共用的一个；Windows 上省去的开销尤其大。
- Windows 上，浮点数的输出与输入不再切换调用线程的 locale，改为把 `"C"` 的 `_locale_t` 直接交给 UCRT
  （`__stdio_common_vsprintf`、`_strtod_l` 等）。真机上每个值的开销：全局模式从约 0.8 µs 降到 0.2 µs；
  per-thread 模式从约 13 µs 降到 0.2 µs，也不再在线程第一次遇到时起临时线程确认它能否切回。构造、拷贝
  `clocale_wrapper("C")` 同样不再切换或起线程，持有加载器锁时也可进行。
- Windows 上，构造 `clocale_wrapper` 与解析用户缺省 locale（标准流的初始 locale）不再切换线程，也不再起
  线程：改在调用线程上用 `_wcreate_locale` 构造，名字、代码页等从 UCRT 的内部数据读出。此前调用线程处于
  per-thread 模式时，构造要先起一个线程确认它的 locale 恢复得了，持有加载器锁时（`DllMain`、DLL 的静态
  初始化与析构，如 `FreeLibrary` 期间）因此死锁；现在构造不论线程模式都可以在那里进行。复制不再调用 CRT，
  副本与原对象共用同一个建好后不再改变的 locale。
- Windows 上，`code_cvt` 的多字节转换与宽字符 `ctype` 的 `widen` 表、`narrow` 不再切换调用线程的 locale，
  改为把 locale 直接交给 UCRT 的 `_mbtowc_l`、`_isleadbyte_l`、`_wctomb_s_l`；真机上逐个比对过全部已安装
  代码页的全部输入，结果与切换线程时相同。真机上 per-thread 模式下每次 `narrow` 从约 115 µs 降到约 15 ns，
  也不再在线程第一次遇到时起临时线程确认它能否切回。
- Windows 上，`numeric` 与 `monetary` 读取 locale 的标点与货币格式时不再切换调用线程的 locale，改为从 locale
  自己的 UCRT 内部数据读出 `localeconv()` 在切换后的线程上给出的同一份 `lconv`；`timeio` 本来就经 NLS 按名字
  读取，现在调用处也不再切换线程。包含标准流的 DLL 因此在宿主线程处于 per-thread 模式、与它共用动态 CRT
  （`/MD`）时也能载入、卸载：此前标准流在 DLL 静态初始化时进的守卫要起线程确认能否切回，在加载器锁下等它，
  `LoadLibrary`、`FreeLibrary` 都不再返回。
- Windows 上，链接 VC 的 `threadlocale.obj`（或调用过 `_configthreadlocale(-1)`）的程序里，构造、复制
  `clocale_wrapper` 与数值格式化不再把调用线程的 C locale 换掉。这种程序里每个线程各有各的 locale，
  `_configthreadlocale(0)` 却报全局模式，库据此不保存线程原来的 locale、恢复时只改模式，线程便停在库最后
  切换到的 locale 上，此后 `printf`、`strtod` 等都按它运行。现在库不再切换任何线程。
- Windows 上，header-only 模式的 DLL 被 `FreeLibrary` 卸载时，不再泄漏其它线程的内存。库此前在 per-thread
  模式的线程上用一个 `thread_local` 记下"本线程能否切回"的答案；卸载只析构调用 `FreeLibrary` 的那个线程的
  这份，其它在该 DLL 里用过库的线程，每个每次卸载泄漏一份。这个 `thread_local` 已随切换机制删除。
- Windows 上，以双字节代码页（如 932、936）的 locale 读入时，`code_cvt` 不再读到输入末尾之外。UCRT 的
  `mbrtowc` 遇到前导字节时按 `strlen` 计算输入长度，而交给它的数据不以 NUL 结尾，于是一直读到内存里某处
  的零字节为止：数据之后紧接着不可读的内存页时进程崩溃。现在至多读一个字符的两个字节。
- 输入还没到末尾、却已没有字符可读时，`operator>>` 不再丢掉刚读完的值而流仍显示成功。这样的输入有：以移位序列结尾的状态
  依赖编码文本（如 IOv2 自己写出的 ISO-2022-JP 文件）、打开后变短的文件、要读一次才知道到了末尾的自定义设备。
  `ignore(n)` 在这样的末尾也不再多算一个字符，而是置 `eofbit`。为此，`ichannel_iterator` 与末尾比较时会预读一个字符，
  其字节不合法时 `cvt_error` 在比较时就抛出；于是 `boolalpha` 的 `true` 后面紧跟不合法的字节时，这次读取即报失败，
  与整数相同。
- 自定义 `io_traits::sread` 里逃出的 `eof_error` 现在使 `operator>>` 同时置 `strfailbit` 与 `eofbit`；此前只置 `eofbit`，
  即算作成功。
- Windows 上主线程处于 per-thread locale 模式时，静态对象的析构函数里构造 `clocale_wrapper`、`locale<T>`，或经宽字符流转换，不再用到
  已析构的 `thread_local` 缓存：调试版 CRT 下进程会在退出途中中止，这条输出与其后的静态析构随之丢失。
- 用户自己的 `sing_temp` 单例登记了退出钩子、构造函数在共享库里类外定义、`init` 在另一个模块里构造时，退出时执行钩子、不再析构单例。
  此前钩子记在静态量里，库与该模块各有一份时（ELF 上以 `-fvisibility-ms-compat` 或 hidden 编译，Windows 的 DLL），`init` 读到的是自己那份空值，
  钩子不执行（缓冲内容丢失），单例被析构，之后按钩子的承诺继续使用它即是释放后使用。钩子现在存在单例里。
- `timeio` 的 locale 数据里替代数字有重复时，构造函数抛 `io_error`，与星期、月份名重复时相同；此前抛出的是
  `std::runtime_error`。
- 信号处理函数在另一次 `fork()` 进行途中又 fork、其子进程从处理函数返回继续运行时，这个子进程此后 fork 出的进程
  不再可能永久阻塞在别的线程持有的 `copyable_mutex`（标准流的锁等）上。
- 比 IOv2 早登记的 `pthread_atfork` 子进程回调先 fork 再加锁时，不再永久阻塞在 fork 时别的线程持有的
  `copyable_mutex` 上。
- `lru_cache` 与 `prefix_tree` 的值类型重载了一元 `&` 时，命中不再可能被报成未命中或编译不过。
- `lru_cache` 不再缓存不等于自身的键（如 `double` 的 NaN）：`put()` 什么也不做，`try_put()` 返回 false。此前这样的键
  存进去后查不到，等它被驱逐时缓存对哈希表的 `end()` 执行 `erase`，是未定义行为（UBSan 报错，MSVC 调试版访问违例）。
- `lru_cache` 被驱逐的值，以及 `put()` 替换下来的旧值，析构时可以调用同一个缓存（例如值里持有的对象析构时回写缓存）。
  此前被驱逐的值在驱逐与插入之间析构，其中的 `put()` 会让新放入的项留在链表里、不在哈希表里，之后驱逐它同样
  `erase(end())`；替换下来的旧值在赋值内部析构，其中的 `put()` 可能驱逐正被赋值的那一项，随后访问已释放的节点。
  现在它们都在调用返回、缓存恢复一致之后才析构。替换时新值就地赋给原来的项，`get()` 给出的指针仍有效。
  除此之外，缓存的调用期间由其中运行的用户代码（键与值的拷贝、移动、赋值，哈希，`==`）再调用同一个缓存，
  此前是未定义行为，现在缓存查得出来：`get()`、`put()`、`try_put()` 抛 `std::logic_error`，什么也不改；出自析构函数的
  （驱逐时键的析构、缓存析构或移动赋值时项的析构）异常逃出析构函数，进程终止。
- `stamp_input_iterator` 包装双向迭代器时：
  - 被包装的迭代器按 C++17 是随机访问、按 C++20 只是双向的（如 `operator[]` 返回值而不是引用），
    包装后的 `iterator_category` 不再是 `random_access_iterator_tag`，改为 `bidirectional_iterator_tag`。
    包装器的随机访问运算按 C++20 概念提供，此前 `std::distance`、`std::advance`、`std::next`、
    `std::lower_bound` 等按类别分派的算法因此编译不过。
  - 移动构造与移动赋值的 `noexcept` 随被包装迭代器的移动而定。此前无条件 `noexcept`，被包装迭代器的
    移动抛出时进程终止，`std::vector` 等也会误以为移动不抛。
- `stamp_input_iterator` 包装双向或单趟可后退的迭代器时，前进的步数改用不窄于 `std::ptrdiff_t` 的类型计数。
  此前以被包装迭代器的 `difference_type` 计数，而 `std::weakly_incrementable` 允许它是 `signed char`
  一类的窄类型：净前进 128 步就回绕成负数，`rollback()` 不退反进，输入不够长时越界；`difference_type`
  为 `int` 时越过 `INT_MAX` 步是有符号溢出。双向特化的 `rollback()` 按 `difference_type` 容得下的长度分段后退。
- Capacity ≤ 65536 的 `lru_cache` 一律在第一次插入时预留哈希桶，此后不再扩容。此前只在判断键的哈希或比较
  可能抛出时才预留，判断要猜 MSVC STL 扩容时实际求值的表达式（哈希结果按 `static_cast<size_t>` 直接初始化，
  `==` 经 `std::equal_to` 按 `return a == b;` 复制初始化成 `bool`），几次都猜漏：哈希返回能转换成 `size_t`
  的类型（`unordered_key` 允许，`std::hash` 本身的要求不允许）、`==` 的结果有不抛的 `explicit operator bool`
  和可能抛出的隐式转换（如 `operator int`）、哈希结果有不抛的隐式转换和可能抛出的 `explicit operator size_t`。
  漏判时缓存不预留，扩容中途抛出就清空整个缓存，违反 Capacity ≤ 65536 时不会清空的承诺。预留在三种标准库上
  都不比逐步扩容到满时多占哈希桶，只是提前分配；从不装满的缓存会多占，容量 65536 时至多约 1 MiB。
  libstdc++ 上哈希结果的转换抛出时由标准库终止进程，与 `lru_cache` 无关。这些键现在都不再满足
  `unordered_key`（见「变更」），预留仍保留，只为省去扩容。
- Linux（glibc）上，以 header-only 方式包含 IOv2 的插件被 `dlclose` 时，宿主进程不再因另一线程
  正在 `fork`（包括 `system()`、`popen()`）而偶发崩溃。`copyable_mutex.h` 在模块载入时以
  `pthread_atfork` 登记回调；glibc 卸载模块时注销它们，却不等待正在进行的 `fork`：`fork` 在调用
  每个回调之前释放登记表的锁，已取到插件回调的那次 `fork` 随后执行到已解除映射的代码（SIGSEGV），
  崩在与插件无关的线程里（glibc 2.36 起，以及带 BZ #24595 回补的 2.34、2.35 稳定分支如此，发行版
  不一定带；实测 2.31、Ubuntu 22.04 的 2.35 不崩）。受影响的是有自己一份 fork 记录、因而卸得掉的
  插件：以 `-fvisibility=hidden` 或 `-fno-gnu-unique` 编译，或 clang 编、宿主不含 IOv2；g++ 默认编出的插件本来就卸不掉。现在这样的
  模块载入后不可卸载（见「变更」）。`copyable_mutex` 的 fork 标记页也改为 fork 记录里整页对齐的零
  初始化成员，不再另行 `mmap`：记录因此在 x86 上大 4 KiB，在其他架构上大 64 KiB（Linux 在那里的
  最大页），在模块的 `.bss` 里，不用的页不占物理内存。
- Windows 上，`clocale_wrapper` 不再把会让 UCRT 终止进程的 locale 名交给它。真机上（Wine 不复现）UCRT 对某些名字
  不是拒绝，而是以无效参数终止进程（0xC0000409），装无效参数处理函数也拦不住：如 `"de-DE."`、`"Ewe_Togo."` 后点号
  之后达 16 个字符（修饰符计在内，如 `"Ewe_Togo.1252,xxxxxxxxxxxx"`）。现在只把与 CRT 自己的名字同一形状的名字交给它：
  `""`、`"C"`、`语言[_国家][.代码页]`、`.代码页`，代码页为 1–5 位数字（1–65535）或 `ACP`、`OCP`、`utf8`、`utf-8`，
  语言、国家各 1–64 个字符（ASCII 字母数字、空格、`-()'&` 与 U+00A0 起的字符）；复合名里每个类别的名字同样检查。
  其余名字抛 `io_error`。第一个 `,` 起的修饰符不再交给 CRT，于是 `"de-DE,x"` 按 `"de-DE"` 接受（CRT 自己拒绝它）。
  Windows 自带的名字都是这一形状：Server 2022、2025 上 887–943 个 locale 及其排序变体，以 BCP-47 名、英文与缩写的
  "语言_国家"名，带或不带代码页，连同 CRT 读回的名字，都照旧接受。
- Windows 上，`clocale_wrapper` 保存的名字在任何线程里都切得回同一个 locale。UCRT 按线程记着上一次解析的名字及其
  读回名，再交进其中任一个时不重新解析；此前后端保存 CRT 的读回名、并在同一线程里验证，被这份记忆骗过。真机上
  `"English_SHN"`、`"Dutch_BES"`（读回名含逗号）、`"ZZZ_NGA"`（`"Edo_Nigeria.1252"`）、`"ZZZ_TZA"` 构造成功，可换个
  线程拷贝、`clocale_user` 都抛 `io_error`，`ctype_name()` 报出的名字交回构造也抛；`"ZZZ_TGO"`（埃维语、多哥）读回
  `"Ewe_Togo.utf8"`，换个线程会解析成英文数据的另一个 locale，拷贝与 `clocale_user` 便悄悄切到它。用户缺省 locale
  为 en-SH 时以 `""` 构造同样如此。现在构造时先让 CRT 忘掉、再交回候选名，确认得到同一个 locale（各类别的 NLS 名
  与代码页），依次试 CRT 的读回名、构造时给的名字、BCP-47 写法（`"en-SH"`、`"asa.utf8"`）、复合名字里给 `LC_CTYPE` 的
  名字（如 `".850"`），以 `""` 构造时最后再试只写代码页的写法（英文系统上用户缺省 locale 为 ru-RU 时是 `".1252"`，即当前
  用户的缺省 locale 加这个代码页），都不行时抛 `io_error`；
  `ctype_name()` 同样挑选，并且只挑本类构造接受的形状（Wine 上 `"ZZZ_MMR"` 读回的 `"_Myanmar (Burma).936"` 不再
  报出）。原在 per-thread 模式、locale 是这种名字的线程，构造任何 wrapper 都抛 `std::bad_alloc` 且线程已被改掉，
  `clocale_user` 结束后线程停在它切换到的 locale。现在调用线程已在 per-thread 模式时，先在临时起的线程上确认它
  恢复得了（按名字，不行时按 BCP-47 写法，线程此后报出的名字是这个写法；每线程记住最近几个答案，因此不宜在持有
  加载器锁时进行）；恢复不了时，构造、拷贝与 `""` 的解析改在临时线程上做、调用线程不动，`clocale_user` 抛
  `io_error`、线程不动。线程原在全局模式时不再保存、恢复它的名字：回到全局模式的线程跟随全局 locale。
- Windows 上，名字含非 ASCII 字符、`LC_CTYPE` 代码页又不是默认 ANSI 代码页或 UTF-8 的 locale，`ctype_name()` 报出的名字交不回：
  `"Norwegian Bokm\xE5l_Norway.850"` 报作 `"Norwegian Bokml_Norway.850"`（字符被代码页 850 转丢），交回即抛 `io_error`；ISCII 代码页
  （57002–57011，真机上能作 `LC_CTYPE`）下报空串，交回即悄悄得到用户缺省 locale。现在这类 locale 报 CRT 的三字母缩写写法
  （`"NOR_NOR.850"`），同样先验证在任何线程里得到同一个 locale；没有任何写法能交回的 locale 构造时抛 `io_error`。
- `stamp_input_iterator` 与哨兵比较的 `operator==` 由隐藏友元模板改为成员函数（三个特化相同）。友元经 ADL 进入一切以它为模板
  实参的类型的比较，`TSent` 推成那个类型后求 `sentinel_for` 又回到同一个比较，约束依赖自身：g++、clang（含 clang-cl）上
  `std::vector<stamp_input_iterator<…>>` 的 `push_back`、range-for、`std::find`，`std::reverse_iterator`、`std::optional` 的比较都编译
  不过，`timeio::get` 接受的双向 stamp 因此放不进容器。cl.exe 前端不触发。标准库的 `std::basic_const_iterator` 同样如此处理（LWG 3769）。
- Windows 上，复合 locale 名的 `LC_TIME` 若用了 `LC_CTYPE` 不接受的代码页（如
  `"LC_TIME=German_Germany.10001;…"`；真机上 10001、50220、52936、55000、57006 等），`timeio<char>`
  不再按 `LC_CTYPE` 的代码页窄化月名、星期名与格式串。UCRT 不报 `LC_TIME` 的代码页，后端借
  `LC_CTYPE` 去量，`LC_CTYPE` 拒绝时便退回它自己的代码页，与 CRT 自己的 `strftime` 输出的字节不同。
  现在改取 CRT 读回的 `LC_TIME` 名字末尾的代码页，只有读回名不带代码页时才仍取 `LC_CTYPE` 的。
- `copyable_mutex` 在 fork 出的子进程里没加过锁就析构时不再永久阻塞。此前只有加锁时才把 fork 时
  别的线程持有的锁原地重建，析构则直接销毁子进程从父进程复制来的旧状态：libc++ 的
  `std::shared_mutex`、`std::timed_mutex` 内含条件变量，fork 时若有线程在等这把锁，glibc 的
  `pthread_cond_destroy` 会一直等那个子进程里并不存在的等待者。多线程程序 fork 后 `exec` 失败、
  子进程 `exit()` 时的静态析构即是这一形态。现在析构前先做与加锁相同的检查。libstdc++（其
  `shared_mutex` 是 pthread 读写锁）、macOS 与库内的实例（只用 `std::mutex`、
  `std::recursive_mutex`）都不曾受影响。
- 自移动赋值（`x = std::move(x)`）不再改变 IOv2 的对象。此前 12 个类型的移动赋值是默认生成的，
  自移动经标准库容器的移动赋值清空状态：`prefix_tree` 在 libc++ 上整棵树被清空，并以大小 0 归还
  桶数组（[llvm/llvm-project#250386](https://github.com/llvm/llvm-project/issues/250386)）；
  `vigenere_cvt` 及其 creator 丢掉密钥；`code_cvt` 与 `code_cvt_stdio` 的 creator 丢掉编码名，转
  换器改按环境 locale 构造；`ichannel` 等通道丢掉压回的字符；`ios_base` 与各个流丢掉 pword 和回调；
  `numeric`、`monetary`、`timeio` 丢掉标点、货币符号、名字表与纪年表；`time_parse_context` 丢掉
  已匹配的纪年；ichannel 上的 `stamp_input_iterator` 丢掉读过的记录，`rollback()` 什么也退不回。
  现在这些类型的移动赋值都先判断自赋值。约定写进了 README 的"自移动赋值"一节；只有公开成员的
  结构体照 `std::pair` 处理，`detail` 内的类型不作承诺。

- Windows 上，线程处于 per-thread locale 模式、且所在 locale 的名字 CRT 报回后自己读不回时
  （较新的 Windows 上的 `quc`），IOv2 临时切换这个线程的 locale 之后不再把它留在别的 locale 上。
  涉及的操作有：构造 `clocale_wrapper`、`clocale_user` 结束（包括嵌套的内层），以及解析初始
  locale。现在切换前线程的 locale 以宽名字保存。
- `sing_temp` 的退出钩子只执行一次：计数第一次归零时执行，此后再来的 init 对象只增减计数。此前每次
  计数归零都会再调用钩子，析构单例的钩子（文档曾允许）会把单例析构两次。文档改为钩子不得析构单例
  （迟到的 init 对象的 `get()` 仍返回它），需要在退出时析构的单例不登记钩子即可。库里的标准流等
  单例不受影响。
- `prefix_tree::max_match` 对别的字符类型的输入只比对 ASCII 字符。此前以转换前后数值是否不变来
  判断，结果取决于 `char` 有无符号：`char` 无符号的平台上 U+00C3 U+00A9（"Ã©"）、Windows 的
  `wchar_t` 输入里 U+FFC3 U+FFA9 都会匹配上以 UTF-8 存储的键 "é"。库里以字节为键、拿别的字符类型
  来查的只有时区树，它的键全是 ASCII，行为不变。
- `lru_cache` 自移动赋值不再出错。此前默认生成的移动赋值在 libstdc++ 上会清空链表而保留哈希表，
  表里的迭代器指向已释放的节点，之后查找原有的键即释放后使用。MSVC STL 上移动构造中途分配失败时，
  源对象也会留下这样的迭代器。现在移动构造先构造空对象再与源交换，移动赋值检查自赋值；两者在
  libstdc++ 与 libc++ 上为 `noexcept`。库里的 `lru_cache` 从不移动，不受影响。
- `lru_cache` 已满时插入新项、驱逐最久未使用的项，若此时键的哈希或比较抛出异常，缓存不再永久多出
  一项。此前驱逐在新项加入之后进行，又不在回滚范围内：调用方收到异常，新项却已插入，项数从此比
  容量多一。现在驱逐在新项加入哈希表之前进行，抛出时缓存不变；新项加入哈希表时抛出，新项不留下，
  被驱逐的项也不恢复。库里的键哈希与比较都不抛，不受影响。
- MSVC STL 上，`lru_cache` 已满时插入新项、驱逐最久未使用的项，若此时键的比较抛出异常，不再终止
  进程。MSVC STL 的 `unordered_map::erase(key)` 只要哈希函数不抛就声明为 `noexcept`，却也调用比较，
  比较在里面抛出即 `std::terminate`，`lru_cache` 的回滚执行不到。现在驱逐先 `find`、再按迭代器
  `erase`，比较抛出时缓存不变，结果与其它抛出点相同。库里的键比较不抛，不受影响。
- `timeio::get` 解析 `%EY`（以及展开到它的 `%c`、`%x`、`%Ec`、`%Ex`）时，以调用方给的哨兵判断
  输入结束。此前尝试纪元格式时把哨兵换成了值初始化的迭代器：自己记着末尾、在末尾与
  `std::default_sentinel` 相等的迭代器会越过末尾继续读；`std::counted_iterator` 违反比较的前置
  条件，MSVC 的调试迭代器在此断言。只在 locale 有纪元时发生，`ichannel_iterator` 与一对迭代器
  不受影响。
- `stamp_input_iterator` 包装双向迭代器时，以 `std::default_sentinel_t` 构造改为 `explicit`。此前
  `std::default_sentinel` 能隐式转换成它：底层迭代器（如 `std::vector` 的迭代器、指针）不接受
  `std::default_sentinel` 时，`it == std::default_sentinel` 照样编译，比较的却是值初始化的迭代器
  （未定义行为，调试模式下断言）；`std::sentinel_for` 也因此误判为真，`std::ranges::find(it,
  std::default_sentinel, x)` 之类会越过末尾读。现在这样的写法编译不过。直接初始化
  （`stamp_input_iterator<…> it{std::default_sentinel}`）不受影响，库里没有用到这个转换。
- `%EY` 的一个纪元格式失败、改试下一个时，对 C++20 概念为双向、C++17 类别只是 input 的迭代器
  （如按值返回的 `std::views::transform` 的迭代器）也能退回起点。此前回退用的 `std::advance` 按
  C++17 类别处理，这类迭代器原地不动（开启标准库断言时 abort），下一个格式从中途开始匹配，合法的
  输入（如 ja_JP 的「令和元年」）解析失败。MSVC STL 不受影响。
- Windows 上，长于 130 个字符的 locale 名字也能构造 `clocale_wrapper`。复合名字很容易超过这个长度，
  例如 `setlocale(LC_ALL, ""); setlocale(LC_NUMERIC, "C")` 之后 `setlocale(LC_ALL, nullptr)` 报出的
  名字；此前交给 `clocale_wrapper` 会抛异常，窄字符的 `_create_locale` 不接受这么长的名字。现在
  以宽字符的名字创建、复制、切换 locale。
- Windows 上，用户缺省 locale 的名字 CRT 报回后自己读不回时（较新的 Windows 上的 `quc-Latn-GT`），
  以 `""` 构造的 `clocale_wrapper` 的 `name()` 报 BCP-47 名字（如 `"quc-Latn-GT"`），此前报 `""`；
  拷贝与守卫也不再按届时的用户缺省重新解析。解析初始 locale 时同样用 BCP-47 名字，此前
  `ori_facet_buf` 在这样的机器上把各类别的初始 locale 悄悄降成 `"C"`。
- `prefix_tree` 析构时不再按键长递归。此前每个字符要几层栈帧，很长的键会让析构爆栈、进程终止：Linux
  默认栈下键长几万字符，Windows 1 MB 栈的调试构建下一千多个字符就够了。`timeio` 的星期名、月份名、纪元
  名等都以它为表，派生 `timeio_conf` 给出这样长的名字即可触发；真实 locale 的数据远不到这个长度。
- `zlib_cvt` 在最后一个字符之后即报到达末尾，压缩流被截断时报错。此前要等 zlib 处理完流尾才知道
  流已结束，而交出最后一个字符时流尾往往还在下层：`is_eof()` 报未到末尾，`istream >> int` 读以
  `"123"` 结尾的压缩流时读不到值、只置 eofbit，`ichannel_iterator` 走不到哨兵、在不存在的字符上抛
  `eof_error`。反过来，下层读空时 zlib 里可能还有字符，流也可能被截断，`is_eof()` 却报到达末尾：
  截断的流读到中途悄悄结束。现在 `is_eof()` 往前解压一个字符来判断，解出的字符或遇到的错误留给
  下一次读取。
- `timeio::get` 接受的单趟、但能后退一步的迭代器（满足 `steppable_back`、不是双向迭代器），在含
  日期的解析上下文中也能编译。此前 `%EY` 的纪元分支要借可回滚的包装尝试各纪元格式，而这类迭代器
  没有对应的包装，上下文只要含日期就编译失败。
- macOS 上，以 header-only 方式包含 IOv2 的插件卸载之后，进程再 `fork` 时子进程不再崩溃。
  `copyable_mutex.h` 在模块载入时以 `pthread_atfork` 登记子进程回调；Apple 的 libpthread 不注销它，
  dyld 却在 `dlclose` 时真正卸载插件，此后每次 `fork` 的子进程都跳进已解除映射的地址（SIGSEGV），
  宿主自己不用 IOv2 也一样。现在这样的模块在 macOS 上载入后不可卸载，与共享库模式相同。Linux 上
  glibc 卸载模块时注销它的回调，但不等待正在进行的 `fork`，见上面 Linux 插件卸载一条。
- 共享库模式下，`libiov2` 不再随插件一起卸载，宿主此后 `fork` 不再因此崩溃。库自己也登记
  `pthread_atfork` 回调；只包含 `device/`、`cvt/` 等头文件的插件不会被钉住，`dlclose` 它时库的引用
  归零，也被卸载，留下上面两条所说的后果：macOS 上此后每次 `fork` 的子进程崩溃，glibc 上与卸载同时进行的 `fork`
  偶发崩溃。现在 `libiov2` 登记回调前先钉住自己。g++ 编出的 `libiov2.so` 本来就卸不掉，不受影响。
- macOS 上，包含 IOv2、被宿主以 `RTLD_LOCAL` 载入的插件，不再被 IOv2 改为全局。这样的插件载入时，
  IOv2 再 `dlopen` 它一次，使它不可卸载（共享库模式，以及上面所说的 header-only 模式）；这次 `dlopen`
  不带 `RTLD_LOCAL`，dyld 遇到这种调用会把原本隐藏的映像改为全局。于是 `dlsym(RTLD_DEFAULT, …)`
  能找到插件的符号，之后载入的映像合并弱定义（inline 变量、模板实例等）时也会用上插件里的那份：两个
  插件带着同一个库的不同版本时，一个会读到另一个的数据。宿主本来以全局方式载入的插件不受影响；Linux
  上 `RTLD_LOCAL` 的值是 0，也不受影响。
- macOS 上，不带编码后缀的 locale 名字（`en_US`、`zh_CN`、`de_DE` 等）与 `sr_RS.UTF-8@latin`，
  `clocale_wrapper::is_utf8()` 现在报 UTF-8。macOS 的 `nl_langinfo_l(CODESET, …)` 由名字推出，前者为
  空串，后者为 `"UTF-8@latin"`，而它们的数据都是 UTF-8。此前判为否，而 macOS 的 `wchar_t` 不算
  Unicode，没有经宽字符转换的退路，于是用这些名字时 `numeric_conf`、`monetary_conf`、`timeio_conf`、
  `collate_conf` 的 `char8_t` 版抛 `io_error`，`messages_conf<char>`、`messages_conf<wchar_t>` 抛出或
  得到空词典。现在 macOS 上要求名字不声明别的编码、且该 locale 实际按 UTF-8 解出样例字符，拿不准时
  仍判为否；Linux 照旧看 CODESET。
- 主程序与插件都用到同一个自定义的 `sing_temp` 单例、又以 `-fvisibility-inlines-hidden`（Xcode 的默认
  设置）编译时，插件里的 init 对象析构不再把主程序还在用的单例析构掉。此前单例指针全进程一份，init
  的计数与单例的存储却是内联函数里的静态量，在这个开关下每个模块一份：插件那边以为自己是最后一个
  init，析构单例并把指针置空，主程序随后崩溃。现在 `sing_temp` 的状态全是静态数据成员，同一个类型
  全进程一个单例，与不加这个开关时相同。
- Windows 上，CRT 报出的 locale 名字含非 ASCII 字符时（用户缺省为 nb-NO 时的
  `Norwegian Bokmål_Norway`，较新 Windows 上 quc 的 `Kʼicheʼ (Latin)_Guatemala`），`ctype_name()`
  与解析初始 locale 改报纯 ASCII 的 BCP-47 名字（`"nb-NO"`，UTF-8 时为 `"nb-NO.utf8"`）。CRT 按调用
  线程的代码页解读窄名字，此前报出的名字只在同一代码页的线程里认得：进程的 ANSI 代码页为 UTF-8 时
  （系统设置"Beta: 使用 Unicode UTF-8 提供全球语言支持"，或程序清单的 `activeCodePage`），初始
  locale 建不起来；以 1252 拼写的名字交给 `.utf8` 线程里的构造，CRT 视为无效参数而直接终止进程。
  `LC_CTYPE` 为 EBCDIC 代码页（037、500 等）的 locale 也报纯 ASCII 的名字（如
  `"English_United States.37"`），此前报出的是按 EBCDIC 编码的字节，交回即抛 `io_error`。
- Windows 上，传给 `clocale_wrapper` 的窄名字含调用线程的代码页不允许的字节序列时，构造抛
  `io_error`，不再由 CRT 当作无效参数而终止进程。名字一进来就照 CRT 的读法（调用线程的代码页，
  `"C"` 下逐字节）转成宽字符，此后只用宽名字，复合名字的逐个类别检查也一样。
- Windows 上，复合名字里某个类别的名字长达 131 个字符以上、而 CRT 单独设置这个类别时接受它（如
  `"English_United States.1252,"` 之后接任意长的修饰符），`clocale_wrapper` 照常构造，不再由 CRT 当作
  无效参数而终止进程。`LC_ALL` 等环境变量是这样的名字时，包含 IOv2 标准流的程序都会在解析初始 locale
  时退出。现在交给 CRT 的复合名字里，每个类别的名字都先去掉修饰符；去掉之后仍达到 131 个字符的（Windows
  自己的名字没有一段超过 38 个字符）抛 `io_error`。顺带，末尾一个类别的名字为空时（`…;LC_TIME=`）与其它
  位置一样取用户缺省，此前抛 `io_error`。
- macOS 上，`"C"` 与 `"POSIX"` 的 `ctype_name()`（以及宽字符标准流的 `code()`）不再随别处建另一个而
  改变，并发时也不再报出 `"COSIX"`、`"P"` 这样写坏的名字。Apple 的 libc 里两者共用一个 `LC_CTYPE`
  组件，每次 `newlocale` 另一个都改写组件里的名字，`querylocale` 报的就是它：持有的 `"C"` 在别处建过
  `"POSIX"` 之后报 `"POSIX"`；多线程混用两者时（库里每次浮点输出都建 `"C"`）读到写了一半的名字，交回
  `clocale_wrapper` 构造即抛异常。现在名字在构造时确定、由 wrapper 保存。macOS 上不再问
  `querylocale`，而是取 `newlocale` 自己用的名字：给的名字，`""` 则按 `LC_ALL`、`LC_CTYPE`、`LANG`
  查环境。glibc 与 Windows 上报的名字不变。`clocale_wrapper` 的布局随之改变，标准流对象在共享库里，
  按 2.0 以共享库模式编译的程序须重新编译（「变更」里已有同样的要求）。
- `copyable_mutex` 在比 IOv2 更早登记的 `pthread_atfork` 子进程回调里加锁时，不再因 fork 时别的
  线程持有这把锁而永久阻塞。这样的回调先于 IOv2 的执行，此前那时子进程还没被认出来，锁不会重建；
  header-only 模式下只靠链接顺序就会这样（不含 IOv2 头文件的源文件排在前面、在静态初始化里登记
  回调），回调里往 IOv2 的流写日志即可触发。多线程的子进程再 fork、而它的别的线程正在重建一把锁
  时，孙进程里这样的回调也会卡住，同样修好。现在 IOv2 另登记 prepare 与 parent 回调，子进程里
  第一次加锁即认出自己：Linux 上靠内核在子进程里清零的一页标记（`MADV_WIPEONFORK`，Linux 4.14
  起），别处按进程号。fork 进另一个 PID 命名空间时子进程号可能与父进程相同（如 1 号进程 `unshare`
  后 fork），只有标记页认得出；Linux 4.14 以前的内核上这种情形不受保护。每次加锁多一次读，第一次
  fork 时多映射一页内存；共享库模式下 fork 记录的布局随之改变（「变更」里已要求重新编译）。
- Windows 上，内存不足时构造 `clocale_wrapper`、`clocale_user` 或解析初始 locale 抛 `std::bad_alloc`，
  不再访问冲突。CRT 查询线程 locale 的名字也要分配内存，失败时返回空指针，此前有两处直接把它当作
  名字使用，另有一处把它当作名字不认得，解析初始 locale 时该类别悄悄成了 `"C"`；解析初始 locale 时
  CRT 只设上用户缺省的部分类别，此前可能把调用线程原来的 locale 当作用户缺省。读环境变量也一样：
  `wmain` 程序第一次以窄字符读环境时 CRT 才建窄字符的环境表，建表失败此前让已设置的变量读成未设置，
  初始 locale 悄悄取错，现在抛 `std::bad_alloc`。
- Windows 上，`clocale_wrapper` 只接受 CRT 为五个类别都设上的简单名字，否则抛 `io_error`。CRT 只要
  有一个类别接受就报成功，不接受的类别沿用调用线程原来的 locale：当前的 Windows 上 LC_CTYPE 不接受
  10001、50220、52936 等 14 个代码页而其余类别接受，`".10001"`、`"English_United States.50220"`
  此前得到 `LC_CTYPE` 为调用线程原 locale 的混合 locale（`ctype_name()` 报 `"C"`）。`clocale_user`
  的切换只成功一部分时也抛 `io_error`，以复合名字构造的 wrapper 也一样（此前只查简单名字）。CRT 内部
  分配失败也会这样只设上一部分，见下面 errno 的一条。CRT 按名字新建 locale 对象时也会这样，缺了类别
  照样返回，名字却全对，ctype 等 facet 便按 `"C"` 建表；现在构造与复制都直接取线程切换后、核对过的
  locale。调用线程原在 per-thread 模式时，构造、复制、解析初始 locale 与切换失败之后的恢复若只完成
  一部分，抛 `std::bad_alloc`，此前照常返回而线程停在混合 locale 上。
- 从流中提取时，解析读过了头碰到输入末尾、又把多读的字符放回去，流不再置 eofbit。此前流里还有字符，
  接下来的提取却被拒掉：`"EST5" >> get_time(&tm, "%Z")` 试过 `EST5EDT` 后取 `EST`、放回 `'5'`，
  接着 `>> n` 失败。同样的还有 `%z` 读 `"+08:"`（放回 `':'`），以及多字符的千位分隔符或小数点在输入
  末尾只对上一部分。现在 `ichannel_iterator::putbackc` 放回字符时撤销"已观察到输入结束"的报告，与流的
  `putback()`、C 的 `ungetc` 一样。放回的字符被格式里的字面量读走而格式就此结束时，也不再置 eofbit：
  `"EST5"` 配格式 `"%Z5"` 此前置 eofbit，现在不置，与 `putback()` 之后用 `get()` 取走最后一个字符相同。
- macOS 上，`clocale_wrapper` 接受只含 `LC_CTYPE` 类别的 locale 名，如 `"UTF-8"`：只设 `LC_CTYPE`，
  其余类别为 `"C"`，与 `LC_CTYPE=UTF-8` 时以 `""` 构造所得相同。此前以 `newlocale(LC_ALL_MASK, …)`
  构造，拒绝这样的名字，于是 `LC_CTYPE=UTF-8` 而 `LANG` 未设时（macOS 的终端与 ssh 会话常见）初始
  `LC_CTYPE` 退回 `"C"`，宽字符标准流以 ASCII 起步，输出非 ASCII 字符即置 `cvtfailbit`；`code()`
  报出的 `"UTF-8"` 也不能交回 `switch_code()`，与其文档不符。glibc 上没有这样的 locale，不受影响。
  缺某些类别的 locale 同样只设 `LC_CTYPE`（macOS 自带的 `la_LN.*`、`sr_RS.ISO8859-2`，以及缺了或读不了
  某个类别文件的自装 locale）；只有缺文件（`ENOENT`）时这样做，内存或文件描述符不足等别的原因使
  `newlocale` 失败时照样抛 `io_error`，不会把完整的 locale 悄悄降成只有 `LC_CTYPE`。
- macOS 上，`PATH_LOCALE` 长达 980 字节或更多时，`clocale_wrapper("C")` 与 `("POSIX")` 照常构造，此前
  抛 `io_error`，以 facet 读写数值也随之失败。Apple 的 `newlocale` 对任何非空的名字都先找 locale 目录，
  路径过长即失败；现在这两个名字以空指针交给它，不找目录。
- Windows 上，使用者先包含 `<windows.h>`、没有定义 `NOMINMAX` 时，再包含 IOv2 的头文件不再编译失败。
  `<windows.h>` 把 `min`、`max` 定义成函数式宏，头文件里 `std::min(…)`、`std::numeric_limits<T>::max()`
  这样的写法会被它展开；现在都写成 `(std::min)(…)`、`(std::numeric_limits<T>::max)()`。CI 加了一项
  检查：在 `<windows.h>` 之后编译全部公开头文件。
- `stamp_input_iterator` 包装双向迭代器时，`iterator_concept` 按被包装者满足的 C++20 概念给出（双向或
  随机访问），值、差值、引用类型取 `std::iter_*_t`；C++17 的 `iterator_category` 仍取被包装者的。此前
  只看这个类别，包装按值返回的视图迭代器（如 `std::views::transform` 的，类别为 input）得到的不是双向
  迭代器：`timeio::get` 把它当作单趟的 stamp，`%EY` 一律失败；数值 facet 读了标点的开头几个字符后发现
  不是它，也无法退回。包装只有四个关系运算符、没有 `<=>` 的随机访问迭代器时，改为转发这四个运算符，
  不再提供 `<=>`：此前 `<=>` 按被包装者缺失的那个推导，比较两个这样的 stamp 即编译失败，`timeio::get`
  也编不过。
- Windows 上，CRT 内部分配失败一律抛 `std::bad_alloc`。UCRT 每次分配失败都把 errno 设成 `ENOMEM`，
  而 `setlocale` 在这时可能返回空指针、只设上部分类别，也可能名字全对而某个类别的数据是空的，单看
  结果分不出来；后端此前各处凭结果猜，有几处猜错。现在每次 `setlocale` 都看 errno：
  - `clocale_wrapper` 构造、拷贝与 `clocale_user` 遇分配失败时，此前有时抛 `io_error`；拷贝有时得到
    一个在别的线程里再也拷贝不了的 wrapper。现在抛 `std::bad_alloc`。
  - 解析初始 locale（没有设置 `LC_ALL`、`LC_*`、`LANG` 时取用户缺省 locale）此前可能悄悄得到 `"C"`，
    现在抛 `std::bad_alloc`。
  - 已在 per-thread 模式的调用线程，构造、拷贝、解析初始 locale 之后恢复时，此前可能悄悄换成 locale
    的 BCP-47 写法（`Japanese_Japan.932` 变成 `ja`），现在恢复不了原名即抛 `std::bad_alloc`。
  - 一次分配失败不再让该线程此后的 `clocale_user` 一直抛 `io_error`：此前"恢复不了"的答案连同分配
    失败造成的一并记住，直到被别的答案挤掉。

  分配失败发生在 Windows NLS 函数内部（不经 UCRT 的堆）时 errno 不变，仍查不出来。
- `copyable_mutex<TMutex>` 的默认、拷贝与移动构造只在 `TMutex` 的默认构造不抛出时才是 `noexcept`。此前一律
  声明为 `noexcept`，`TMutex()` 抛出（如 `boost::mutex` 资源不足）即终止进程；现在异常传到调用方。libc++ 的
  `std::recursive_mutex` 默认构造没有声明 `noexcept`，因此 macOS 上 `copyable_mutex<std::recursive_mutex>`
  的这三个构造不再是 `noexcept`；流类型的移动、拷贝不受影响。
- `copyable_mutex<TMutex>` 构造时对 `TMutex` 值初始化。默认构造平凡的 `TMutex`（如只有一个整数成员的
  自旋锁）此前读到的是内存里原有的内容，可能一开始就像是锁着的。标准库的互斥量不受影响。

### [2.0.0] - 2026-11-29

本版的主线是跨平台：各层除 Linux 外都可在 Windows（MSVC `cl` 与 clang-cl）与 macOS（Apple clang）
上构建、运行，CI 在三个平台上都跑全部测试，共享库模式也在三个平台上可用。各平台在个别功能与行为上
的差异，写在下面相应的条目和接口文档里。“变更”与“移除”中的条目大多与 1.x 不兼容，升级时请逐条对照。

#### 新增

- **设备层可在 Windows 与 macOS 上构建、运行**：Windows 上为 MSVC `cl` 与 clang-cl（x64、x86），
  macOS 上为 Apple clang。
- **common 层可在 macOS 与 Windows 上构建、运行**：`clocale_wrapper::name()` 在 macOS 上经
  `querylocale` 取名字，与 glibc 有两处不同：`"POSIX"` 仍报 `"POSIX"`，不规范化成 `"C"`；
  `LC_CTYPE=UTF-8` 时以 `""` 构造得到的 `"UTF-8"` 只有 `LC_CTYPE` 类别，不能再用来构造
  `clocale_wrapper`。Windows 上包装 UCRT 的 `_locale_t`，名字是 CRT 的写法（如
  `"English_United States.1252"`），`"POSIX"` 不是合法名字；少数 locale CRT 报回的名字它自己
  读不回（`"quc"` 报作 `"K'iche'_Guatemala.1252"`），这时保留构造时给的名字。`clocale_user` 让
  本线程进入 per-thread locale 模式后 `setlocale`，只影响本线程，析构时连同模式一起恢复。
- `IOV2_NO_UNIQUE_ADDRESS`：`[[no_unique_address]]` 的可移植写法。MSVC ABI 忽略标准写法、
  只认 `[[msvc::no_unique_address]]`。
- `std_input_device::stdio_mode()`：切换 stdin 的读法。缺省的 fd 模式照旧直接读 fd 0；
  stdio 模式在 `stdin` 的 `FILE` 锁内 `fread`，与 C stdio 共用缓冲，EOF 以 `FILE` 的粘性
  标志为准。
- `std_input_device::dunget()`：把字节退回给 C stdio，要么全部退回、返回 `true`，要么
  一个也不退、返回 `false`。只有 stdio 模式可能成功：POSIX 上经 `ungetc` 逐字节退回，
  Windows 上总是拒绝（UCRT 的 `ungetc` 空间不够时可能改写未读的字节而照样报告成功）。
  字节可以用指针加长度给出，也可以用一对双向迭代器给出。
- `runtime_cvt::target<T>()`：类型与管线最外层精确一致时返回指向该转换器的指针，否则返回
  空指针，类似 `std::function::target`；`T` 的设备类型或内部字符类型不对时编译报错。
  `ichannel` 等通道经 `cvt_target<T>()` 转发。
- 输入通道的 `hand_back(f)`：把读缓冲里偷看、压回而未消费的字符按流中顺序交给 `f`，
  不拷贝；`f` 返回 `true` 时清空读缓冲，返回 `false` 或抛出异常时读缓冲不变。
- `ios_base` 与 `ios_state` 的构造函数可以接受一把外部的对象锁（缺省为空，用流自带的锁），
  供共用底层资源的几个流共用一把 `io_mutex()`。拷贝或移动出的流用自己的锁，赋值不改变
  双方各自用的锁。
- `is_specialization_of<T, TTemplate>` 与对应的概念 `specialization_of<T, TTemplate>`：判断 `T`
  是否为类模板 `TTemplate` 的特化。`TTemplate` 的参数可以带约束，但只能是类型参数；不去除
  cv 与引用，也不认派生类。
- 概念 `unordered_key<T>`：`T` 可判等且可用 `std::hash<T>` 求哈希，即能作为无序容器在默认
  哈希器与判等器下的键。不要求可拷贝。
- CMake 包：安装后可 `find_package(IOv2)`，两种模式下都链接目标 `IOv2::iov2`；它带上
  include 路径、C++23 与所需的宏，共享模式下还带上 `libiov2`。变量 `IOv2_SHARED` 报告找到的
  是哪种安装。
- `newline_cvt` 与工厂 `newline_cvt_creator`（`<IOv2/cvt/newline_cvt.h>`）：换行转换器，用来
  得到 Windows 文本模式的行为，与平台无关（#505）。读时 `\r\n` 换成 `\n`，单独的 `\r` 与
  末尾的 `\r` 原样保留；写时 `\n` 换成 `\r\n`。位置按上层字符计数，`\r\n` 算一个字符；只支持
  读状态下的 `seek(0)` 与 `rseek(0)`（后者读到末尾并计数，因此叠在变长编码的 `code_cvt`
  之上时追加模式仍可用）；写入只能发生在流的末尾。宽字符流应把它叠在 `code_cvt` 之上，
  按字符转换。
- Windows 上可用 `code_cvt_creator<char8_t, wchar_t>`：UTF-8 与 16 位 `wchar_t`（UTF-16）
  互转，BMP 以外的字符读写为代理对。代理对被调用边界切开时转换器暂存半个：只读一个单元时
  先交出高位代理，写时以高位代理结尾的 `put` 等下一次 `put` 的低位代理；关闭流时高位代理
  仍未配对则报错。UTF-8 的判法与 `char32_t` 版本相同；孤立的代理无法编码。macOS 上仍不提供。
- `wchar_t_is_utf16`：本平台的 `wchar_t` 是否为 UTF-16 编码单元（Windows 上为真）。
- **`ctype` facet 可在 Windows 与 macOS 上构建、运行**。Windows 上与 glibc 有两处不同：
  宽字符分类与 locale 无关，按 Unicode 属性进行（UCRT、MSVC STL 与 libc++ 都如此，根源是
  `GetStringTypeW` 不接受 locale），因此 `"C"` 下 `L'ä'` 也是字母；`wchar_t` 是 UTF-16，单独的
  代理不属于任何类别、大小写不变。宽字符大小写映射经 `LCMapStringEx` 按 Unicode 进行并采用
  语言学规则，与 glibc 一致（`µ` → `Μ`，土耳其语 `i` → `İ`）；不用 UCRT 的 `_towupper_l`，
  它在代码页 locale 下把小于 256 的字符映射错（如 1252 下 `ÿ` → U+009F）。`"C"` 下只映射 ASCII。
- **`collate` facet 可在 Windows 与 macOS 上构建、运行**，`collate<char32_t>` 仍只在 `wchar_t`
  为 UTF-32 的平台（glibc）上提供。各平台都不再切换线程 locale，改用接受 locale 参数的函数。
  Windows 上直接调用 `CompareStringEx` 与 `LCMapStringEx`，比较与排序键用同一套规则：不用
  UCRT 的 `_strcoll_l`/`_strxfrm_l`，二者对标点的处理不一致（de-DE 下 `"co-op"` 比 `"coat"`
  小，排序键却比它大）。标点在第一层被忽略，与 glibc 相同。窄字符串按 `LC_COLLATE` 的代码页
  解读，`"C"` 下按代码单元比较，宽字符的 BMP 以外字符因此排在 U+E000–U+FFFF 之前。Windows 与
  macOS 上，窄字符串含 locale 编码下的非法字节序列时 `compare`、`transform` 抛 `io_error`；
  glibc 不报告这种情况。`collate<char8_t>` 判断 locale 是否为 UTF-8 时改看编码名（Windows 上
  看 `LC_COLLATE` 的代码页），不再用 `mbrtoc32` 探测：UCRT 的 `mbrtoc32` 不论 locale 一律按
  UTF-8 解码，macOS 则没有这个函数。
- **`numeric` facet 可在 Windows 与 macOS 上构建、运行**，`numeric<char32_t>` 仍只在 `wchar_t`
  为 UTF-32 的平台（glibc）上提供。布尔名称各平台来源不同：glibc 照旧取 `YESSTR`/`NOSTR`；
  macOS 的 `YESSTR`/`NOSTR` 是冒号分隔的回答列表（如 de_DE 的 `"ja:j:JA:J:yes:y:YES:Y"`），
  取其首项，缺数据的 locale 得到的是 C locale 的 `"yes"`/`"no"`；Windows 没有这项数据，一律为
  `"true"`/`"false"`。Windows 上宽字符的小数点与千位分隔符取自 UCRT 的 `_W_decimal_point`、
  `_W_thousands_sep`，不受代码页影响（`French_France.1252` 的窄千位分隔符是近似的 `0xA0`，宽的
  是 U+202F）。`numeric<char8_t>` 不再经 `numeric_conf<char32_t>`：UTF-8 locale 直接用窄字符
  配置的字节，其他 locale 经 `wchar_t` 转换；macOS 的 `wchar_t` 在非 UTF-8 locale 下不是
  Unicode，故在 macOS 上以非 UTF-8 locale 构造会抛 `io_error`。
- **`monetary` facet 可在 Windows 与 macOS 上构建、运行**，`monetary<char32_t>` 仍只在 glibc 上
  提供。各平台的数据来源与差异：
  - Windows 的 UCRT `lconv` 没有国际格式的标志，以国内格式的标志顶替（与 libc++ 相同），国际
    小数位数仍取 `int_frac_digits`：en-US 的国际格式为 `USD1,234.56`，负数为 `(USD1,234.56)`。
    标志取 UCRT 由 NLS 换算的值，这一换算有损：NLS 的负数格式 `$ -1.1`、`1.1- $` 被当成
    `sep_by_space` 1 而非 2，nl-NL 的负数因此写作 `€- 1.234,56`。宽字符的货币符号、正负号与
    分隔符取自 UCRT 的 `_W_` 字段，不受代码页影响。
  - macOS 的国际格式标志与国内格式相同，en_US 的国际格式因此为 `USD1,234.56`（glibc 为
    `USD 1,234.56`）。
  - `monetary<char8_t>` 不再经 `monetary_conf<char32_t>`（只在 glibc 上有）：UTF-8 locale 直接
    用窄字符配置的字节，其他 locale 经 `wchar_t` 转换；在 macOS 上以非 UTF-8 locale 构造会抛
    `io_error`，与 `numeric<char8_t>` 相同。
- `clocale_wrapper::is_utf8()`：该 locale 的窄字符编码（`LC_CTYPE`）是否为 UTF-8。POSIX 上看
  `nl_langinfo_l(CODESET, …)`，Windows 上看代码页是否为 65001。
- **messages 可在 Windows 与 macOS 上使用**，各字符类型的情况：
  - `char8_t`、`char32_t`：三个平台都可用，与 locale 无关。
  - `wchar_t`：Linux 上是 UTF-32；Windows 上是 UTF-16，BMP 以外的字符成为代理对；macOS 的
    `wchar_t` 只在 UTF-8 locale 下才是 Unicode 码位，因此 `messages_conf<wchar_t>` 在 macOS 上与
    `messages_conf<char>` 一样带 locale 名，只支持 UTF-8 locale，其他 locale 抛 `io_error`。
  - `char`：UTF-8 locale 下直接使用 `.mo` 的字节；其他 locale 经 Unicode 的 `wchar_t` 转换
    （Linux、Windows，如 Windows 的代码页 936）。macOS 上只支持 UTF-8 locale，其他抛 `io_error`。
  - `locale::involve_msg` 用于 macOS 的 `wchar_t` 时走带 `cvt` 的重载。使用缺省参数的代码在三个
    平台上写法相同；按位置给出 `throw_if_fail` 的写法用于 `wchar_t` 时在 macOS 上编译报错。
  - 读 `.mo` 改用 64 位文件定位，在 `long` 为 32 位的 Windows 上也能定位到任意偏移。
  - `messages::translate` 新增 `const CharT*` 重载，按值返回：字面量要经用户定义转换才能
    绑定到原有的三个 `basic_string` 重载，MSVC 判它们有歧义（gcc、clang 选 rvalue 重载）。
    `translate(nullptr)` 仍编译报错。
- **messages 在 Windows 与 macOS 上按系统语言偏好选翻译**：`lang` 留空，且 `LC_ALL`、
  `LC_MESSAGES`、`LANG` 都没设置时，在环境变量之后再按系统的用户语言偏好逐个查找——Windows
  的界面语言列表（`GetUserPreferredUILanguages`）、macOS 的首选语言
  （`CFLocaleCopyPreferredLanguages`）。系统给出的名字展开成两个候选：`zh-CN`、`zh-Hans-CN` 都得到
  `zh_CN`、`zh`。三者设了任何一个就不看系统：显式设定的语言即便没有翻译也不改用别的语言，
  与 gettext 相同。Linux 上没有环境变量以外的来源，行为不变。
  - macOS 上因此要链接 `-framework CoreFoundation`：CMake 目标 `IOv2::iov2` 与 pkg-config 文件
    已带上；只拷头文件、不经 CMake 或 pkg-config 使用时要自己加。
- `IOV2_HAS_CHRONO_TZDB`（`<IOv2/common/defs.h>`）：标准库的 `<chrono>` 有没有时区数据库，恒为
  `0` 或 `1`。按标准库判断：libc++ 要求编入了时区数据库且打开实验库（`-fexperimental-library`），
  Apple 的 libc++（Xcode 26）没有；libstdc++ 与 MSVC STL 看 `__cpp_lib_chrono`。可在包含 IOv2
  之前定义为 `0`，强制当作没有。
- **`timeio` facet 可在 Windows 与 macOS 上构建、运行**，`timeio<char32_t>` 仍只在 glibc 上提供。
  `timeio<char8_t>` 不再经 `timeio_conf<char32_t>`（只在 glibc 上有）：C 与 UTF-8 locale 直接用
  窄字符配置的字节，其他 locale 经 `wchar_t` 转换；在 macOS 上以非 UTF-8 locale 构造会抛
  `io_error`，与 `numeric<char8_t>` 相同。Windows 上：
  - 数据取自 NLS（`GetLocaleInfoEx`，按 `LC_TIME` 的 locale 名），与 UCRT 同源。宽字符配置直接用
    NLS 的 UTF-16 字符串，窄字符串按 `LC_TIME` 的代码页转换，与 UCRT 的窄字符数据相同。
  - `%x`、`%X`、`%c` 取 NLS 的短日期格式与时间格式（`%c` 为两者以空格相连），NLS 的图片格式翻成
    说明符。不补零的记号也写成补零：en-US 的 `%x` 写作 `03/05/2026`（UCRT 为 `3/5/2026`），读入时
    两种写法都认。含纪元（`gg`）或其它无法翻译记号的格式整串退回 C locale 的。
  - `%r` 只在时间格式本身是 12 小时制时取它，否则为 `"%I:%M:%S %p"`；UCRT 的 `%r` 照搬时间格式，
    de-DE 因此是 24 小时制。
  - 月份名用主格，与 UCRT 的 `%B` 相同；glibc 与 macOS 是属格。俄语的 `"%d %B %Y"` 在 Windows 上
    因此写作 `"5 Март 2026"`。
  - 只用公历：缺省日历不是公历的 locale（th-TH 的佛历、fa-IR 的波斯历等）也按公历输出，与 UCRT 的
    `%x` 不同。没有纪元与替代数字，`%E`、`%O` 修饰的说明符退回未修饰的含义。
  - `%Z` 认得的缩写来自 MSVC STL 的时区数据库，由 ICU 按其缺省 locale 给出：en-US 下柏林是
    `GMT+1`，de-DE 下是 `MEZ`。同一进程里写出的能读回，界面语言不同的机器之间未必；不是 ASCII 的
    缩写不收。运行时拿不到时区数据库（如系统没有 `icu.dll`）时，`%Z` 与没有数据库时一样只认得
    `UNKNOWN` 与 `UTC`，`sys_time` 写出的 `UTC` 照样能读回。
  - UCRT 的 `std::tm` 没有 `tm_gmtoff` 与 `tm_zone`，`%z`、`%Z` 按"变更"中 `timeio` 一条的说明
    退化为字面量。

  macOS 上：
  - 没有时区数据库，`IOV2_HAS_CHRONO_TZDB` 为 `0`，`%Z` 等按"变更"中 `timeio` 一条的说明处理。
  - locale 不带纪元与替代数字（`ERA`、`ALT_DIGITS` 与三个纪元格式都是空串）：`%E`、`%O` 修饰的
    说明符按 POSIX 退回未修饰的含义，纪元格式由普通格式顶替。
  - locale 格式串里的补位标志照旧丢弃，macOS 的格式串用得更多：ja_JP 的 `%c` 为
    `%a %_m/%e %T %Y`，IOv2 按 `%a %m/%e %T %Y` 写，月份补零。
- **`locale` 可在 Windows 与 macOS 上构建、运行**，`locale<char32_t>` 只在 glibc 上提供：别处没有
  `char32_t` 的 facet 配置，构造它是编译期错误，错误信息会说明这一点。初始 locale（`locale` 的缺省
  构造、`initial_locale_name`）仍依次看 `LC_ALL`、`LC_<类别>`、`LANG`；三者都未设置时取本地环境的
  缺省 locale，即没有这些变量时 `setlocale(类别, "")` 的结果：glibc 与 macOS 上照旧是 `"C"`，Windows
  上是用户缺省 locale 加系统的 ANSI 代码页（如 `"Chinese (Simplified)_China.936"`），与 MSVC STL 的
  `std::locale("")` 相同。UCRT 本身不读这些环境变量，IOv2 先看它们，与 messages 选语言的顺序一致。
  变量所指的名字无法实例化时仍回退为 `"C"`。
- **io 层可在 Windows 与 macOS 上构建、运行**：流、通道、操纵符、各插入/提取运算符，以及 `cout`、
  `cin` 等八个标准流对象。char32_t 的流只在 glibc 上提供（没有 char32_t 的 facet 配置，见上面
  `locale` 一条）。与 glibc 的差异来自各平台的 C 库：`hexfloat` 的位数由 C 库的 `%a` 决定，UCRT
  总写满 13 位（`40.0` 写作 `0x1.4000000000000p+5`，glibc 为 `0x1.4p+5`）；负的 NaN 是否写出负号
  也随 C 库（Apple libc 写作 `nan`）；`istream_type`、`ostream_type` 在 clang-cl 上不能拒绝带两个
  `ios_base` 子对象的类型（MSVC 兼容模式把到二义基类的转换当作合法），这样的类型要到使用处才
  报错；macOS 上宽字符流在 UTF-8 以外的编码下读写的 `wchar_t` 是字符在该编码里的码，不是
  Unicode 码位。Windows 上的标准流：
  - 沿用 CRT 对 fd 0/1/2 的翻译模式，本库不调 `_setmode`：缺省的文本模式下读时 `\r\n` 变成
    `\n`、0x1A 当作文件结束，写时 `\n` 变成 `\r\n`，与 C stdio、MSVC STL 一致。
  - 宽字符流按初始 `LC_CTYPE` 编码（没有设置 locale 环境变量时是系统的 ANSI 代码页），
    控制台按自己的代码页（缺省为 OEM 代码页）显示；两者不同时非 ASCII 字符在控制台上显示错，
    重定向时不受影响。见 `objects.h`。
  - 同步模式下偷看、压回的字符无法交还给 C stdio（UCRT 的 stdin 不接受退回），留在流自己的缓冲
    里：C stdio 看不到，流接着读得到，不丢字节。
  - `switch_code("")` 取用户缺省 locale，不看环境变量。
- **共享库模式可在 Windows 与 macOS 上使用**：Windows 上装出 `iov2.dll` 与导入库 `iov2.lib`，
  经 CMake 包消费；macOS 上装出 `libiov2.dylib`（安装名 `@rpath/libiov2.1.dylib`，消费方要带
  rpath），经 pkg-config 或 CMake 包消费。Windows 上：
  - 所有模块都须用动态 CRT（`/MD`，Debug 用 `/MDd`），且与库的配置一致。以 `/MT` 在共享模式下
    包含头文件编译报错；配置与导入库不一致时链接报错（钉住函数按 CRT 命名为
    `pin_module_of_md` / `pin_module_of_mdd`）。
  - Debug 版库名带后缀 `d`（`iov2d.dll`、`iov2d.lib`），可与 Release 版装进同一前缀，CMake 包按
    消费方的配置挑选。
  - 消费者模块经 `GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN)` 钉住，`FreeLibrary` 不会
    卸载它，与 ELF / Mach-O 上的 `dlclose` 一样。

  Windows 以外，库改用 `-fvisibility-ms-compat` 编译（此前为 `-fvisibility=hidden`）：函数与变量
  仍隐藏，类型不再隐藏。libc++ 对隐藏的类型只按地址比较 `type_info`，库与消费者之间的 facet 查找
  与 `dynamic_cast` 在 macOS 上因此全部失败。想隐藏符号的消费者模块也应改用它，macOS 上必需。

#### 变更

- messages 的目录名改用 `std::filesystem::path`：`base_ft<messages>::bind_text_domain` 收
  `path`，`get_dirname` 返回 `path`，`messages_conf` 各构造函数的 `dirname` 参数也是 `path`。
  字面量与 `std::string` 仍可直接传入；接 `get_dirname` 返回值的代码要改类型。`.mo` 文件改经
  `file_device` 的打开函数读，Windows 上非 ASCII 路径因此可用。
- messages 的缺省目录按平台定：glibc 系统上仍是 `/usr/share/locale`，macOS 与 Windows 没有
  缺省，未绑定目录的文本域没有翻译。绑定空路径同样表示没有翻译；此前空目录名会拼成相对
  路径，在当前工作目录下查找。
- `messages_conf` 各构造函数与 `locale::involve_msg` 的 `throw_if_fail` 只接受 `bool`。此前把
  目录写成字符串字面量时，如 `messages_conf<char8_t>("app", "zh_CN", "/opt/app/locale")`，
  字面量被转成 `true`、目录被丢掉，现在它选中带 `dirname` 的重载；`involve_msg` 那里误写的
  字符串（如照 `char` 版本写的编码名）现在编译报错。传 `int` 等其他类型的写法不再编译。
- `messages<char>` 在 UTF-8 locale 下直接使用 `.mo` 的字节，不再经 `wchar_t` 转换，也不再
  校验：含非法 UTF-8 的目录此前在 `char` 下整本加载失败，现在照常加载，与 `messages<char8_t>`
  相同。
- 与 C stdio 同步的标准输入流（`cin`、`wcin` 的缺省模式）改经 `stdin` 的 `FILE` 读，与 C
  stdio 共用缓冲：`getchar()`、`scanf()` 等预读进 `FILE` 的字节本流接着读得到。此前设备直接
  读 fd 0，终端上一次 `getchar()` 读走的整行本流看不到。随之而来的两处行为变化：到达 EOF
  后 `FILE` 的 EOF 标志是粘性的，`clear()` 之后仍读不到后来的输入，`reset()` 现在为此调用
  `clearerr(stdin)`；同步时本流读剩的字节留在 `FILE` 缓冲里，而不是 fd 上。不同步模式不变。
- 同步的 `wcin` 回退尚未解码的字节时（如输入末尾只剩半个多字节字符），把它们经
  `dunget()` 还给 C stdio，`getchar()` 等随后读得到；此前它们留在本流的缓冲里，C stdio 看不到。
  随之 `reset()` 不再能丢掉末尾的半个字符：它已归 C stdio，须由 C stdio 读走。设备拒绝退回时
  （不同步，或 Windows）行为不变。
- `stdin_root_cvt` 不再是模板，也不再派生自 `root_cvt`：它是不存状态的句柄，构造时不带
  参数，设备、缓冲与同步标志都在唯一的共享对象里，有自己的 `cvt_reader` 特化。写作
  `stdin_root_cvt<std_input_device>{dev, synced}` 的代码改为 `stdin_root_cvt{}`，同步与否经
  `adjust(stdin_sync{...})` 设置。
- `cin` 与 `wcin` 共用一把对象锁：二者读同一个 fd 0，一个流的操作会等另一个流正在进行的
  操作结束，两个线程分别使用它们不再交错。锁是递归的，同一线程在一次操作里再用另一个流
  不会自锁；但线程 A 在 `cin` 的一次提取里写 `wcout`、同时线程 B 在 `wcout` 的一次插入里
  读 `wcin`，会互相等待而死锁。
- `cin` 与 `wcin` 共用输入缓冲与同步状态：不同步时一个流预读的字节另一个流接着读得到，
  此前同一段输入分到哪个流不确定；切换其中一个的 `sync_with_stdio()` 就切换了二者，
  `synced_with_stdio()` 总是一致。随之，`reset()` 与 `wcin` 转换器的自动恢复丢掉的已预读
  字节对二者都丢掉。
- `cin` 与 `wcin` 每次读操作结束时把偷看、压回的字符退回下层：`cin >> n` 探到的分隔符、
  `peek()`、`putback()` 的字符，`getchar()` 等与另一个流接着读得到；此前它们留在本流自己的读
  缓冲里，别人看不到。`wcin` 的字符重新编码成字节退回，同一字符有多种字节表示的编码可能换成
  另一种表示；之后 `switch_code()` 切换了编码，这些字节按新编码解码。随之 `reset()` 在同步时
  不再能丢掉偷看的字符，它已归 C stdio。`FILE` 不收时（不同步，Windows，或字节缓冲里还有
  字节）字节进共用的字节缓冲，C stdio 看不到。退回是尽力而为的，失败不报告，字符留在读缓冲
  里，本流照样先读到。
- `stdin_api`、`stdout_api` 删除以转换器创建器构造的构造函数：转换器管线由它们按字符类型
  自己决定，`char` 流没有转换层，`wchar_t` 流用 `code_cvt_stdio`。
- `file_device` 的构造函数与 `try_open` 改为接受 `std::filesystem::path`，路径编码由传入的
  类型决定：`char` 字符串按平台的原生窄编码（Windows 上为 ANSI 代码页，与 `fopen` 一致），
  `char8_t` 字符串按 UTF-8，`wchar_t` 字符串在 Windows 上即 UTF-16。传入 `std::string` 与
  字符串字面量的代码不受影响；只能隐式转换为 `std::string` 的自定义类型不再能直接传入。
- `file_device` 在所有平台上都以二进制打开文件，Windows 上也不做 `\r\n` 与 `\n` 的转换。
  需要 Windows 文本模式的换行时，叠一层 `newline_cvt`（见上文“新增”）。
- 转换器的 `get_main()`、`put_main()` 不再接收 `cvt_reader`、`cvt_writer` 参数：签名变为
  `get_main(internal_type*, size_t)`、`put_main(const internal_type*, size_t)`，函数里需要时经
  `kernel_reader()`、`kernel_writer()` 取得。自定义转换器要相应修改。
- `abs_cvt` 删除受保护的 `kernel_put()`，改由 `kernel_writer()` 取得写下层的 `cvt_writer`。
  自定义转换器在 `put_main()` 之外写下层时（`bos_impl()`、`flush_impl()`、关闭流时）用
  `reset(n)`、`put_buf(n)` 写入，再自己 `commit()`；`put_main()` 不需要 `commit()`。
  `kernel_reader()` 与 `kernel_writer()` 在方向不对时抛 `cvt_error`。`cvt_writer` 不再保存
  状态，构造时多一个暂存长度的引用；`reset()` 只保证缓冲至少这么大，不再丢弃暂存的数据；
  `commit()` 无论成败都清空暂存。根转换器的 `cvt_writer` 单次 `put_buf()` 的上限改为根缓冲的
  大小，不再是 `reset()` 给的值。
- `abs_cvt` 删除受保护的 `kernel_get()`，改由 `kernel_reader()` 取得读下层的 `cvt_reader`：
  前者跳过取数区里没消费的字节，只有 `assert` 把关。自定义转换器在 `get_main()` 之外读下层
  时改用 `kernel_reader().get_buf<true>(n)`，先以 `reset(n)` 保证缓冲够大。随之 `zlib_cvt`、
  `chacha20_cvt` 读流头时遇到短读的设备会读到够为止，流头不完整时抛 `cvt_error`。`mem_device`
  上的 `cvt_reader::get_buf<true>` 读不满时也改抛 `cvt_error`，与其他 reader 一致，此前是
  `device_error`。
- `abs_cvt` 在 BOS 阶段（`bos()` 之后、`main_cont_beg()` 之前）不再换向：显式调用
  `switch_to_get()` / `switch_to_put()`，或与 `bos()` 所定方向相反的 `get()` / `put()`，
  都抛出 `cvt_error`，且不污染转换器。此前反向的 `put()` 会把原始字节交给下层，由下层
  `root_cvt` 自行换向写到流首，两层的方向也随之不一致。`main_cont_beg()` 之后的换向不变；
  `root_cvt` 本身不读写流头，不受此限。
- `lru_cache` 的约束改为 `unordered_key TK`、`std::copy_constructible TK` 与
  `std::copy_constructible TV`，`prefix_tree` 的约束改为 `unordered_key CharT` 与
  `std::equality_comparable TValue`（原为类内 `static_assert`）。哈希要求比原来严格：
  `std::hash<T>` 须能以 `const T&` 调用并得到可转换为 `std::size_t` 的结果，而不只是可构造。
- `copyable_atomic` 的默认构造与以值构造合并为一个 `constexpr` 构造函数。
- 打包改由根目录 CMake 工程负责：`cmake -S . -B build/pkg` 后 `cmake --install`，共享库加
  `-DIOV2_BUILD_SHARED=ON` 并先 `cmake --build`；卸载为 `cmake --build <构建目录> --target uninstall`。
  安装布局不变（`include/IOv2/`、`share/licenses/IOv2/`、`.pc` 文件），另有三处不同：库目录随
  GNUInstallDirs（如 `lib64`），需要时传 `-DCMAKE_INSTALL_LIBDIR=lib`；`libiov2.so` 带 soname
  `libiov2.so.<主版本号>`；卸载只删安装过的文件，IOv2 目录里有别的文件时保留该目录。本版的
  soname 为 `libiov2.so.2`（macOS 上为 `libiov2.2.dylib`），CMake 包按主版本判断兼容。
- 单向的流（`istream`、`ostream` 等）构造时不再把转换器切换到所需方向，改在首次读或写时
  切换，与读写流一致。只写流在首次写入之前还可能重定位（如追加模式定位到末尾），而有的转换器
  只允许在末尾从读切换到写（如变长编码的 `code_cvt`）。因此以 UTF-8 `code_cvt` 打开已有内容的
  `ostream` 现在可以构造，此前构造时即抛出 `cvt_error`；不追加时，在开头的写入由插入操作
  报告、置 `cvtfailbit`。不带这类限制的转换器行为不变。
- 带追加模式的读写流在每次插入前先定位到末尾、再切换到写，此前顺序相反。现有转换器的结果
  不变，只有变长编码下被拒时的错误信息改为说明是追加模式的缘故。
- `runtime_cvt` 在外层记录当前 I/O 方向，已处于目标方向时 `switch_to_get()`、`switch_to_put()`
  不再经虚函数调用。
- `code_cvt` 编码内核（`codecvt_kernel`）的 `out_helper` 改为接收一段字符
  `(from, from_end, to, to_end)`，能写下多少就写多少，两个指针都向后推进；单字符版本删除。
  输出空间不足不再返回 `false`，而是停下并返回 `true`，`false` 只表示遇到无法编码的字符。
  `in_helper` 改为返回 `bool`，写出的字符数由 `to` 推进了多少得出。内核另须提供
  `has_pending_get()`：是否暂存着已解码、因输出位置不够而未交出的字符。自定义内核要相应修改。
- Windows 上 UTF-8 locale（代码页 65001）的 `code_cvt_creator<char, wchar_t>` 能读写 BMP
  以外的字符了，读写为代理对，与 `code_cvt_creator<char8_t, wchar_t>` 相同。此前 UCRT 的
  `mbrtowc` 把它们悄悄换成 U+FFFD，`wcrtomb_s` 拒绝代理对。这种 locale 下的判法随之改为严格的
  RFC 3629（超长编码、编码过的代理一律无效），转换也不再切换本线程的 locale。其他代码页照旧
  走 UCRT，非法序列也随它：双字节代码页（如 936）下前导字节连同其后的任一字节（换行也一样）
  被解成 `?`，不报错。
- `monetary` facet 的货币格式按 C 标准（C11 7.11.2.1）的定义构造，Linux 上的输出随之改变：
  - 国际货币符号只取 `int_curr_symbol` 的三字母代码，第四个字符（分隔符）不再随符号输出，
    分隔由 `int_*_sep_by_space` 决定：`curr_symbol_int()` 由 `"USD "` 变为 `"USD"`，en_US
    的国际格式由 `USD  1,234.56`（两个空格）变为 `USD 1,234.56`，de_DE 由 `1.234,56 EUR `
    变为 `1.234,56 EUR`，zh_CN 由 `CNY 1,234.56` 变为 `CNY1,234.56`。
  - `sep_by_space` 为 2 时空格放在符号字符串旁边，此前当作 1 处理：nl_NL、da_DK、th_TH 等的
    负数由 `€- 1.234,56` 变为 `€ -1.234,56`。超出 0–2 的值改用缺省格式。
  - pattern 中的 `space` 只在两侧都有实际写出的内容时写出：未置 `showbase` 时货币符号旁的
    空格随符号一同省略（de_DE 由 `-1.234,56 ` 变为 `-1.234,56`），正负号为空串而落在字段
    一端时它旁边的空格也省略。`get` 相应地只在 `put` 必然写出空格时才要求它。
  - 正、负格式布局不同的 locale（如 nn_NO、vi_VN；uk_UA、kk_KZ 的国内格式也因上一条加入），
    置 `showbase` 时仍读不回自己写出的正数：`get` 按标准只按负数格式解析。
- **不兼容**：`numeric` 与 `monetary` 的小数点和千位分隔符改为字符串，可以由多个字符组成。
  `numeric_conf`、`monetary_conf`（各字符类型）与两个 facet 的 `decimal_point()`、
  `thousands_sep()` 改为返回 `const std::basic_string<CharT>&`；自定义配置类覆写这两个虚函数时
  须改签名。千位分隔符为空串表示不分组（此前为 `CharT('\0')`）；小数点不得为空，否则 facet
  构造时抛 `io_error`；两者无法区分（一个是另一个的前缀，含相等）时不分组。
  - 窄字符与 `char8_t` 不再丢掉多字节的分隔符：UTF-8 locale 下 fr_FR、ru_RU、pl_PL 等的
    U+202F、de_CH 的 U+2019 照写照读，数字与金额由不分组（`1234567`）变为分组
    （`1 234 567`）；fa_IR、ps_AF 等的 U+066B 小数点不再被换成 `'.'`。Windows 上
    `numeric_conf<char8_t>` 不再把 de-CH 的 U+2019 换成 `','` 并关掉分组。
  - 读入时逐字符比对分隔符，试探读过的字符不匹配就退回，数字照常结束：千位分隔符为 U+202F
    时，`100€` 读出 100，`€` 留在流里；整数读到小数点时把它整个留在流里，小数点与千位分隔符
    共用首字节（U+066B/U+066C）时也是如此。退回只对双向迭代器与 IOv2 的 `ichannel_iterator`
    做得到；其他输入迭代器上，已读的字符丢失。
- `timeio` 不再要求标准库有时区数据库。`IOV2_HAS_CHRONO_TZDB` 为 `0` 时：
  - 以 `std::chrono::time_zone` 或 `zoned_time` 为参数的接口不提供：`put(zoned_time)`、
    `time_parse_context` 的 `set_hint(const time_zone*)`、`convert_to(const time_zone*&)` 与
    `convert_to(zoned_time&)`。
  - `%Z` 只认得 `UNKNOWN` 与 `UTC`（`sys_time` 的 `%Z` 写的就是它）；解析到 `UTC` 在
    `convert_to(sys_time&)` 中优先于偏移的回退值。
  - `std::tm` 的 `%Z` 按"值供不出"退化为字面量，`get_time` 相应按偏移档解析：`tm_zone` 里的
    缩写写出去读不回来。

  有时区数据库时行为不变。macOS（Apple 的 libc++）属于没有的情形。
- `timeio` 按成员探测 `std::tm` 的 `tm_gmtoff` 与 `tm_zone`：两个都不带的 `std::tm`（Windows
  的 UCRT）上 `%z`、`%Z` 按"值供不出"退化为字面量，只带 `tm_gmtoff` 的只有 `%Z` 退化。此前
  在这样的平台上编译报错。

#### 移除

- `file_open_flag::binary`：文件总以二进制打开（见上文“变更”），这个标志已无意义，删去即可。
- `is_iochannel`、`is_ichannel`、`is_ochannel`、`is_ichannel_iterator`、
  `is_ochannel_iterator`、`is_stamp_input_iterator_v`、`is_mem_device` 与
  `cpt_cvt_pipe_creator`：改用 `is_specialization_of` / `specialization_of`，例如
  `is_mem_device<T>` 写作 `specialization_of<T, mem_device>`。
- 根目录 `Makefile`（`make shared` / `install` / `install-shared` / `uninstall`）：改用根目录
  CMake 工程，见上文“变更”。
- 不再支持 Botan 2：`chacha20_cvt` 与 `hash_cvt` 所需的 Botan 改为 Botan 3（`pkg-config botan-3`），
  文档与测试随之更改。头文件本身未变，目前仍能用 Botan 2 编译，但不再测试，今后可能用到只有
  Botan 3 才有的接口。

#### 修复

- 读写 `file_device` 在读与写之间切换时先定位一次，满足 C 标准对同一流读写切换的要求。
  此前依赖 glibc 的宽容，在 MSVC CRT 上写入会失败。
- 读写流处于读状态时，`flush()` 什么也不做：不再先切换到写，因此不再清空读缓冲区（`putback()`
  替换进去的字符得以保留），也不再因转换器拒绝换向（如变长编码的 `code_cvt` 读到一半）而置
  `cvtfailbit`。读写流作为 tie 目标时同样如此：绑定方的输出不再改变目标的读写方向，tie 链也
  照常往下刷新。读写 `file_device` 最近一次操作是读时，`dflush()` 不再调用 `fflush`（C 标准
  规定这对更新流是未定义行为），之后的写入仍会先定位。
- `file_device::close()` 检查 `fclose()` 的返回值：冲刷成功之后关闭本身仍可能失败（如
  close(2) 报 EIO），此前这类失败被删除器静默丢弃，现在抛出 `device_error`。两者都失败时
  报告先发生的冲刷失败；无论哪种情况，文件都已关闭。析构函数的行为不变。
- `mem_device` 的约束补上 `Traits::char_type` 与分配器 `value_type` 必须是 `CharT` 两项
  （`std::basic_string` 的要求），错误的组合在用户代码处被拒绝，而不是在 `<string>` 内部
  报错。合法代码不受影响。
- `zlib_cvt` 可以叠在只读设备（如 `ifile_device`）上使用：此前两处写路径的调用未按设备
  能力分支，这样的组合编译不过。
- 文本域表（`bind_text_domain`、`get_dirname`）的锁与 tie 图的锁（`tie_graph_mutex()`）退出时
  不再析构，与标准流对象及文本域表本身一致。此前它们是普通静态对象：Apple 平台上 libc++ 的
  析构会销毁底层的 pthread 互斥量，`main` 返回后仍在运行的线程再加锁时得到 EINVAL，抛出
  `std::system_error`。libstdc++ 与 glibc 上的 libc++，`std::mutex` 的析构什么也不做，看不出
  差别。
- 共享库模式下，文本域表（连同它的锁）与 `xalloc()` 的计数器全进程唯一，由 `libiov2` 定义并
  导出。此前它们是头文件里的 inline 变量，靠动态链接器跨模块合并；以 `-fvisibility=hidden`
  编译的模块不参与合并，各有一份：插件里 `bind_text_domain` 绑定的文本域主程序看不到，插件的
  `xalloc()` 从 0 重新发放，与主程序已发出的索引重复。`%Z` 解析用的时区树也改由库在载入时建
  一次，不再每个模块载入时各建一棵。
- 注释更正：`locale` 拷贝赋值不是两阶段加锁；与 `cerr` 共用 stderr 的是
  `fprintf(stderr, ...)` 而非 `printf`；`tm_gmtoff` / `tm_zone` 的探测在缺少这两个成员的
  平台上是编译错误而非退化为字面量；`reset()` 不能用来丢掉本行剩余的输入，应改用
  `clear()` 加 `ignore()`；转换器 `put` 失败时，已交给下层的输出不会撤销，可能留下截断的
  前缀；`abs_cvt` 的钩子清单补上 `is_eof_impl()`，中文文档不再隐藏这份清单；`messages`
  按环境变量选语言时，名字原样当目录名，不做 gettext 那样的截短回退。

### [1.0.2] - 2026-10-26

#### 变更

- 标准流的公共操作基类 `std_stream_common_operators` 不再含受保护的 `detach` / `attach`
  重载（从未被调用）。标准流上的限定名调用（如 `cout.IOv2::std_stream_common_operators::detach()`）
  仍然编译不过，改由公开版本的 `requires (!is_std)` 拒绝；公开接口不变。

### [1.0.1] - 2026-10-23

#### 变更

- **tie 改为链式**：`a.tie(&b); b.tie(&c);` 之后，`a` 的一次 I/O 会依次刷新 `c`、`b`，
  此前只刷 `b`。每一级仍是尽力而为、不阻塞。标准输出流的退出钩子同样沿链刷新。
  相应地，tie 链上**每一个**流（不只是直接目标）都须活过所有经由它的流；标准流 tie 链上的
  流须活到退出钩子之后，否则先解开 tie。

### [1.0.0] - 2026-10-13

首个正式版本。自此公开接口遵循语义化版本：破坏性变更只在主版本号提升时发生。

#### 包含的组件

- **设备层**：`file_device`、`mem_device`、`std_device`，以 Concepts 描述读、写、定位等原子能力。
- **转换器层**：经 `operator|` 链式组合。
  - 编码转换：`code_cvt`、`code_cvt_stdio`。
  - 压缩：`zlib_cvt`（需 zlib）。
  - 密码学与哈希：`chacha20_cvt`、`hash_cvt`（需 Botan）、`vigenere_cvt`（仅限教学，位于 `IOv2::Crypt::Classic`）。
  - 运行时多态：`runtime_cvt`。
- **语义层**：重新设计的 `locale` 与 `collate`、`ctype`、`messages`、`monetary`、`numeric`、`timeio` 六类 facet。
- **流与通道**：`istream`、`ostream`、`iostream`、`iochannel`，操纵符，以及预定义标准流对象 `cin`/`cout`/`cerr`/`clog` 及其宽字符版本。
- **带填充的数值与货币可读回**：用相同的 locale、flags 与 `fill` 写出的字段都能原样读回；读不回的填充组合在写出侧被拒绝。
- **唯一的 I/O 扩展点** `io_traits<TChar, T>`，以及转发辅助 `compose_read`/`compose_write`。
- **流级线程安全**：单次 I/O 操作在流的 `io_mutex()` 下原子完成；`IOv2::sync` 使一组操作整体原子；`tie` 恒无环，且 tie 刷新不会死锁。
- **两种发布模式**：header-only（默认）与共享库 `libiov2.so`，经 `make install` / `make install-shared` 安装，附 pkg-config 文件。
#### 环境要求

- C++23；Linux + glibc + libstdc++。
- CI 验证的编译器：GCC 15.3、Clang 19.1（配 libstdc++）。
- 可选依赖：zlib（`zlib_cvt`）、Botan 2（`hash_cvt`）。

#### 许可证

MIT，适用于 `main` 分支 `b40a29d` 及之后的版本。更早的历史版本与 `book-v1` 线的许可
边界见 `README.md`、`NOTICE` 与 `PROVENANCE.md`。

#### 已知限制

- `chacha20_cvt` 尚未实现认证加密（AEAD），不应单独用于需要完整性保护的场景。
- 尚未适配 macOS 与 Windows。
- 读取返回 0 与 EOF 判定的解耦（#6）不在本版本范围内。

---

## English

This file records changes to the IOv2 mainline (the `main` branch, tagged
`vX.Y.Z`). Versions follow [Semantic Versioning](https://semver.org/), and the
format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

`book-v1.*` is a separate release line holding the companion code of
the book 《重构C++ IO流》 (in Chinese, 1st edition; Posts & Telecom Press,
June 2026), under GPL-3.0-or-later and frozen as
published. Its version numbers are unrelated to this library's and are not
recorded here. Later books build directly on this library's 1.x mainline and
have no release line of their own.

### [Unreleased]

#### Added

- `clocale_wrapper::handle()`: the handle of the underlying C library locale, for the
  platform backends to call the functions that take a locale. On POSIX it is a
  `locale_t`; on Windows it points to the library's own structure and is of use only to
  IOv2's backends. The `ctype`, `collate` and `timeio` configuration classes use it, and are
  no longer friends of `clocale_wrapper`.
- `clocale_wrapper::ctype_name()`: the resolved name of this locale's `LC_CTYPE` category,
  the one `name()` reported, now saying in its own name which category that is.
- `copyable_mutex<TMutex>` forwards the timed locks `try_lock_for()`, `try_lock_until()`,
  `try_lock_shared_for()` and `try_lock_shared_until()`, whichever `TMutex` has
  (`std::timed_mutex`, `std::shared_timed_mutex`).

#### Changed

- **Incompatible in shared-library mode**: `libiov2` no longer exports
  `detail::copyable_mutex_fork_state()` and `detail::copyable_mutex_watch_fork()`; it
  exports the data `detail::copyable_mutex_fork_state` instead, the process-wide fork
  record of `copyable_mutex`. Programs built in shared-library mode against 2.0 have to
  be rebuilt; header-only mode is unaffected. The `pthread_atfork` handler is registered
  when a module is loaded, and constructing a `copyable_mutex` calls no function any more.
  `lru_cache` has a member more as well (see Fixed), which changes the layout of the exported
  `s_ori_facet_buf`.
- `stamp_input_iterator` is documented as for the library's internal use. Wrapping an
  `ichannel_iterator`, its post-increment no longer returns a value, its post-decrement is
  gone, and it no longer declares an `iterator_category`, modelling only the C++20
  `std::input_iterator`. Every copy shares the one channel, so the copy a post-increment or
  post-decrement returned read the character after the step: `*it++` gave the next
  character, and threw `eof_error` on the last one. `timeio` now reads the digits of `%z`
  without a post-increment; a `%z` in an era format, parsed from a stream, went wrong
  because of it (no real locale's era formats hold `%z`). Wrapping a bidirectional
  iterator is unchanged.
- When `timeio::get` parses `%EY`, a bidirectional iterator is no longer wrapped in
  `stamp_input_iterator`: the era formats are tried one by one on copies of it. A parse with
  a date thus no longer instantiates the parsing code a second time for the wrapped iterator,
  which cuts both object code and compile time. A bidirectional `stamp_input_iterator` the
  caller passes in (as `std::bidirectional_iterator` judges it) now parses `%EY` too, where it
  always failed; a single-pass one still fails. A random access iterator with the four
  relational operators but no `<=>`, and an iterator whose difference type is an integer-class
  type, used to fail to compile in a `timeio::get` parse with a date (the wrapped iterator
  could not be compared or stepped back); no longer wrapped, they now work.
- `ichannel_iterator` declares `std::input_iterator_tag` as its `iterator_concept`, and no
  longer models `std::forward_iterator`. With no iterator tag declared, the C++20 concepts
  went by random access, and with prefix and postfix `++` and `==` it passed for a
  multi-pass forward iterator, though every copy shares the one channel. Code using it as a
  forward iterator (a ranges algorithm asking for a `forward_range`, say) compiled and gave
  wrong results; it no longer compiles. The C++17 `iterator_category` is still
  `input_iterator_tag`.
- On Windows, `clocale_wrapper` takes a composite name (`"LC_COLLATE=...;LC_CTYPE=...;..."`)
  only if it gives each of the five categories once, each a name the CRT knows, and throws
  `io_error` otherwise, as on glibc. As for the CRT, a name is a composite one when it starts
  with `LC_`, and a single `;` may end it. The CRT took one as soon as a single category was
  known, leaving the missing and unknown ones as the calling thread had them: what
  `"LC_CTYPE=C"` gave depended on the calling thread, and a name with an unknown category
  quietly got another locale.
- On Windows, `clocale_wrapper` reads the UCRT's undocumented internal `__crt_locale_data` (laid
  out the same in the UCRT sources of every Windows SDK from 10.0.10240 to 10.0.26100), checked
  once per module at the first construction, which throws `io_error` if it does not match.
  Wine's own `ucrtbase.dll` lays it out otherwise: a program running under Wine with the dynamic
  CRT (`/MD`) throws `io_error` building a named locale or resolving the user's default one; one
  linking the UCRT statically (`/MT`) does not. In shared mode the internal structure behind
  `clocale_wrapper` changes along with it, among the incompatibilities the shared-mode entry
  above lists.
- On Windows, `clocale_wrapper` no longer refuses a locale for want of a name that switches any
  thread back to it: the library switches no thread, and such a name is of no use. It still
  wants a name that builds the same `LC_CTYPE` in any thread for `ctype_name()` to report, and
  throws `io_error` as before without one. Construction makes three fewer calls to
  `_wcreate_locale` for it.
- In header-only mode, on Linux (glibc), a module that includes `copyable_mutex.h` (nearly every
  stream header does, indirectly) cannot be unloaded once loaded, as on macOS and in shared
  mode: it stays in memory after `dlclose`, and a `dlopen` of the same path gives the same one
  again, so a new version has to be loaded under a new file name. Why is in the Linux plugin
  unloading entry under "Fixed". On Linux this takes libdl (`-ldl`, an empty library from glibc
  2.34 on): the CMake package and `iov2.pc` add it, and a build going through neither has to.
  Linked with `-static`, a program draws glibc's linker warning about that `dlopen` (and fails
  to link with `-Wl,--fatal-warnings`); it can be ignored, as a static program never calls it.
- **Source incompatible**: the concept `unordered_key<T>` is tighter: calling `std::hash<T>` and
  `T`'s `==` have to be `noexcept`, and yield `std::size_t` and `bool` themselves, no longer a
  type that only converts to them; copying, moving and swapping the `std::hash<T>` object itself
  have to be `noexcept` too. `lru_cache`'s key and `prefix_tree`'s character type follow. Both
  compare keys by `==` only, and no longer use a program's specialization of `std::equal_to<T>`
  (one that threw as it was copied or moved made using the container afterwards a use after
  free as well). The built-in types, `std::string` and the like qualify; what was accepted and
  no longer compiles: a key whose hash or `==` may throw (a standard type whose hash is not
  declared `noexcept` included, such as `std::unique_ptr` and `std::vector<bool>`), one whose hash
  returns a floating-point number (its conversion to `size_t` out of range is undefined), one
  whose hash returns an integer type other than `size_t`, one whose hash object may throw as it
  is copied or moved (thrown while an `lru_cache` or a `prefix_tree` was moved, that made using
  them afterwards a use after free). Why: as a map grows, the standard
  library hashes and compares every key again, and a throw there ends the process on several
  libstdc++ paths and empties the whole map on the MSVC STL; what `lru_cache` reserved and
  rolled back for it rested on predicting the standard libraries, and the predictions missed
  several times. On the MSVC STL a cache of a Capacity above 65536 no longer empties should its
  map grow. A call into the same cache from the hash or `==` is refused by an exception that
  leaves a `noexcept` function, and the process ends.
- `lru_cache::put()` is constrained to values that are move assignable. Calling it with one that
  is not (with a `const` member, say) did not compile before either, but the error came from
  inside the header; `try_put()` does not ask for it.
- `lru_cache` is documented as for the library's internal use.

#### Deprecated

- `clocale_wrapper::name()`: use `ctype_name()`, which is the same. The name is
  `LC_CTYPE`'s alone, and `name` reads as the name of the whole locale. Marked
  `[[deprecated]]`; to be removed in 3.0.

#### Removed

- **Source incompatible**: `clocale_user`, the guard that switched the calling thread's C
  locale for a while. The library no longer uses it: on Windows it hands the locale to the
  UCRT's `_l` functions, reads its internal data or asks NLS by name, switching no thread; on
  POSIX it uses a `uselocale` scope of its own. On Windows the guard had to put the thread in
  per-thread mode, switch it by name and back, which could deadlock under the loader lock,
  could not put the thread's locale back in a program linked with `threadlocale.obj` (see
  "Fixed"), and started a thread to check a locale whose name only its own thread takes back.
  Code that needs to switch a thread for a while can use the platform's own calls:
  `uselocale(wrapper.handle())` on POSIX, `_configthreadlocale` and `setlocale` on Windows.
  The fixes to `clocale_user` elsewhere in this section no longer apply. In shared mode the
  Windows internal structure behind `clocale_wrapper` changes again, among the
  incompatibilities the shared-mode entry above lists.

#### Fixed

- On Windows, `ctype<wchar_t>::narrow` no longer takes the character that maps to byte 0xFF
  for one without a single-byte form: ÿ under 1252, я (a common Russian letter) under 1251.
  The UCRT's `wctob` returns the byte as a signed `char`, so 0xFF came back as -1, which is
  `EOF`; `narrow` now goes through `wcrtomb` and takes the byte when there is exactly one,
  every other character narrowing as before. glibc and macOS were not affected.
- On glibc, when several threads use different locales for the first time at once, `numeric`
  and `monetary` can no longer get the punctuation and currency format of another thread's
  locale, or crash reading locale data already unloaded. The wrong data used to stay in the
  cache too, so that streams using the locale afterwards wrote and read it wrong. glibc's
  `localeconv()` writes its result to a buffer the whole process shares; the data is now read
  through `nl_langinfo`, and is the same as `localeconv()` gives. macOS and Windows were not
  affected.
- On macOS, several threads constructing locales at once (`clocale_wrapper`, `locale<T>`, a wide
  stream's converter) no longer crash the process. Apple's `newlocale` uses static data without
  a lock; IOv2 now loads named locales one at a time. Calls made elsewhere in the program, to
  `newlocale` or `setlocale` or through a named `std::locale`, still must not overlap that. In
  shared mode `libiov2` exports `detail::clocale_load_mutex()` for it.
- Writing and reading a floating-point number no longer constructs a `"C"` locale each time but
  uses one all threads share, which saves the most on Windows.
- On Windows, writing and reading a floating-point number no longer switches the calling thread's
  locale: the `"C"` `_locale_t` goes to the UCRT itself (`__stdio_common_vsprintf`, `_strtod_l` and
  the like). On real machines each value costs 0.2 µs, down from about 0.8 µs in global mode and
  about 13 µs in per-thread mode, where no thread is started any more, the first time a thread
  meets it, to make sure it can be switched back. Constructing and copying
  `clocale_wrapper("C")` no longer switch a thread or start one either, so they can be done under
  the loader lock.
- On Windows, building a `clocale_wrapper` and resolving the user's default locale (the standard
  streams' initial locale) no longer switch a thread or start one: a locale is built on the
  calling thread by `_wcreate_locale`, its names and code pages read from the UCRT's internal
  data. Where the calling thread was in per-thread mode, construction used to start a thread
  first to make sure its locale could be put back, which deadlocked under the loader lock (in
  `DllMain`, or a DLL's static initialization and destruction, as during `FreeLibrary`); it can
  now be done there whatever the thread's mode. A copy no longer calls the CRT and shares the
  locale, which never changes once built.
- On Windows, `code_cvt`'s multibyte conversion and the wide `ctype`'s `widen` table and
  `narrow` no longer switch the calling thread's locale: the locale is handed straight to the
  UCRT's `_mbtowc_l`, `_isleadbyte_l` and `_wctomb_s_l`, which on a real Windows give the same
  results as the switched thread on every input of every installed code page. On a real
  Windows a `narrow` in per-thread mode takes about 15 ns instead of about 115 µs, and no
  longer starts a thread, the first time a thread meets it, to make sure it can be switched
  back.
- On Windows, `numeric` and `monetary` no longer switch the calling thread's locale to read a
  locale's punctuation and currency format: they read, from the locale's own UCRT internal
  data, the very `lconv` that `localeconv()` gives on a thread switched to it. `timeio` read
  through NLS by name already, and its call site no longer switches the thread either. A DLL
  that includes the standard streams therefore loads and unloads even where the host's thread
  is in per-thread mode and shares its dynamic CRT (`/MD`): the guards the standard streams
  entered during the DLL's static initialization started a thread to make sure they could
  switch back and waited for it under the loader lock, so neither `LoadLibrary` nor
  `FreeLibrary` returned.
- On Windows, in a program linked with VC's `threadlocale.obj` (or one that has called
  `_configthreadlocale(-1)`), constructing or copying a `clocale_wrapper` and formatting
  numbers no longer change the calling thread's C locale. In such a program every thread has a
  locale of its own while `_configthreadlocale(0)` reports global mode, so the library saved
  nothing of the thread's locale and, putting it back, only set the mode: the thread was left
  on the locale the library last switched to, and `printf`, `strtod` and the like ran in it
  from then on. The library now switches no thread.
- On Windows, a DLL in header-only mode no longer leaks other threads' memory when
  `FreeLibrary` unloads it. The library kept, on a thread in per-thread mode, a `thread_local`
  answer to whether the thread could be switched back; unloading destroys only the copy of the
  thread calling `FreeLibrary`, so every other thread that had used the library in that DLL
  leaked one each time. That `thread_local` is gone with the switching.
- On Windows, `code_cvt` reading in a locale with a double-byte code page (932 or 936, say) no
  longer reads past the end of its input. At a lead byte the UCRT's `mbrtowc` takes `strlen` of
  the input for its length, and what it was handed is not null-terminated, so it read on to
  some zero byte in memory: with unreadable memory right after the data, the process crashed.
  At most the two bytes of one character are read now.
- Where the input is not at its end but has no character left, `operator>>` no longer drops the
  value it has just read while the stream still reports success. Such input is text in a
  state-dependent encoding that ends in a shift sequence (an ISO-2022-JP file IOv2 itself wrote,
  say), a file shortened after it was opened, or a user device that learns of its end only by
  reading. `ignore(n)` no longer counts a character too many there, and sets `eofbit`. For this,
  comparing an `ichannel_iterator` with the end peeks one character, and throws the `cvt_error`
  if its bytes are invalid; so a `boolalpha` `true` directly followed by invalid bytes now fails
  in that read, as an integer does.
- An `eof_error` that leaves a user's `io_traits::sread` now makes `operator>>` set `strfailbit`
  along with `eofbit`; it used to set `eofbit` alone, which counts as success.
- On Windows, with the main thread in per-thread locale mode, constructing a `clocale_wrapper` or
  a `locale<T>`, or converting through a wide stream, in a static object's destructor no longer
  uses a `thread_local` cache already destroyed. Under the debug CRT the process stopped during
  exit, losing that output and the static destructors after it.
- A `sing_temp` singleton of the user's own that registers an exit hook, its constructor defined
  out of the class in a shared library and its `init` constructed in another module, now has the
  hook run at exit and is no longer destroyed. The hook used to be kept in a static, and where
  the library and that module had one each (on ELF built with `-fvisibility-ms-compat` or
  hidden, every DLL on Windows), the `init` read its own, still null: the hook did not run
  (losing what it would have flushed) and the singleton was destroyed, so using it afterwards,
  as the hook promises, used freed memory. The hook is now kept in the singleton.
- `timeio`'s constructor throws `io_error` when the locale data repeats an alternative digit, as
  it does for a repeated weekday or month name; it used to throw `std::runtime_error`.
- When a signal handler forks during another `fork()` and its child returns from the signal
  handler and runs on, the processes that child forks later can no longer block forever on a
  `copyable_mutex` (a standard stream's lock, say) that another thread held.
- A `pthread_atfork` child handler registered before IOv2's that forks and then locks no longer
  blocks forever on a `copyable_mutex` another thread held at the fork.
- `lru_cache` and `prefix_tree` no longer report a hit as a miss, or fail to compile, when the
  value type overloads unary `&`.
- `lru_cache` no longer caches a key unequal to itself (a `double` NaN, say): `put()` does
  nothing and `try_put()` returns false. Such a key could not be found once in, and when it was
  evicted the cache erased the map's `end()`, undefined behaviour (UBSan reported it; the MSVC
  debug build faulted).
- A value `lru_cache` evicts, and an old value `put()` replaces, may now call the same cache as
  they are destroyed (an object a value holds writing back to the cache, say). An evicted value
  was destroyed between the eviction and the insert, and a `put()` there left the new item on
  the list and out of the map, to be erased as `end()` in its turn; a replaced value was
  destroyed inside the assignment, and a `put()` there could evict the very item being
  assigned, whose freed node was then used. Both are destroyed once the call has returned and
  the cache is whole again. A replacement assigns the new value to the item in place, so a
  pointer `get()` gave stays valid. Otherwise, user code a call on the cache runs (copying,
  moving or assigning a key or a value, hashing, `==`) calling the same cache again was
  undefined behaviour; the cache finds it out now: `get()`, `put()` and `try_put()` throw
  `std::logic_error`, changing nothing, and from a destructor (a key's as it is evicted, an
  item's as the cache is destroyed or move-assigned) the exception leaves the destructor and
  ends the process.
- `stamp_input_iterator` wrapping a bidirectional iterator:
  - for an iterator random access to C++17 and only bidirectional to C++20 (an `operator[]`
    returning a value rather than a reference, say), `iterator_category` is now
    `bidirectional_iterator_tag`, not `random_access_iterator_tag`. The wrapper offers its
    random-access operations by the C++20 concept, so `std::distance`, `std::advance`,
    `std::next`, `std::lower_bound` and the other algorithms dispatching on the category did
    not compile.
  - the move constructor and move assignment are `noexcept` as far as the wrapped iterator's
    moves are. They were `noexcept` regardless, so a throwing move of the wrapped iterator
    ended the process, and `std::vector` and the like took the move for safe.
- `stamp_input_iterator` wrapping a bidirectional or a single-pass, step-back iterator counts
  the steps taken in a type no narrower than `std::ptrdiff_t`. It counted them in the wrapped
  iterator's `difference_type`, which `std::weakly_incrementable` lets be as narrow as
  `signed char`: 128 net steps forward wrapped to a negative count, `rollback()` stepped
  forward instead of back, and past a short input out of range; with an `int`
  `difference_type`, going past `INT_MAX` steps was a signed overflow. The bidirectional
  specialization's `rollback()` steps back in pieces the `difference_type` can hold.
- An `lru_cache` of Capacity up to 65536 reserves its buckets on its first insert, whatever its
  key, and its map never grows after. It reserved only when the key's hash or `==` was judged
  able to throw, and judging meant predicting the expressions the MSVC STL evaluates as the map
  grows (the hash's result direct-initialized by `static_cast<size_t>`, `==` copy-initialized to
  `bool` through `std::equal_to`'s `return a == b;`). The prediction missed several times: a hash
  returning a type that converts to `size_t` (which `unordered_key` admits and `std::hash`'s own
  requirements do not); an `==` yielding a type with a nothrow `explicit operator bool` and an
  implicit conversion that may throw (`operator int`, say); a hash result with a nothrow implicit
  conversion and an `explicit operator size_t` that may throw. A cache it missed did not reserve,
  and a throw while the map grew emptied the whole cache, against the promise that a Capacity up
  to 65536 never does. On none of the three standard libraries does a reserved map hold more
  buckets than one grown full; reserving only takes them sooner, and costs a cache that never
  fills, at most about 1 MiB at a Capacity of 65536. On libstdc++ a throw in the hash result's
  conversion ends the process in the standard library, whatever the cache does. None of these
  keys satisfies `unordered_key` now (see Changed); the reservation stays, only to save the map
  growing.
- On Linux (glibc), a host no longer crashes now and then when it `dlclose`s a plugin that
  includes IOv2 in header-only mode while another thread forks (`system()` and `popen()`
  included). `copyable_mutex.h` registers `pthread_atfork` handlers as a module loads; glibc
  drops them as it unloads the module, but does not wait for a `fork` under way: `fork`
  releases the handler table's lock before it calls each handler, and a `fork` that had taken
  the plugin's handler then ran unmapped code (SIGSEGV), in a thread with nothing to do with the
  plugin (so from glibc 2.36 on, and on the 2.34 and 2.35 stable branches with the backport for
  BZ #24595, which distributions need not carry; 2.31 and Ubuntu 22.04's 2.35 did not crash as
  tested). Affected was a plugin with a fork record of its own, and so unloadable: built with
  `-fvisibility=hidden` or `-fno-gnu-unique`, or by clang for a host without IOv2; one g++
  builds by default could not be unloaded anyway. Such a module now cannot be unloaded once
  loaded (see "Changed"). The fork mark page `copyable_mutex` uses is also a page-aligned,
  zero-initialized member of the fork record now, rather than mmap()ed apart: the record grows
  by 4 KiB on x86 and by 64 KiB elsewhere (Linux's largest page there), in the module's `.bss`,
  where pages unused take no physical memory.
- On Windows, `clocale_wrapper` no longer hands the UCRT locale names it ends the process for.
  On Windows (not on Wine) the UCRT does not refuse some names but ends the process with an
  invalid parameter (0xC0000409), which an invalid parameter handler does not stop: 16
  characters or more after the `.` behind `"de-DE"` or `"Ewe_Togo"`, say, a modifier counted
  (`"Ewe_Togo.1252,xxxxxxxxxxxx"`). Only a name shaped as the CRT's own names are reaches it
  now: `""`, `"C"`, `language[_country][.code_page]` or `.code_page`, a code page being 1 to 5
  digits (1 to 65535) or `ACP`, `OCP`, `utf8`, `utf-8`, a language or a country 1 to 64
  characters (ASCII letters and digits, space, `-()'&` and those from U+00A0 on); each
  category's name in a composite name is checked the same way. Any other name throws
  `io_error`. A modifier, from the first `,` on, is no longer handed to the CRT, so `"de-DE,x"`
  is taken as `"de-DE"` (the CRT itself refuses it). Windows' own names all have this shape:
  those of the 887 to 943 locales of Server 2022 and 2025 and of their alternate sorts, as
  BCP-47 names and as English and abbreviated "language_country" ones, with or without a code
  page, and the names the CRT reads them back as, are all taken as before.
- On Windows, the name `clocale_wrapper` keeps switches any thread to the same locale. The UCRT
  remembers, per thread, the last name it parsed and the name it read back for it, and takes
  either again without parsing; the backend kept the name the CRT read back and checked it in
  the same thread, which that memory fooled. On Windows, wrappers built from `"English_SHN"`,
  `"Dutch_BES"` (read back with a comma), `"ZZZ_NGA"` (`"Edo_Nigeria.1252"`) and `"ZZZ_TZA"`
  could not be copied or used by `clocale_user` in another thread (`io_error`), nor rebuilt from
  their `ctype_name()`; `"ZZZ_TGO"` (Ewe, Togo) reads back as `"Ewe_Togo.utf8"`, which another
  thread parses into another locale with English data, so copies and `clocale_user` switched to
  that one without a word. A wrapper built from `""` with en-SH as the user's default was the
  same. Construction now makes the CRT forget before handing a candidate back, and checks that
  the locale is the same (each category's NLS name and code page), trying the CRT's name, the
  name given, a BCP-47 spelling (`"en-SH"`, `"asa.utf8"`) and the name a composite name gives
  `LC_CTYPE` (`".850"`, say) in turn, and for `""` last the code page alone (`".1252"` with ru-RU
  as the user's default on an English system: the current user's default locale in that code
  page); if none does, it throws `io_error`. `ctype_name()` is
  picked the same way, of the shapes this class takes only (on Wine, `"ZZZ_MMR"`'s
  `"_Myanmar (Burma).936"` is no longer reported). A thread in per-thread
  mode in such a locale got `std::bad_alloc` from building any wrapper, its locale changed all
  the same, and was left on a `clocale_user`'s locale when that ended. Now, when the calling
  thread is in per-thread mode, a thread started for the purpose first makes sure it can be put
  back, by its name or else by a BCP-47 spelling (which it reports as its name from then on), the
  last few answers kept per thread (so not to be done while holding the loader lock); if it
  cannot be, construction, copying and the parsing of `""` are done on that other thread, the
  calling thread left alone, and `clocale_user` throws `io_error`, the thread left alone. A thread in global mode no
  longer has its name saved and put back: back in global mode it follows the global locale.
- On Windows, for a locale whose name has non-ASCII characters and whose `LC_CTYPE` code page is
  neither the default ANSI one nor UTF-8, `ctype_name()` reported a name that could not be handed
  back: `"Norwegian Bokm\xE5l_Norway.850"` as `"Norwegian Bokml_Norway.850"` (code page 850 losing
  the character), which threw `io_error` when handed back; on an ISCII code page (57002–57011,
  which a real machine takes for `LC_CTYPE`) as `""`, which handed back gave the user's default
  locale without a word. Such a locale is now reported by the CRT's three-letter abbreviation
  (`"NOR_NOR.850"`), checked like the other names to give the same locale in any thread, and a
  locale no name could hand back is refused at construction with `io_error`.
- `stamp_input_iterator`'s `operator==` with a sentinel is a member instead of a hidden friend
  template (in all three specializations). The friend took part, by ADL, in comparing any type
  with a wrapper as a template argument, and with `TSent` deduced as that type, `sentinel_for`
  led back to the same comparison, a constraint depending on itself: with g++ and clang
  (clang-cl too), `push_back`, range-for and `std::find` on a
  `std::vector<stamp_input_iterator<…>>`, and comparing a `std::reverse_iterator` or a
  `std::optional` of one, failed to compile, so the bidirectional stamp `timeio::get` takes could
  not go into a container. cl.exe's front end does not run into it. The standard's
  `std::basic_const_iterator` does the same (LWG 3769).
- On Windows, when a composite locale name gives `LC_TIME` a code page that `LC_CTYPE` refuses
  (`"LC_TIME=German_Germany.10001;…"`; on Windows 10001, 50220, 52936, 55000, 57006 and others),
  `timeio<char>` no longer narrows month and day names and formats with `LC_CTYPE`'s code page.
  The UCRT reports no code page for `LC_TIME`, so the backend measures it through `LC_CTYPE`,
  and when `LC_CTYPE` refused the name it fell back to `LC_CTYPE`'s own: the bytes differed
  from what the CRT's own `strftime` gives. The code page now comes from the end of the name
  the CRT reads back for `LC_TIME`; only a read-back name without a code page still takes
  `LC_CTYPE`'s.
- A `copyable_mutex` that the child of a `fork()` destroys without having locked it no longer
  blocks forever. Only locking rebuilt a lock another thread held at the fork; the destructor
  destroyed the state the child had copied from its parent as it was. libc++'s
  `std::shared_mutex` and `std::timed_mutex` hold condition variables, and if some thread was
  waiting on the lock at the fork, glibc's `pthread_cond_destroy` waited for that waiter, which
  the child does not have. The static destructors a child runs on `exit()` after a failed
  `exec` in a multithreaded program came this way. The destructor now makes the same check as
  a lock first. libstdc++ (whose `shared_mutex` is a pthread rwlock), macOS and the library's
  own instances (`std::mutex` and `std::recursive_mutex` only) were never affected.
- A self-move-assignment (`x = std::move(x)`) no longer changes an IOv2 object. The move
  assignment of 12 types was defaulted, and a self-move emptied their state through a
  standard library container's move assignment: on libc++ `prefix_tree` lost the whole tree
  and handed its bucket array back with a size of 0
  ([llvm/llvm-project#250386](https://github.com/llvm/llvm-project/issues/250386));
  `vigenere_cvt` and its creator lost the key; the `code_cvt` and `code_cvt_stdio` creators
  lost the encoding name, and built the converter for the environment's locale; `ichannel`
  and the other channels lost the characters put back; `ios_base` and the streams lost their
  pwords and callbacks; `numeric`, `monetary` and `timeio` lost their punctuation, currency
  symbols, name tables and era tables; `time_parse_context` lost the eras it had matched; and
  a `stamp_input_iterator` over an ichannel lost its record of what it had read, so
  `rollback()` put nothing back. These move assignments now check for self-assignment first.
  The convention is in the README's "Self-Move-Assignment" section; structs with only public
  members follow `std::pair`, and types in `detail` carry no promise.

- On Windows, a thread in per-thread locale mode whose locale the CRT reports by a name it
  cannot read back (`quc` on newer Windows) is no longer left in another locale after IOv2
  switches the thread's locale for a moment: when a `clocale_wrapper` is constructed, when
  a `clocale_user` ends (a nested inner one included), and when the initial locales are
  resolved. The thread's locale is now saved by its wide name.
- `sing_temp`'s exit hook runs once: when the count first falls to zero, after which an init
  object only moves the count. It used to run again every time the count fell to zero, and a
  hook that destroyed the singleton (which the docs allowed) destroyed it twice. The docs
  now say a hook must not destroy the singleton (a later init object's `get()` still returns
  it); a singleton to be destroyed at exit registers no hook. The standard streams and the
  library's other singletons are unaffected.
- `prefix_tree::max_match` compares an input of another character type in ASCII only. It
  used to check whether a character converted back to its own value, which depends on
  whether `char` is signed: where `char` is unsigned, U+00C3 U+00A9 ("Ã©") matched a key
  "é" stored in UTF-8, and so did U+FFC3 U+FFA9 in Windows `wchar_t` input. The only
  byte-keyed tree the library looks up with another character type is the time-zone tree,
  whose keys are all ASCII, so nothing changes there.
- A self-move assignment of an `lru_cache` no longer goes wrong. Defaulted, on libstdc++ it
  emptied the list and kept the hash map, whose iterators then pointed at freed nodes, so
  looking up a key it held was a use after free. On MSVC STL an allocation failing midway
  through the move constructor left the source with such iterators as well. The move
  constructor now starts from an empty cache and swaps the contents in, and the move
  assignment checks for a self-move; both are `noexcept` on libstdc++ and libc++. The
  library's own `lru_cache`s are never moved, so it was not affected.
- When a full `lru_cache` evicts for a new item and hashing or comparing a key throws, the
  cache no longer stays one item over its capacity. The eviction used to come after the new
  item was in, outside the rollback: the caller got the exception with the new item
  inserted, and the cache held one item more than its capacity from then on. It now comes
  before the new item goes into the hash map and changes nothing if it throws; if adding the
  new item to the map throws, the item is not left in and the evicted one stays evicted. The
  library's own keys hash and compare without throwing, so it was not affected.
- On the MSVC STL, a full `lru_cache` evicting for a new item no longer ends the process when
  comparing a key throws. The MSVC STL's `unordered_map::erase(key)` is `noexcept` whenever
  the hash is, yet calls the comparison as well, so a comparison throwing there called
  `std::terminate` before `lru_cache` could roll back. The eviction now finds the item and
  erases it by iterator; a comparison throwing leaves the cache unchanged, as other throws do.
  The library's own keys compare without throwing, so it was not affected.
- `timeio::get` parsing `%EY` (and `%c`, `%x`, `%Ec` or `%Ex`, which expand to it) tells the
  end of the input by the sentinel the caller gave. Trying the era formats, it used to
  replace the sentinel with a value-initialized iterator: an iterator that keeps its own end
  and equals `std::default_sentinel` there read past it, and a `std::counted_iterator` broke
  the precondition of its comparison, on which MSVC's debug iterators assert. This happened
  only with a locale that has eras; `ichannel_iterator` and a pair of iterators were not
  affected.
- `stamp_input_iterator` wrapping a bidirectional iterator has its `std::default_sentinel_t`
  constructor `explicit`. `std::default_sentinel` used to convert to it implicitly: where the
  underlying iterator (a `std::vector` iterator, a pointer) does not take
  `std::default_sentinel`, `it == std::default_sentinel` still compiled but compared with a
  value-initialized iterator (undefined, asserted on in debug modes), `std::sentinel_for` held
  wrongly for the same reason, and `std::ranges::find(it, std::default_sentinel, x)` and the
  like read past the end. Such code no longer compiles. Direct initialization
  (`stamp_input_iterator<...> it{std::default_sentinel}`) is unaffected, and the library never
  relied on the conversion.
- When an era format fails and `%EY` tries the next one, it steps back to the start for an
  iterator that is bidirectional by the C++20 concept but only input by its C++17 category,
  such as that of a `std::views::transform` returning by value. The `std::advance` it used
  goes by the C++17 category and left such an iterator where it was (aborting with the
  standard library's assertions on), so the next format started in the middle and valid
  input such as ja_JP's 「令和元年」 failed to parse. MSVC STL was not affected.
- On Windows, a locale name longer than 130 characters builds a `clocale_wrapper` too. A
  composite name easily is, such as what `setlocale(LC_ALL, nullptr)` reports after
  `setlocale(LC_ALL, ""); setlocale(LC_NUMERIC, "C")`; handed to `clocale_wrapper` it threw,
  since the narrow `_create_locale` takes no name that long. Locales are now created, copied
  and switched to by their wide names.
- On Windows, where the CRT cannot read back the name it reports for the user's default
  locale (`quc-Latn-GT` on newer Windows), a `clocale_wrapper` built from `""` names itself
  by the BCP-47 name (`"quc-Latn-GT"`, say) rather than `""`, and its copies and guards no
  longer resolve the user's default afresh. The initial locales are named the same way;
  `ori_facet_buf` used to degrade every category's initial locale to `"C"` on such a machine.
- `prefix_tree` is no longer taken apart recursively, a few stack frames per character, which
  let a long enough key overflow the stack and end the process: some tens of thousands of
  characters on Linux's default stack, a little over a thousand in a debug build on Windows'
  1 MB stack. `timeio` keeps its day, month and era names in such trees, so a `timeio_conf`
  subclass giving names that long reached it; real locale data comes nowhere near.
- `zlib_cvt` reports the end right after the last character, and an error on a truncated
  stream. The end of the stream used to show only once zlib had taken in its trailer, which
  was usually still below when the last character went out: `is_eof()` said not yet, so
  `istream >> int` on a compressed stream ending in `"123"` read no value and set only
  eofbit, and `ichannel_iterator` never reached its sentinel but threw `eof_error` on a
  character that was not there. The other way round, with the layer below used up zlib could
  still hold characters, or the stream could be truncated, yet `is_eof()` said yes: a
  truncated stream ended quietly part way. `is_eof()` now decompresses a character ahead to
  find out; that character, or the error met, goes to the next read.
- `timeio::get` compiles in a context holding a date for the single-pass iterators it takes
  that can step back (`steppable_back`, but not bidirectional). The era branch of `%EY` tries
  each era format through a wrapper that can roll back, which had no form for such an
  iterator, so any context with a date failed to compile.
- On macOS, a `fork` after a plugin that includes IOv2 in header-only mode was unloaded no
  longer crashes the child. `copyable_mutex.h` registers a `pthread_atfork` child handler as a
  module loads; Apple's libpthread never removes it, while dyld does unload the plugin on
  `dlclose`, so the child of every later `fork` jumped into unmapped memory (SIGSEGV), even in
  a host that does not use IOv2 itself. Such a module now cannot be unloaded on macOS once
  loaded, as in shared mode. glibc drops a module's handler as it unloads the module, but does
  not wait for a `fork` under way; see the Linux plugin unloading entry above.
- In shared-library mode `libiov2` is no longer unloaded along with a plugin, which made a later
  `fork` in the host crash. The library registers `pthread_atfork` handlers too, while a plugin
  that includes only headers such as those of `device/` and `cvt/` is not pinned, and closing it
  dropped the last reference to the library and unloaded it too. The rest is as for the plugins
  above: on macOS the child of every later `fork` crashed, and on glibc, now and then, a `fork`
  under way during the unloading. `libiov2` now pins itself before it registers the handlers. A
  `libiov2.so` built by g++ could not be unloaded anyway, and is unaffected.
- On macOS, a plugin that includes IOv2 and that the host loaded with `RTLD_LOCAL` is no longer
  made global by IOv2. As such a plugin loads, IOv2 opens it once more with `dlopen`, so that it
  cannot be unloaded (in shared mode, and in header-only mode as described above); that
  `dlopen` lacked `RTLD_LOCAL`, and on such a call dyld takes a hidden image out of hiding.
  `dlsym(RTLD_DEFAULT, …)` then found the plugin's symbols, and images loaded later merged their
  weak definitions (inline variables, template instantiations and the like) with the plugin's:
  of two plugins carrying different versions of one library, one read the other's data. A
  plugin the host loaded globally is unaffected, and so is Linux, where `RTLD_LOCAL` is 0.
- On macOS, `clocale_wrapper::is_utf8()` now reports UTF-8 for a locale named without an
  encoding suffix (`en_US`, `zh_CN`, `de_DE` and so on) and for `sr_RS.UTF-8@latin`. macOS works
  `nl_langinfo_l(CODESET, …)` out from the name, `""` for the former and `"UTF-8@latin"` for the
  latter, while their data is UTF-8. They counted as no UTF-8, and macOS's `wchar_t` is not
  Unicode, leaving no way round through a wide conversion: with such a name the `char8_t`
  forms of `numeric_conf`, `monetary_conf`, `timeio_conf` and `collate_conf` threw `io_error`,
  and `messages_conf<char>` and `messages_conf<wchar_t>` threw or got an empty dictionary. On
  macOS the name must now claim no other encoding and the locale must decode sample characters
  as UTF-8 does, the answer staying no when in doubt; Linux still reads CODESET.
- A program and a plugin that both use the same `sing_temp` singleton of their own, built with
  `-fvisibility-inlines-hidden` (Xcode's default), no longer have the plugin's init object
  destroy the singleton the program still uses. The singleton pointer was one per process, but
  the init count and the singleton's storage were statics in inline functions, one per module
  under that switch: the plugin took its init for the last, destroyed the singleton and nulled
  the pointer, and the program crashed after it. `sing_temp` keeps all its state in static data
  members now, so a type has one singleton in the process, as without the switch.
- On Windows, where the locale name the CRT reports has non-ASCII characters
  (`Norwegian Bokmål_Norway` with nb-NO as the user's default, `Kʼicheʼ (Latin)_Guatemala`
  for quc on newer Windows), `ctype_name()` and the initial locales are named by the BCP-47
  name, in ASCII (`"nb-NO"`, or `"nb-NO.utf8"` for UTF-8). The CRT reads a narrow name with
  the calling thread's code page, so the name reported was known only in a thread of the same
  code page: with UTF-8 as the process's ANSI code page (the system setting "Beta: Use Unicode
  UTF-8 for worldwide language support", or a manifest's `activeCodePage`) the initial
  locales could not be built, and the name spelled in code page 1252, handed to a constructor
  on a `.utf8` thread, was taken by the CRT for an invalid parameter that ended the process.
  A locale whose `LC_CTYPE` has an EBCDIC code page (037, 500 and so on) is named in ASCII as
  well (`"English_United States.37"`, say), where the name used to come out as EBCDIC bytes
  that threw `io_error` when handed back.
- On Windows, a narrow name handed to `clocale_wrapper` with a byte sequence the calling
  thread's code page does not allow makes the constructor throw `io_error`, where the CRT used
  to take it for an invalid parameter and end the process. The name is widened on the way in
  as the CRT reads it (with the calling thread's code page, byte for byte under `"C"`) and used
  wide from then on, the per-category check of a composite name included.
- On Windows, a composite name in which one category's name runs to 131 characters or more,
  though the CRT takes it for that category alone (`"English_United States.1252,"` followed by a
  modifier of any length, say), builds a `clocale_wrapper`, where the CRT used to take it for an
  invalid parameter and end the process. With such a name in `LC_ALL` or the like, a program
  including IOv2's standard streams exited while resolving the initial locales. Each category's
  name in the composite name handed to the CRT now has its modifier taken off first; one still
  131 characters or more without it (no part of a name Windows has is longer than 38) throws
  `io_error`. Along with it, an empty name for the last category (`...;LC_TIME=`) means the
  user's default, as it does elsewhere in the name; it used to throw `io_error`.
- On macOS, `ctype_name()` of `"C"` and `"POSIX"` (and the wide standard streams' `code()`) no
  longer changes when the other one is built elsewhere, nor comes back as a half-written name
  such as `"COSIX"` or `"P"` under concurrency. In Apple's libc the two share one `LC_CTYPE`
  component, whose name each `newlocale` of the other rewrites, and that name is what
  `querylocale` reports: a `"C"` held while `"POSIX"` was built elsewhere reported `"POSIX"`, and
  with threads mixing the two (the library builds a `"C"` for every floating-point output) a
  half-written name could be read, which `clocale_wrapper` refused when handed back. The name is
  now settled at construction and kept by the wrapper. On macOS `querylocale` is no longer asked;
  the name is the one `newlocale` itself went by: the name given, or for `""` the environment's,
  by `LC_ALL`, `LC_CTYPE` and `LANG`. The names reported on glibc and Windows are unchanged.
  `clocale_wrapper`'s layout changes with it, and the standard stream objects live in the shared
  library, so a program built in shared-library mode against 2.0 has to be rebuilt (as "Changed"
  already requires).
- `copyable_mutex` locked in a `pthread_atfork` child handler registered before IOv2's no longer
  blocks forever when another thread held the lock at the fork. Such a handler runs before
  IOv2's, when the child had not yet been recognized, so the lock was not rebuilt; in
  header-only mode link order alone brings it about (a source file without IOv2 headers listed
  first, registering its handler in a static initializer), and a handler logging to an IOv2
  stream triggers it. When a multithreaded child forked while another of its threads was
  rebuilding a lock, such a handler in the grandchild got stuck too; that is fixed as well. IOv2
  now registers prepare and parent handlers too, and the child recognizes itself on its first
  lock: on Linux by a page of marks the kernel clears in the child (`MADV_WIPEONFORK`, Linux
  4.14 and later), elsewhere by its process id. Forking into another PID namespace can give
  the child its parent's process id (process 1 calling `unshare` and forking, say), which only
  the mark page tells apart; on a Linux kernel older than 4.14 that case is not covered. A lock
  costs one more load, and the first fork maps one more page; the fork record's layout changes
  in shared-library mode (where "Changed" already requires a rebuild).
- On Windows, building a `clocale_wrapper` or a `clocale_user`, or resolving the initial
  locales, throws `std::bad_alloc` when memory runs out, where it used to cause an access
  violation. Asking the CRT for the name of the thread's locale allocates too and returns a null
  pointer on failure, which two places used as a name, and one took for a name the CRT did not
  know, so that category of the initial locales quietly became `"C"`; and resolving the initial
  locales when the CRT set the user's default for some categories only could take the calling
  thread's locale for the default. Reading the environment likewise: a `wmain` program has the
  CRT build its narrow environment table on the first narrow read, and a failure there used to
  read a variable that was set as unset, quietly picking the wrong initial locale; it throws
  `std::bad_alloc` now.
- On Windows, `clocale_wrapper` takes a simple name only when the CRT sets all five categories
  from it, and throws `io_error` otherwise. The CRT reports success as soon as one category takes
  a name, leaving those that do not as the calling thread had them: on current Windows LC_CTYPE
  refuses 14 code pages that the other categories take, among them 10001, 50220 and 52936, so
  `".10001"` or `"English_United States.50220"` gave a mixed locale whose `LC_CTYPE` was the
  calling thread's (`ctype_name()` reporting `"C"`). A `clocale_user` whose switch takes only
  partly throws `io_error` as well, now also for a wrapper built from a composite name (only
  simple names were checked). An allocation failing inside the CRT sets a name partly in the
  same way; see the errno entry below. The CRT creating a locale object from a name does the same,
  returning it with a category missing and every name right, so that the ctype and other facets
  built their tables as in `"C"`; construction and copying now take the thread's locale once
  switched and checked. For a calling thread that was in per-thread mode already, putting it back
  after constructing, copying, resolving the initial locales or a failed switch throws
  `std::bad_alloc` when done in part only, where the call used to return and leave the thread
  on a mixed locale.
- An extraction from a stream no longer sets eofbit when the parse read past what it took, ran
  into the end of the input, and put the extra characters back. The stream still held
  characters, yet the next extraction was refused: `"EST5" >> get_time(&tm, "%Z")` tried
  `EST5EDT`, took `EST` and put the `'5'` back, and a following `>> n` failed. So did `%z`
  reading `"+08:"` (putting the `':'` back), and a multi-character thousands separator or
  decimal point only partly matched at the end of the input. `ichannel_iterator::putbackc` now
  withdraws the report that the end of the input was observed, as a stream's `putback()` and C's
  `ungetc` do. Nor is eofbit set any longer when a literal in the format reads the character put
  back and the format ends there: `"EST5"` with the format `"%Z5"` set eofbit and now does not,
  as when `get()` takes the last character after a `putback()`.
- On macOS, `clocale_wrapper` takes the name of a locale with an `LC_CTYPE` category alone,
  such as `"UTF-8"`: it sets `LC_CTYPE` only and leaves the other categories `"C"`, the same
  locale `""` builds under `LC_CTYPE=UTF-8`. It used to construct with
  `newlocale(LC_ALL_MASK, …)`, which rejects such a name, so with `LC_CTYPE=UTF-8` and `LANG`
  unset (common in macOS terminals and ssh sessions) the initial `LC_CTYPE` fell back to `"C"`,
  the wide standard streams started in ASCII, and writing a non-ASCII character set
  `cvtfailbit`; nor could the `"UTF-8"` that `code()` reported be handed back to
  `switch_code()`, as its docs say it can. glibc has no such locale and is not affected. A
  locale lacking a category or more sets `LC_CTYPE` alone as well (`la_LN.*` and
  `sr_RS.ISO8859-2`, which macOS ships, and a locale installed by hand with a category's file
  missing or unreadable); that happens only for a missing file (`ENOENT`), and when
  `newlocale` fails for any other reason, short of memory or of file descriptors say, it still
  throws `io_error` rather than quietly turning a complete locale into its `LC_CTYPE` alone.
- On macOS, `clocale_wrapper("C")` and `("POSIX")` build under a `PATH_LOCALE` of 980 bytes or
  more, where they threw `io_error` and formatting a number with a facet failed with them.
  Apple's `newlocale` looks for the locale directory for any name but a null one and fails on
  the long path; those two names are now handed to it as a null pointer, which looks for none.
- On Windows, the headers compile when a user's code includes `<windows.h>` before them
  without defining `NOMINMAX`. `<windows.h>` makes `min` and `max` function-like macros, which
  expanded spellings such as `std::min(…)` and `std::numeric_limits<T>::max()` in the headers;
  they are now written `(std::min)(…)` and `(std::numeric_limits<T>::max)()`. CI now compiles
  every public header after `<windows.h>`.
- `stamp_input_iterator` wrapping a bidirectional iterator takes its `iterator_concept` from
  the C++20 concept the wrapped iterator models (bidirectional or random access), and its
  value, difference and reference types from `std::iter_*_t`; the C++17 `iterator_category`
  is still the wrapped iterator's. It used to go by that category alone, so wrapping a view
  iterator returning by value (that of a `std::views::transform`, say, whose category is input)
  gave no bidirectional iterator: `timeio::get` failed `%EY` through it as through a
  single-pass stamp, and the numeric facets could not put back the characters of a
  punctuation that turned out not to be one. Wrapping a random access iterator that has the
  four relational operators but no `<=>`, it forwards those four instead of a `<=>`; a `<=>`
  deduced from the missing one made comparing two such stamps a compile error, and
  `timeio::get` did not compile with them.
- On Windows, an allocation failing inside the CRT throws `std::bad_alloc`, always. The UCRT
  sets errno to `ENOMEM` whenever one fails, while `setlocale` may then return null, set some
  categories only, or get every name right with a category's data missing, which the result
  alone does not tell; the backend used to guess from the result, and guessed wrong in places.
  Every `setlocale` now looks at errno:
  - Constructing or copying a `clocale_wrapper`, and `clocale_user`, sometimes threw `io_error`
    on an allocation failure, and a copy could come out unable ever to be copied in another
    thread. They throw `std::bad_alloc` now.
  - Resolving the initial locale (the user's default, when no `LC_ALL`, `LC_*` or `LANG` is
    set) could silently give `"C"`; it throws `std::bad_alloc` now.
  - A calling thread already in per-thread mode, put back after constructing, copying or
    resolving the initial locale, could silently be put back by the locale's BCP-47 spelling
    (`Japanese_Japan.932` becoming `ja`); not put back by its name, it now throws
    `std::bad_alloc`.
  - One allocation failure no longer makes every later `clocale_user` on the thread throw
    `io_error`: the "cannot be put back" answer an allocation failure gave was kept with the
    true ones, until others pushed it out.

  An allocation failing inside the Windows NLS functions (not on the UCRT's heap) leaves errno
  alone and still goes untold.
- The default, copy and move constructors of `copyable_mutex<TMutex>` are `noexcept` only if
  `TMutex`'s default constructor is. They always were, so a throwing `TMutex()` (`boost::mutex`
  out of resources, say) ended the process; the exception now reaches the caller. libc++ does
  not declare `std::recursive_mutex`'s default constructor `noexcept`, so on macOS these three
  of `copyable_mutex<std::recursive_mutex>` no longer are; moving and copying streams is not
  affected.
- `copyable_mutex<TMutex>` value-initializes its `TMutex` when constructed. One whose default
  constructor is trivial (a spin lock with a single integer member, say) started with whatever
  the memory held, and could look locked from the start. The standard mutexes are not affected.

### [2.0.0] - 2026-11-29

This release is about portability: beyond Linux, every layer builds and runs on
Windows (MSVC `cl` and clang-cl) and macOS (Apple clang), CI runs the whole test
suite on all three, and the shared-library mode works on all three as well. Where a
platform differs in a feature or a behaviour, the entry below and the interface's
documentation say so. Most entries under "Changed" and "Removed" are incompatible
with 1.x; go through them when upgrading.

#### Added

- **The device layer builds and runs on Windows and macOS**: MSVC `cl` and
  clang-cl (x64, x86) on Windows, Apple clang on macOS.
- **The common layer builds and runs on macOS and Windows**: on macOS
  `clocale_wrapper::name()` gets the name from `querylocale`, which differs from glibc in
  two ways: `"POSIX"` comes back as `"POSIX"`, not normalized to `"C"`; and the `"UTF-8"`
  a wrapper built from `""` gets under `LC_CTYPE=UTF-8` has an `LC_CTYPE` category alone,
  so it cannot build a `clocale_wrapper` again. On Windows the wrapper holds a UCRT
  `_locale_t`, names are spelled the CRT's way (`"English_United States.1252"`, say) and
  `"POSIX"` is not one; for the few locales the CRT reports by a name it cannot read back
  (`"quc"` as `"K'iche'_Guatemala.1252"`) the wrapper keeps the name it was built from.
  `clocale_user` puts the thread in per-thread locale mode and calls
  `setlocale`, which affects that thread alone, and restores the mode along with the
  locale.
- `IOV2_NO_UNIQUE_ADDRESS`: a portable spelling of `[[no_unique_address]]`. The
  MSVC ABI ignores the standard spelling and honours only
  `[[msvc::no_unique_address]]`.
- `std_input_device::stdio_mode()`: switches how stdin is read. The default fd
  mode reads fd 0 directly as before; stdio mode `fread`s under the lock of
  `stdin`'s `FILE`, sharing its buffer with C stdio, and takes EOF from the
  `FILE`'s sticky flag.
- `std_input_device::dunget()`: hands bytes back to C stdio, either all of them,
  returning `true`, or none, returning `false`. Only stdio mode can succeed: on
  POSIX the bytes go back one by one through `ungetc`; on Windows it always
  refuses (the UCRT's `ungetc` may overwrite an unread byte and still report
  success when it has no room). The bytes come either as a pointer and a length
  or as a pair of bidirectional iterators.
- `runtime_cvt::target<T>()`: a pointer to the outermost converter of the
  pipeline when its type is exactly `T`, a null pointer otherwise, much like
  `std::function::target`; a `T` with the wrong device or internal character
  type is a compile error. Channels such as `ichannel` forward it as
  `cvt_target<T>()`.
- `hand_back(f)` on input channels: offers the characters peeked or put back but
  not yet consumed to `f`, in stream order and without copying; the read buffer
  is cleared when `f` returns `true` and left as it is when `f` returns `false`
  or throws.
- The constructors of `ios_base` and `ios_state` accept an external object lock
  (null by default, meaning the stream's own), so that streams over a shared
  resource can share one `io_mutex()`. A stream copied or moved from another uses
  its own lock, and assignment leaves each side with the lock it had.
- `is_specialization_of<T, TTemplate>` and the matching concept
  `specialization_of<T, TTemplate>`: whether `T` is a specialization of class
  template `TTemplate`. `TTemplate`'s parameters may be constrained but must be
  type parameters; cv-qualifiers and references are not stripped, and derived
  classes do not count.
- Concept `unordered_key<T>`: `T` is equality comparable and hashable with
  `std::hash<T>`, i.e. usable as an unordered container's key under the default
  hasher and key-equality predicate. Copyability is not required.
- A CMake package: once installed, `find_package(IOv2)` works, and both modes link
  the target `IOv2::iov2`, which brings the include path, C++23 and the required
  macro, and in shared mode `libiov2` as well. The variable `IOv2_SHARED` reports
  which kind of installation was found.
- `code_cvt_creator<char8_t, wchar_t>` on Windows: UTF-8 to and from 16-bit `wchar_t`
  (UTF-16), a character outside the BMP read and written as a surrogate pair. When a
  call boundary splits a pair, the converter holds half of it: reading one unit at a
  time hands over the high surrogate first, and a `put` that ends in a high surrogate
  waits for the low one from the next `put`; closing the stream with a high surrogate
  still unpaired reports an error. UTF-8 is judged as for `char32_t`; a lone surrogate
  cannot be encoded. Still not provided on macOS.
- `wchar_t_is_utf16`: whether this platform's `wchar_t` is a UTF-16 code unit (true
  on Windows).
- **The `ctype` facet builds and runs on Windows and macOS.** Windows differs from
  glibc in two ways: wide-character classification does not depend on the locale but
  follows Unicode properties (as in the UCRT, the MSVC STL and libc++, all because
  `GetStringTypeW` takes no locale), so `L'ä'` is a letter even in `"C"`; and `wchar_t`
  is UTF-16, so a lone surrogate belongs to no class and keeps its case. Wide case
  mapping goes through `LCMapStringEx`, by Unicode with linguistic rules, agreeing with
  glibc (`µ` -> `Μ`, Turkish `i` -> `İ`); not through the UCRT's `_towupper_l`, which
  maps characters below 256 wrongly under a code-page locale (`ÿ` -> U+009F under 1252,
  say). `"C"` maps ASCII only.
- **The `collate` facet builds and runs on Windows and macOS**; `collate<char32_t>` is
  still provided only where `wchar_t` is UTF-32 (glibc). No platform switches the
  thread's locale any more: the facet calls functions that take a locale argument.
  Windows calls `CompareStringEx` and `LCMapStringEx` directly, with one set of rules
  for comparison and keys; not the UCRT's `_strcoll_l`/`_strxfrm_l`, which disagree on
  punctuation (under de-DE `"co-op"` is less than `"coat"` but its key is greater).
  Punctuation is ignored at the first level, as on glibc. Narrow strings are read in
  the code page of `LC_COLLATE`; `"C"` compares by code unit, so for wide strings a
  character outside the BMP sorts before U+E000-U+FFFF. On Windows and macOS,
  `compare` and `transform` throw `io_error` on a narrow string holding a byte sequence
  invalid in the locale's encoding; glibc does not report one. `collate<char8_t>` tells
  a UTF-8 locale by its encoding name (on Windows, the code page of `LC_COLLATE`)
  rather than probing `mbrtoc32`, which the UCRT decodes as UTF-8 whatever the locale
  and macOS does not have.
- **The `numeric` facet builds and runs on Windows and macOS**; `numeric<char32_t>` is
  still provided only where `wchar_t` is UTF-32 (glibc). The boolean names come from a
  different place on each platform: glibc's `YESSTR`/`NOSTR` as before; on macOS the
  first item of `YESSTR`/`NOSTR`, which there are colon-separated lists of answers
  (`"ja:j:JA:J:yes:y:YES:Y"` for de_DE), a locale without the data getting the C
  locale's `"yes"`/`"no"`; Windows has no such data, so always `"true"`/`"false"`. On
  Windows the wide decimal point and thousands separator are the UCRT's
  `_W_decimal_point` and `_W_thousands_sep`, untouched by the code page (the narrow
  thousands separator of `French_France.1252` is a stand-in `0xA0`, the wide one
  U+202F). `numeric<char8_t>` no longer goes through `numeric_conf<char32_t>`: a UTF-8
  locale takes the narrow configuration's bytes as they are, any other goes through
  `wchar_t`; macOS's `wchar_t` is not Unicode under a non-UTF-8 locale, so on macOS
  constructing for one throws `io_error`.
- **The `monetary` facet builds and runs on Windows and macOS**; `monetary<char32_t>`
  is still provided on glibc only. Where the data comes from, and how it differs:
  - The UCRT's `lconv` has no international format flags; the national ones stand in
    (as in libc++), the international fractional digits still coming from
    `int_frac_digits`: en-US's international format is `USD1,234.56`, and
    `(USD1,234.56)` when negative. The flags are the ones the UCRT works out from NLS,
    which loses something: NLS's negative formats `$ -1.1` and `1.1- $` come through as
    a `sep_by_space` of 1 rather than 2, so nl-NL's negative amounts are written
    `€- 1.234,56`. The wide currency symbols, signs and separators are the UCRT's `_W_`
    fields, untouched by the code page.
  - macOS sets the international format flags to the national ones, so en_US's
    international format is `USD1,234.56` (glibc's is `USD 1,234.56`).
  - `monetary<char8_t>` no longer goes through `monetary_conf<char32_t>`, which exists
    on glibc only: a UTF-8 locale takes the narrow configuration's bytes as they are,
    any other goes through `wchar_t`; on macOS constructing for a non-UTF-8 locale
    throws `io_error`, as with `numeric<char8_t>`.
- `clocale_wrapper::is_utf8()`: whether the locale's narrow encoding (`LC_CTYPE`) is UTF-8.
  On POSIX that is `nl_langinfo_l(CODESET, …)`; on Windows, whether the code page is 65001.
- **messages works on Windows and macOS**. By character type:
  - `char8_t`, `char32_t`: on all three platforms, with nothing to do with a locale.
  - `wchar_t`: UTF-32 on Linux; UTF-16 on Windows, a character outside the BMP becoming a
    surrogate pair. macOS's `wchar_t` is a Unicode code point under a UTF-8 locale only, so
    on macOS `messages_conf<wchar_t>` takes a locale name as `messages_conf<char>` does,
    serves UTF-8 locales only, and throws `io_error` for any other.
  - `char`: a UTF-8 locale takes the `.mo` bytes as they are; any other is reached through a
    Unicode `wchar_t` (Linux, Windows, e.g. Windows' code page 936). On macOS only UTF-8
    locales are served, and any other throws `io_error`.
  - `locale::involve_msg` takes the overload with `cvt` for macOS's `wchar_t`. Code using the
    default arguments reads the same on all three platforms; giving `throw_if_fail` by
    position fails to compile for `wchar_t` on macOS.
  - `.mo` files are read with 64-bit file positioning, so any offset can be reached on
    Windows too, where `long` is 32-bit.
  - `messages::translate` gains a `const CharT*` overload returning by value: a literal
    reaches the three existing `basic_string` overloads through a user-defined conversion,
    and MSVC finds them ambiguous (gcc and clang pick the rvalue one). `translate(nullptr)`
    still fails to compile.
- **messages on Windows and macOS picks a translation by the system's language
  preference**: with `lang` empty and none of `LC_ALL`, `LC_MESSAGES` and `LANG` set, the
  environment is followed by the system's user language preference, tried in turn --
  Windows' UI language list (`GetUserPreferredUILanguages`), macOS's preferred languages
  (`CFLocaleCopyPreferredLanguages`). Each name the system gives becomes two candidates:
  `zh-CN` and `zh-Hans-CN` both give `zh_CN`, `zh`. Once any of the three is set the system
  is not asked: a language set explicitly is not swapped for another when it has no
  catalogue, as in gettext. Linux has no source besides the environment and is unchanged.
  - macOS therefore links `-framework CoreFoundation`: the CMake target `IOv2::iov2` and
    the pkg-config files carry it; a user of the headers alone, without CMake or
    pkg-config, adds it themselves.
- `IOV2_HAS_CHRONO_TZDB` (`<IOv2/common/defs.h>`): whether the standard library's `<chrono>`
  has a time-zone database, always `0` or `1`. It follows the standard library: libc++ needs
  the database built in and the experimental library enabled (`-fexperimental-library`), and
  Apple's libc++ (Xcode 26) has none; libstdc++ and the MSVC STL are judged by
  `__cpp_lib_chrono`. Defining it as `0` before including IOv2 has the database treated as
  absent.
- **The `timeio` facet builds and runs on Windows and macOS**; `timeio<char32_t>` is still
  provided on glibc only. `timeio<char8_t>` no longer goes through `timeio_conf<char32_t>`, which
  exists on glibc only: the C locale and UTF-8 locales take the narrow configuration's bytes as
  they are, any other goes through `wchar_t`; on macOS constructing for a non-UTF-8 locale throws
  `io_error`, as with `numeric<char8_t>`. On Windows:
  - The data comes from NLS (`GetLocaleInfoEx`, by `LC_TIME`'s locale name), the UCRT's own
    source. The wide configurations take NLS's UTF-16 strings as they are; the narrow strings are
    converted by `LC_TIME`'s code page, which is what the UCRT's narrow data is.
  - `%x`, `%X` and `%c` come from NLS's short date and time formats (`%c` the two joined by a
    space), its picture formats translated into specifiers. The unpadded tokens are written
    padded too: en-US's `%x` is `03/05/2026` (the UCRT's `3/5/2026`), and reading accepts either.
    A format with an era (`gg`) or any other token that cannot be translated falls back to the C
    locale's as a whole.
  - `%r` takes the time format only where it is a 12-hour one, and is `"%I:%M:%S %p"` otherwise;
    the UCRT's `%r` copies the time format, so de-DE's is 24-hour.
  - Month names are nominative, as the UCRT's `%B`; glibc's and macOS's are genitive. Russian
    `"%d %B %Y"` is therefore `"5 Март 2026"` on Windows.
  - Gregorian only: a locale whose default calendar is not (th-TH's Buddhist, fa-IR's Persian and
    others) is still written in the Gregorian calendar, unlike the UCRT's `%x`. There are no eras
    or alternative digits; the `%E`- and `%O`-modified specifiers fall back to their unmodified
    meanings.
  - The abbreviations `%Z` knows come from the MSVC STL's time-zone database, which ICU gives in
    its default locale: Berlin is `GMT+1` under en-US and `MEZ` under de-DE. What a process writes
    it reads back; between machines with different display languages it may not. An abbreviation
    that is not ASCII is left out. Where the database cannot be loaded at run time (no `icu.dll`
    on the system, say), `%Z` knows `UNKNOWN` and `UTC` alone, as without a database, so the
    `UTC` a `sys_time` writes still reads back.
  - The UCRT's `std::tm` has neither `tm_gmtoff` nor `tm_zone`, so `%z` and `%Z` degrade to
    literals as the `timeio` entry under Changed describes.

  On macOS:
  - There is no time-zone database, so `IOV2_HAS_CHRONO_TZDB` is `0`, and `%Z` and the rest
    behave as the `timeio` entry under Changed describes.
  - Locales carry no eras or alternative digits (`ERA`, `ALT_DIGITS` and the three era formats
    are empty strings): the `%E`- and `%O`-modified specifiers fall back to their unmodified
    meanings as POSIX says, and the plain formats stand in for the era ones.
  - Padding flags in a locale's format strings are dropped as before, and macOS's use more of
    them: ja_JP's `%c` is `%a %_m/%e %T %Y`, which IOv2 writes as `%a %m/%e %T %Y`, the month
    zero-padded.
- **`locale` builds and runs on Windows and macOS**; `locale<char32_t>` is provided on glibc
  only: elsewhere there are no `char32_t` facet configurations, and constructing one is a
  compile-time error whose message says so. The initial locales (a default-constructed
  `locale`, `initial_locale_name`) still read `LC_ALL`, `LC_<category>` and `LANG` in that
  order; where none is set they take the native environment's default, what
  `setlocale(category, "")` gives without those variables: `"C"` on glibc and macOS as before,
  and on Windows the user's default locale with the system's ANSI code page
  (`"Chinese (Simplified)_China.936"`, say), as the MSVC STL's `std::locale("")` does. The UCRT
  itself reads none of these variables; IOv2 reads them first, in the order messages picks its
  language in. A name a variable gives that cannot be instantiated still falls back to `"C"`.
- **The io layer builds and runs on Windows and macOS**: the streams, the channels, the
  manipulators, the inserters and extractors, and the eight standard stream objects (`cout`,
  `cin` and the rest). char32_t streams are provided on glibc only (there are no char32_t facet
  configurations; see the `locale` entry above). Where the output differs from glibc's, the
  platform's C library decides: `hexfloat` gets as many digits as the C library's `%a` gives,
  and the UCRT always writes all thirteen (`40.0` is `0x1.4000000000000p+5`, glibc's
  `0x1.4p+5`); whether a negative NaN shows its sign is the C library's too (Apple's libc writes
  `nan`); on clang-cl `istream_type` and `ostream_type` cannot reject a type carrying two
  `ios_base` subobjects (MSVC-compatible mode takes a conversion to an ambiguous base as valid),
  so such a type fails only where it is used; on macOS the `wchar_t` a wide stream reads or
  writes under an encoding other than UTF-8 is the character's code in that encoding, not its
  Unicode code point. The standard streams on Windows:
  - They keep the CRT's translation mode of fds 0/1/2; this library does not call `_setmode`.
    In the default text mode a read turns `\r\n` into `\n` and takes 0x1A as end of file, and
    a write turns `\n` into `\r\n`, as C stdio and the MSVC STL do.
  - The wide streams encode by the initial `LC_CTYPE` (with no locale variable set, the system's
    ANSI code page) while a console shows bytes in its own code page (the OEM code page by
    default); where the two differ, characters beyond ASCII show wrongly on the console, and
    redirected output is unaffected. See `objects.h`.
  - Synchronized, what a stream peeked at or had put back cannot go back to C stdio (the
    UCRT's stdin takes no pushback). It stays in the stream's own buffer: out of C stdio's
    sight, read next by the stream, no byte lost.
  - `switch_code("")` takes the user's default locale and reads no environment variable.
- **Shared-library mode works on Windows and macOS**: on Windows the install has `iov2.dll`
  and the import library `iov2.lib`, consumed through the CMake package; on macOS
  `libiov2.dylib` (install name `@rpath/libiov2.1.dylib`, so consumers need an rpath),
  consumed through pkg-config or the CMake package. On Windows:
  - Every module must use the dynamic CRT (`/MD`, or `/MDd` for Debug), in the library's
    configuration. Including the headers in shared mode under `/MT` is a compile error, and a
    configuration that does not match the import library fails to link (the pin function is
    named after the CRT: `pin_module_of_md` / `pin_module_of_mdd`).
  - The Debug library has a `d` suffix (`iov2d.dll`, `iov2d.lib`), so it can share a prefix
    with the Release one; the CMake package picks by the consumer's configuration.
  - Consumer modules are pinned through `GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN)`,
    so `FreeLibrary` does not unload them, as `dlclose` does not on ELF / Mach-O.

  Outside Windows the library is built with `-fvisibility-ms-compat` (it was
  `-fvisibility=hidden`): functions and variables stay hidden, types no longer are. libc++
  compares a hidden type's `type_info` by address alone, so on macOS every facet lookup and
  `dynamic_cast` between the library and a consumer failed. A consumer module that hides its
  symbols should switch to it as well; on macOS it must.

#### Changed

- The messages directory is a `std::filesystem::path`: `base_ft<messages>::bind_text_domain`
  takes one, `get_dirname` returns one, and so is the `dirname` parameter of every
  `messages_conf` constructor. Literals and `std::string`s still go in as they are; code
  that keeps what `get_dirname` returns has to change its type. `.mo` files are opened
  through `file_device`'s open function, so non-ASCII paths work on Windows.
- The default messages directory is the platform's: still `/usr/share/locale` on a glibc
  system, and none on macOS and Windows, where a text domain bound to no directory has no
  translations. Binding an empty path means no translations as well; an empty dirname used
  to make a relative path, looked up under the current working directory.
- The `throw_if_fail` of every `messages_conf` constructor and of `locale::involve_msg`
  takes only a `bool`. A directory written as a string literal, as in
  `messages_conf<char8_t>("app", "zh_CN", "/opt/app/locale")`, used to turn into `true`
  with the directory lost; it now picks the overload with `dirname`. A string written
  there by mistake in `involve_msg` (an encoding name, as the `char` overload takes one)
  is now a compile error. Passing an `int` or another type no longer compiles.
- `messages<char>` in a UTF-8 locale takes the `.mo` bytes as they are, no longer through
  `wchar_t` and no longer checked: a catalogue with invalid UTF-8 used to fail to load for
  `char` as a whole, and now loads, as it does for `messages<char8_t>`.
- A standard input stream synchronized with C stdio (the default mode of `cin`
  and `wcin`) reads through `stdin`'s `FILE`, sharing its buffer with C stdio:
  bytes `getchar()`, `scanf()` and the like have read ahead into the `FILE` are
  there for the stream to read on. The device used to read fd 0 directly, so on a
  terminal the whole line one `getchar()` took was invisible to the stream. Two
  behaviour changes come with it: once EOF is reached the `FILE`'s EOF flag is
  sticky, so after `clear()` later input is still not read, and `reset()` now
  calls `clearerr(stdin)` for that; and bytes the stream leaves unread when
  synchronized wait in the `FILE` buffer rather than on the fd. Unsynchronized
  mode is unchanged.
- A synchronized `wcin` that rolls back bytes it has not decoded (half a
  multibyte character at the end of the input, say) hands them back to C stdio
  through `dunget()`, so `getchar()` and the like read them next; they used to
  stay in the stream's buffer, out of C stdio's sight. With that, `reset()` can
  no longer drop a half character at the end: it is C stdio's now, and C stdio
  has to take it. Where the device refuses (unsynchronized, or Windows) nothing
  changes.
- `stdin_root_cvt` is no longer a template and no longer derives from
  `root_cvt`: it is a stateless handle constructed without arguments, the device,
  the buffer and the synchronization flag living in one shared object, and it has
  its own `cvt_reader` specialization. Code that writes
  `stdin_root_cvt<std_input_device>{dev, synced}` writes `stdin_root_cvt{}`
  instead, and sets the synchronization through `adjust(stdin_sync{...})`.
- `cin` and `wcin` share one object lock: they read the same fd 0, so an
  operation on one waits for an operation under way on the other, and two threads
  using them no longer interleave. The lock is recursive, so one thread using the
  other stream inside an operation does not deadlock itself; but thread A writing
  `wcout` inside an extraction on `cin` while thread B reads `wcin` inside an
  insertion on `wcout` deadlocks, each waiting for the other.
- `cin` and `wcin` share their input buffer and synchronization: unsynchronized,
  bytes one stream read ahead are there for the other to read on, where it used
  to be unpredictable which stream a stretch of input went to; switching
  `sync_with_stdio()` on either switches both, and `synced_with_stdio()` always
  agrees. With that, bytes read ahead that `reset()` or the automatic recovery of
  `wcin`'s converter drops are dropped for both.
- When a read operation ends, `cin` and `wcin` hand the characters they peeked at
  or had put back to the layer below: the delimiter `cin >> n` looked at and the
  characters of `peek()` and `putback()` are there for `getchar()` and the like and
  for the other stream to read next; they used to stay in the stream's own read
  buffer, out of everyone else's sight. `wcin`'s characters go back encoded into
  bytes again, so an encoding with several byte forms for one character may come
  back in another form, and after a `switch_code()` the bytes decode by the new
  encoding. With that, a synchronized `reset()` can no longer drop a peeked
  character, as it is C stdio's now. Where the `FILE` does not take them
  (unsynchronized, on Windows, or with bytes still in the byte buffer) the bytes go
  into the shared byte buffer, out of C stdio's sight. Handing back is best effort:
  a failure is not reported, and the characters stay in the read buffer for this
  stream to read first.
- `stdin_api` and `stdout_api` drop the constructor taking a converter creator: they
  settle the converter pipeline themselves by character type, with no layer on `char`
  streams and `code_cvt_stdio` on `wchar_t` streams.
- `file_device`'s constructor and `try_open` take a `std::filesystem::path`, so
  the path's encoding follows the type passed in: a `char` string is in the
  platform's native narrow encoding (the ANSI code page on Windows, as with
  `fopen`), a `char8_t` string is UTF-8, and a `wchar_t` string is UTF-16 on
  Windows. Code passing a `std::string` or a string literal is unaffected; a
  user type that only converts implicitly to `std::string` can no longer be
  passed as is.
- `file_device` opens files in binary on every platform; on Windows too there is
  no translation between `\r\n` and `\n`. Where Windows text-mode newlines are
  wanted, stack a `newline_cvt` (see "Added" above).
- A converter's `get_main()` and `put_main()` no longer take a `cvt_reader` or
  `cvt_writer`: the signatures are now `get_main(internal_type*, size_t)` and
  `put_main(const internal_type*, size_t)`, and the functions get what they need
  from `kernel_reader()` and `kernel_writer()`. Custom converters have to follow.
- `abs_cvt` drops the protected `kernel_put()` for `kernel_writer()`, which gives a
  `cvt_writer` on the layer below. A custom converter writing the layer below outside
  `put_main()` (in `bos_impl()`, `flush_impl()`, or when closing the stream) uses
  `reset(n)` and `put_buf(n)` and then calls `commit()` itself; `put_main()` need not
  call `commit()`. `kernel_reader()` and `kernel_writer()` throw `cvt_error` in the
  wrong direction. `cvt_writer` keeps no state any more and takes a reference to the
  staged length at construction; `reset()` only makes sure the buffer is at least that
  large and no longer drops staged data; `commit()` empties what is staged whether or
  not it succeeds. On a root converter the limit of one `put_buf()` is now the size of
  the root's buffer rather than what `reset()` was given.
- `abs_cvt` drops the protected `kernel_get()` for `kernel_reader()`, which gives a
  `cvt_reader` on the layer below: the former skips unconsumed bytes of the read
  area with only an `assert` to stop it. A custom converter reading the layer below
  outside `get_main()` uses `kernel_reader().get_buf<true>(n)`, after `reset(n)` to
  make the buffer large enough. With that, `zlib_cvt` and `chacha20_cvt` keep reading
  a stream header from a device that reads short, and an incomplete header throws
  `cvt_error`. `cvt_reader::get_buf<true>` on a `mem_device` now throws `cvt_error`
  too when input runs out, like every other reader, where it threw `device_error`.
- `abs_cvt` no longer switches direction in the BOS phase (after `bos()`, before
  `main_cont_beg()`): an explicit `switch_to_get()` / `switch_to_put()`, or a `get()` /
  `put()` against the direction `bos()` settled on, throws `cvt_error` and does not taint
  the converter. A reverse `put()` used to hand raw bytes to the layer below, where
  `root_cvt` switched on its own and wrote at the stream origin, leaving the two layers
  disagreeing on the direction. Switching after `main_cont_beg()` is unchanged; `root_cvt`
  itself reads and writes no header and is not restricted.
- `lru_cache` is now constrained by `unordered_key TK`, `std::copy_constructible TK`
  and `std::copy_constructible TV`, and `prefix_tree` by `unordered_key CharT` and
  `std::equality_comparable TValue` (formerly in-class `static_assert`s). The hash
  requirement is stricter than before: `std::hash<T>` must be callable with a
  `const T&` and yield something convertible to `std::size_t`, not merely be
  constructible.
- `copyable_atomic`'s default and value constructors are merged into one
  `constexpr` constructor.
- Packaging is now the root CMake project's job: `cmake -S . -B build/pkg` then
  `cmake --install`, and for the shared library add `-DIOV2_BUILD_SHARED=ON` and run
  `cmake --build` first; uninstall with `cmake --build <build dir> --target uninstall`.
  The installed layout is unchanged (`include/IOv2/`, `share/licenses/IOv2/`, the
  `.pc` files), with three differences: the library directory follows GNUInstallDirs
  (e.g. `lib64`), pass `-DCMAKE_INSTALL_LIBDIR=lib` where needed; `libiov2.so` has the
  soname `libiov2.so.<major>`; and uninstall removes only what was installed, keeping
  an IOv2 directory that holds other files. In this release the soname is
  `libiov2.so.2` (`libiov2.2.dylib` on macOS), and the CMake package matches on the
  major version.
- The `code_cvt` encoding kernels' (`codecvt_kernel`) `out_helper` takes a run of
  characters, `(from, from_end, to, to_end)`, encodes as many as fit and advances
  both pointers; the single-character version is gone. Running out of room no
  longer returns `false` but stops and returns `true`; `false` means only a
  character that cannot be encoded. `in_helper` returns `bool`, and the number of
  characters written is how far `to` advanced. A kernel also provides
  `has_pending_get()`: whether it holds back a character it decoded but had no room to
  hand over. Custom kernels have to follow.
- On Windows, `code_cvt_creator<char, wchar_t>` under a UTF-8 locale (code page 65001)
  reads and writes characters outside the BMP, as surrogate pairs, the same as
  `code_cvt_creator<char8_t, wchar_t>`. The UCRT's `mbrtowc` used to turn them silently
  into U+FFFD and `wcrtomb_s` rejected surrogate pairs. Under such a locale UTF-8 is now
  judged strictly per RFC 3629 (overlong forms and encoded surrogates are invalid), and
  converting no longer switches the thread's locale. Other code pages still go through
  the UCRT, invalid sequences included: under a double-byte code page (936, say) a lead
  byte and whatever byte follows it -- a newline too -- decode as `?`, without an error.
- The `monetary` facet builds its formats as the C standard (C11 7.11.2.1) defines
  them, which changes its output on Linux:
  - The international symbol is the three-letter code of `int_curr_symbol` alone; the
    fourth character, the separator, is no longer written with it, and
    `int_*_sep_by_space` decides the separating. `curr_symbol_int()` becomes `"USD"`
    instead of `"USD "`; en_US's international format goes from `USD  1,234.56` (two
    spaces) to `USD 1,234.56`, de_DE's from `1.234,56 EUR ` to `1.234,56 EUR`, and
    zh_CN's from `CNY 1,234.56` to `CNY1,234.56`.
  - A `sep_by_space` of 2 puts the space next to the sign string; it used to be taken
    for 1. Negative amounts in nl_NL, da_DK, th_TH and others go from `€- 1.234,56` to
    `€ -1.234,56`. A value outside 0–2 now gets the default format.
  - A pattern's `space` is written only with something actually written on both sides
    of it: without `showbase` the space beside the currency symbol goes with the symbol
    (de_DE's `-1.234,56 ` becomes `-1.234,56`), and so does the space beside an empty
    sign string at an end of the field. `get` in turn requires the space only where
    `put` is bound to have written it.
  - A locale whose positive and negative formats are laid out differently (nn_NO,
    vi_VN; with the previous item, also the national formats of uk_UA and kk_KZ) still
    does not read back a positive amount it wrote with `showbase`: `get` parses by the
    negative format alone, as the standard says.
- **Breaking**: the decimal point and thousands separator of `numeric` and `monetary`
  are strings, and may be several characters long. `decimal_point()` and
  `thousands_sep()` of `numeric_conf`, `monetary_conf` (every character type) and the two
  facets return `const std::basic_string<CharT>&`; a custom configuration that overrides
  the two virtual functions has to change their signatures. An empty thousands separator
  means no grouping (it used to be `CharT('\0')`); the decimal point must not be empty,
  or constructing the facet throws `io_error`; where the two cannot be told apart (one a
  prefix of the other, equality included) there is no grouping.
  - Narrow and `char8_t` configurations no longer drop a multibyte separator: under
    UTF-8 locales the U+202F of fr_FR, ru_RU, pl_PL and others and de_CH's U+2019 are
    written and read, so numbers and amounts go from ungrouped (`1234567`) to grouped
    (`1 234 567`); the U+066B decimal point of fa_IR, ps_AF and others is no longer
    replaced by `'.'`. On Windows, `numeric_conf<char8_t>` no longer turns de-CH's U+2019
    into `','` and switches grouping off.
  - Input is compared with the separators character by character, and what was read on
    trial is put back if it does not match, the number ending there as usual: with
    U+202F as the separator, `100€` reads as 100 and leaves the `€` in the stream; an
    integer stops in front of a decimal point and leaves all of it in the stream, also
    where the point and the separator share a first byte (U+066B/U+066C). Putting back
    works for bidirectional iterators and IOv2's `ichannel_iterator`; on any other input
    iterator the characters read are lost.
- `timeio` no longer needs a time-zone database in the standard library. When
  `IOV2_HAS_CHRONO_TZDB` is `0`:
  - The interfaces that take a `std::chrono::time_zone` or a `zoned_time` are not provided:
    `put(zoned_time)`, and `time_parse_context`'s `set_hint(const time_zone*)`,
    `convert_to(const time_zone*&)` and `convert_to(zoned_time&)`.
  - `%Z` recognizes only `UNKNOWN` and `UTC` (which is what a `sys_time`'s `%Z` writes); a
    parsed `UTC` takes precedence over the offset fallback in `convert_to(sys_time&)`.
  - A `std::tm`'s `%Z` degrades to a literal as a specifier the value cannot supply, and
    `get_time` parses at the offset tier to match: the abbreviation in `tm_zone` could be
    written but not read back.

  With a database the behaviour is unchanged. macOS (Apple's libc++) is a platform without
  one.
- `timeio` detects `std::tm`'s `tm_gmtoff` and `tm_zone` member by member: where `std::tm`
  has neither (the Windows UCRT), `%z` and `%Z` degrade to literals as specifiers the value
  cannot supply, and where it has `tm_gmtoff` alone only `%Z` does. Such platforms used to
  fail to compile.

#### Removed

- `file_open_flag::binary`: files always open in binary (see "Changed" above), so
  the flag means nothing any more; drop it.
- `is_iochannel`, `is_ichannel`, `is_ochannel`, `is_ichannel_iterator`,
  `is_ochannel_iterator`, `is_stamp_input_iterator_v`, `is_mem_device` and
  `cpt_cvt_pipe_creator`: use `is_specialization_of` / `specialization_of` instead,
  e.g. `is_mem_device<T>` becomes `specialization_of<T, mem_device>`.
- The root `Makefile` (`make shared` / `install` / `install-shared` / `uninstall`):
  use the root CMake project instead, see *Changed* above.
- Botan 2 support: `chacha20_cvt` and `hash_cvt` now require Botan 3 (`pkg-config botan-3`),
  and the documentation and tests have moved with them. The headers themselves are
  unchanged and still compile against Botan 2 today, but that is no longer tested, and
  later changes may use interfaces only Botan 3 has.

#### Fixed

- A read-write `file_device` seeks once when switching between reading and
  writing, as C requires of a stream used both ways. It used to rely on glibc
  tolerating the omission; on the MSVC CRT the write failed.
- `file_device::close()` checks `fclose()`'s result: a close can fail on its
  own after a successful flush (EIO from close(2), say), and that failure,
  which the deleter used to discard silently, now throws `device_error`. When
  both fail, the earlier flush failure is the one reported; either way the
  file is closed. The destructor is unchanged.
- `mem_device`'s constraint now also requires `Traits::char_type` and the
  allocator's `value_type` to be `CharT` (as `std::basic_string` does), so a
  wrong combination is rejected at the user's code rather than inside
  `<string>`. Valid code is unaffected.
- `zlib_cvt` can sit on a read-only device (such as `ifile_device`): two
  write-path calls were not branched on the device's capability, so that
  combination did not compile.
- The text-domain table's lock (`bind_text_domain`, `get_dirname`) and the tie-graph
  lock (`tie_graph_mutex()`) are no longer destroyed at exit, like the standard stream
  objects and the text-domain table itself. They were ordinary statics: on Apple
  platforms libc++'s destructors destroyed the pthread mutexes, and a thread still
  running after `main` returned got EINVAL when it locked one, thrown as
  `std::system_error`. Under libstdc++, and libc++ on glibc, the `std::mutex`
  destructor does nothing, so it made no difference there.
- In shared-library mode the text-domain table (with its lock) and the `xalloc()`
  counter are one per process, defined and exported by `libiov2`. They were inline
  variables in the headers, left to the dynamic linker to merge across modules, and a
  module built with `-fvisibility=hidden` takes no part in that merging and had its
  own: a domain a plugin bound with `bind_text_domain` did not exist for the main
  program, and the plugin's `xalloc()` started again from 0, handing out indices the
  main program already had. The time-zone trie that parsing `%Z` uses is likewise built
  once, by the library as it loads, instead of once per module.
- Comment corrections: `locale` copy assignment is not two-phase locking; the
  writer sharing stderr with `cerr` is `fprintf(stderr, ...)`, not `printf`;
  the `tm_gmtoff` / `tm_zone` probes are a compile error, not a degradation to
  literals, on a platform lacking those members; `reset()` does not discard
  the rest of a line, use `clear()` followed by `ignore()`; a failed converter
  `put` does not undo output already handed to the layer below and may leave a
  truncated prefix; the `abs_cvt` hook list now includes `is_eof_impl()` and is
  no longer hidden in the Chinese documentation; when `messages` picks a
  language from the environment, names are used verbatim as directory names,
  without gettext's fallback to shorter names.

### [1.0.2] - 2026-10-26

#### Changed

- `std_stream_common_operators`, the common-operations base of the standard streams, no
  longer has protected `detach` / `attach` overloads (nothing ever called them). A qualified
  call on a standard stream, such as `cout.IOv2::std_stream_common_operators::detach()`, still
  does not compile; the public version's `requires (!is_std)` now refuses it. The public
  interface is unchanged.

### [1.0.1] - 2026-10-23

#### Changed

- **A tie is now chained**: after `a.tie(&b); b.tie(&c);`, an I/O on `a` flushes `c` and
  then `b`; before, it flushed `b` only. Each link is still best-effort and never blocks. The
  exit hook of the standard output streams flushes along the chain too. Accordingly, **every**
  stream on a tie chain, not just the direct target, must outlive every stream whose chain
  passes through it; a stream on a standard stream's tie chain must outlive the exit hook, or
  the tie must be undone first.

### [1.0.0] - 2026-10-13

First stable release. From here on the public interface follows Semantic
Versioning: breaking changes come only with a major version bump.

#### Components

- **Device layer**: `file_device`, `mem_device`, `std_device`, with reading, writing and seeking described as Concepts.
- **Converter layer**, composed with `operator|`:
  - Encodings: `code_cvt`, `code_cvt_stdio`.
  - Compression: `zlib_cvt` (requires zlib).
  - Cryptography and hashing: `chacha20_cvt`, `hash_cvt` (requires Botan), `vigenere_cvt` (educational only, in `IOv2::Crypt::Classic`).
  - Runtime polymorphism: `runtime_cvt`.
- **Semantic layer**: a redesigned `locale` and six facet families: `collate`, `ctype`, `messages`, `monetary`, `numeric`, `timeio`.
- **Streams and channels**: `istream`, `ostream`, `iostream`, `iochannel`, manipulators, and the predefined `cin`/`cout`/`cerr`/`clog` with their wide-character counterparts.
- **Padded numbers and monetary values read back**: a field written under a given locale, flags and `fill` reads back as the same value under the same settings; fills that would not are refused when writing.
- **A single I/O extension point**, `io_traits<TChar, T>`, plus the forwarding helpers `compose_read`/`compose_write`.
- **Stream-level thread safety**: each I/O operation completes atomically under the stream's `io_mutex()`; `IOv2::sync` makes a group of operations atomic; `tie` can never form a cycle, and the tie flush cannot deadlock.
- **Two distribution modes**: header-only (the default) and the shared library `libiov2.so`, installed with `make install` / `make install-shared`, with pkg-config files.
#### Requirements

- C++23; Linux + glibc + libstdc++.
- Compilers verified in CI: GCC 15.3 and Clang 19.1 (on libstdc++).
- Optional dependencies: zlib (`zlib_cvt`), Botan 2 (`hash_cvt`).

#### License

MIT, for the `main` branch at `b40a29d` and later. The licence boundary for
earlier history and for the `book-v1` line is set out in `README.md`, `NOTICE`
and `PROVENANCE.md`.

#### Known limitations

- `chacha20_cvt` is not yet authenticated encryption (AEAD); do not rely on it alone where integrity matters.
- macOS and Windows are not yet supported.
- Decoupling "read returned 0" from EOF detection (#6) is outside this release.

[Unreleased]: https://github.com/liwei-cpp/IOv2/compare/v2.0.0...HEAD
[2.0.0]: https://github.com/liwei-cpp/IOv2/releases/tag/v2.0.0
[1.0.2]: https://github.com/liwei-cpp/IOv2/releases/tag/v1.0.2
[1.0.1]: https://github.com/liwei-cpp/IOv2/releases/tag/v1.0.1
[1.0.0]: https://github.com/liwei-cpp/IOv2/releases/tag/v1.0.0
