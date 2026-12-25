# IOv2

[![Documentation](https://img.shields.io/badge/docs-GitHub%20Pages-blue)](https://liwei-cpp.github.io/IOv2/)
[![C++ CI](https://github.com/liwei-cpp/IOv2/actions/workflows/ci.yml/badge.svg)](https://github.com/liwei-cpp/IOv2/actions/workflows/ci.yml)
[![Generate Doxygen Documentation](https://github.com/liwei-cpp/IOv2/actions/workflows/docs.yml/badge.svg)](https://github.com/liwei-cpp/IOv2/actions/workflows/docs.yml)
[![codecov](https://codecov.io/gh/liwei-cpp/IOv2/graph/badge.svg)](https://codecov.io/gh/liwei-cpp/IOv2)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

**A Modern & Composable C++ I/O Framework**

[中文](#中文) | [English](#english)

---

## 中文

### 项目简介
**IOv2** 是一个基于现代 C++ (C++20/23) 重新构建的 **Header-Only (仅头文件)** 输入输出系统框架。它的核心代码完全位于 `include` 目录中，旨在解决传统标准库 `iostream` 在扩展性、可组合性和性能抽象上的局限性。`test` 目录则包含了所有用于验证该库正确性的测试程序。

通过将 I/O 操作解耦为**物理访问 (Device)**、**表示变换 (Converter)** 以及**语义解释 (Facet/Locale)** 三个独立维度，IOv2 允许开发者通过简单的链式组合（Pipeline）来实现复杂的流处理逻辑。

### 核心特性
- **Header-Only 库**：直接引入 `include` 目录即可使用，无需复杂的编译链接过程；进程里有多个模块用到 IOv2 时改用共享库，见下文“使用方式”。
- **跨平台**：支持 Linux、macOS 与 Windows，见下文“开发环境与测试”。
- **高度可组合**：使用 `operator|` 像搭积木一样自由串联转换器。
- **基于 C++20 Concepts 的类型安全**：采用 Concepts 形式化描述原子能力（如读、写、定位），提供清晰的编译期约束与错误提示。
- **零开销抽象**：大量使用模板元编程与静态多态，确保架构灵活性不以牺牲性能为代价。
- **流级线程安全**：单次 I/O 操作在流这一层被整体串行化，详见下文“线程安全”。

### 架构与核心组件
IOv2 的系统架构分为以下几个正交的维度：

1. **设备层 (Device) - 物理访问**
   负责原始数据的物理传输。内置的设备包括：
   - `file_device`: 基于文件的输入输出。
   - `mem_device`: 基于内存缓冲区的输入输出。
   - `std_device`: 针对标准流 (stdin, stdout, stderr) 的包装。

2. **转换器层 (Converter) - 表示变换**
   负责数据的表示变换，支持无限链式串联。内置功能包括：
   - **编码转换**：如 `code_cvt`、`code_cvt_stdio`，支持多字节与宽字符等转换。
   - **换行转换**：`newline_cvt` 读时把 `\r\n` 换成 `\n`、写时把 `\n` 换成 `\r\n`，模拟 Windows 文本模式；与平台无关。
   - **压缩解压**：`zlib_cvt`（依赖 zlib）提供数据压缩与解压能力。
   - **密码学与哈希**：
     - `chacha20_cvt`: 基于现代流密码 ChaCha20 的加解密支持。当前实现的安全性仍有待加强（未做认证加密），后续会引入更稳妥的方案。
     - `hash_cvt`: 进行哈希计算（依赖 Botan）。
     - `vigenere_cvt`: **[仅限教育用途]** 位于 `IOv2::Crypt::Classic` 命名空间。维吉尼亚密码在现代密码学中已被完全破解，**禁止用于保护任何敏感数据**。
   - **运行时转换**：`runtime_cvt` 提供基于类型擦除的运行时的转换器多态支持。

3. **语义层 (Semantic) - 语义解释**
   重构了传统 C++ 中的 `facet` 与 `locale` 体系，为结构化数据提供文化规则支持：
   - 支持 `collate`, `ctype`, `messages`, `monetary`, `numeric`, `timeio` 等多维度的格式化和本地化处理。

4. **流对象与通道 (Stream & Channel)**
   提供最上层符合直觉的 `>>` 与 `<<` 操作符以及高效的通道 (Channel) 管理：
   - `istream`, `ostream`, `iostream` 提供了与标准库相似的块式 I/O 与格式化接口。
   - 预定义的标准流对象：`cin`, `cout`, `cerr`, `clog` 及其宽字符版本 (`wcin`, `wcout` 等)。

### 快速开始

```cpp
#include <IOv2/io/iostream.h>
#include <IOv2/device/file_device.h>
#include <IOv2/io/traits/char_and_str.h>

using namespace IOv2;

int main() {
    // 绑定到文件设备并创建流
    iostream stream(file_device<char>("hello.txt", file_open_flag::trunc));

    // 写入字符串
    stream << "Hello, IOv2 World!\n";
    return 0;
}
```

### 扩展点：让自定义类型支持 `<<` / `>>`

全库只有**一个** I/O 扩展点：`IOv2::io_traits<TChar, T>`（声明在 `IOv2/io/traits/traits_base.h`）。它的主模板**故意不定义**——"某个类型不支持某个方向"就表达为"该特化不存在"。内置类型的特化按类别分放在 `IOv2/io/traits/` 下（`char_and_str.h`、`arithmetic.h`、`tm.h`、`nullptr.h` 等），它们**不会**被流头文件自动带上，用到哪个就 include 哪个。

给自己的类型接上 `os << t` / `is >> t`，只需在命名空间 `IOv2` 里特化它，并按需要提供下列成员。名字里的 `s` 是 **static** 的意思，与 sentry 无关。

```cpp
#include <IOv2/io/traits/traits_base.h>

namespace IOv2
{
template <typename TChar>
struct io_traits<TChar, my_point>
{
    // 插入：加锁与哨兵由 operator<< 负责，这里只管把字符写进迭代器。
    template <typename TIter>
        requires (std::is_same_v<TChar, typename TIter::value_type>)
    static TIter swrite(TIter it, ios_base<TChar>& io, const locale<TChar>& loc,
                        const my_point& v);

    // 提取：同理，只管从 [it, end) 里解析。
    template <typename TIter, std::sentinel_for<TIter> TSent>
        requires (std::is_same_v<TChar, typename TIter::value_type>)
    static TIter sread(TIter it, TSent end, ios_base<TChar>& io, const locale<TChar>& loc,
                       my_point& v);
};
}
```

四条要点：

- **方向由"哪个成员存在"决定**：只有 `swrite` 即只能插入，只有 `sread` 即只能提取，两个都有即两个方向都行。这一点不能改用约束来表达——`iostream` 同时满足 `istream_type` 与 `ostream_type`。用反了，那一侧的运算符不满足约束、没有可行重载，因此编译不过。
- **出错就直接抛**，不要自己去动流的状态位：运算符会接住并交给 `handle_exception`，转成相应的状态位、并遵守流的异常掩码。本库自己抛的一律是 `stream_error`。
- 上面是**迭代器形式**，格式化 I/O 用这一档。操纵符用的是**流形式**——`static void swrite(T& s, const my_point& v)` / `sread`，直接拿到流本身，**不加锁、不建哨兵**，需要就自己来。两种形式靠参数个数区分，一个特化**只能提供其中一种**：两种都提供是编译错误。库内置的操纵符没有 `operator()`，逻辑全在扩展点里，`os << m` / `is >> m` 是仅有的入口；标准的 `std::ws(is)` / `std::endl(os)` 直接调用形式在本库不存在。
- **扩展只能走特化 `io_traits` 这一条路，不要在自己的命名空间里写 `operator<<` / `operator>>`。** 加锁、建哨兵、消费 `width` / `fill`、把异常转交 `handle_exception`——这些都是运算符的职责，手写一条就全部绕开了，而且在多线程下不再与其它插入互斥。特化扩展点则完全没有这个问题：它不参与重载决议，运算符照常负责上述全部工作。真要给某个类型两条路都留（既特化了 `io_traits`，又自己写了一条运算符），两条候选同样好，调用点就是二义性错误。

用错类型时没有可行重载，编译器报的是通用的 `no match for 'operator<<'`；忘了 include 对应的 `IOv2/io/traits/*.h` 也是这一条报错，遇到它先检查 include。

细节（含提取端可选的 `parse_context_type` 中转）见 `IOv2/io/traits/traits_base.h` 的文件头注释。

### 从 1.x 升级

2.0 有不兼容的改动，逐条列在 [`CHANGELOG.md`](CHANGELOG.md) 的“变更”与“移除”中。

### 使用方式：Header-Only 与共享库（DSO/DLL）

IOv2 提供两种发布模式，默认即开箱即用的 header-only：

- **Header-Only（默认）**：像快速开始那样直接 `#include` 即可，无需任何宏或链接库（两处例外，用 CMake 包或 pkg-config 时都已自动带上：macOS 上 messages facet 经 CoreFoundation 读用户的语言偏好，要链接 `-framework CoreFoundation`；Linux 上要链接 `-ldl`，glibc 2.34 起它是空库）。使用 IOv2 流的模块（插件）在 macOS 与 Linux（glibc）上载入后不可卸载：`dlclose` 之后它仍留在内存里，再以同一路径 `dlopen` 得到的仍是这一份，要载入新版本须换一个文件名。原因是模块登记了无法注销的 `fork()` 回调。预定义的标准流对象（`cin/cout/cerr/clog` 及宽字符版本）与本地化缓存等进程级单例，以 C++17 `inline` 变量的形式直接定义在头文件中，效果类似 `std::cout`——包含头文件就能用。**只适用于单一模块**：用到 IOv2 的代码全部链接进同一个可执行文件（或同一个共享库），进程里没有别的模块也用 IOv2。

- **共享库（多模块时必须使用）**：进程里不止一个模块用到 IOv2——主程序之外还有共享库或 `dlopen` 载入的插件——时，**所有模块都必须使用共享库模式**，链接同一个 libiov2（Linux 上为 `libiov2.so`，macOS 上为 `libiov2.dylib`，Windows 上为 `iov2.dll`）。此模式把上述进程级单例的唯一定义集中到 `src/iov2_objects.cpp`（等价于 `std::cout` 定义在 libstdc++ 中的做法），保证全进程只有一份。

**安装（根目录 CMake 工程）**

```bash
# header-only：安装头文件、许可证文件、iov2.pc 与 CMake 包
cmake -S . -B build/pkg -DCMAKE_INSTALL_PREFIX=/usr/local
cmake --install build/pkg

# 共享库：另加 libiov2.so 与 iov2-shared.pc
cmake -S . -B build/pkg-shared -DIOV2_BUILD_SHARED=ON -DCMAKE_INSTALL_PREFIX=/opt/iov2
cmake --build build/pkg-shared
cmake --install build/pkg-shared
```

以 `IOV2_BUILD_SHARED=ON` 安装时会自动打开**已安装那份**头文件里的发布模式开关，因此**消费方无需手动传 `-DIOV2_SHARED`**——模式信息随头文件一起交付。卸载用 `cmake --build <构建目录> --target uninstall`：删除该构建目录上次安装的文件，以及因此变空的 IOv2 目录，前缀下其它内容不受影响。

- **安装前缀在配置时给定**：`.pc` 文件在配置时写入前缀，请用 `-DCMAKE_INSTALL_PREFIX`，不要用 `cmake --install --prefix` 改到别处。
- **库目录随系统惯例**：`<libdir>` 由 GNUInstallDirs 决定（如 `lib`、`lib64`），需要固定时传 `-DCMAKE_INSTALL_LIBDIR=lib`。

两种模式都把头文件放在 `<prefix>/include/IOv2/`，避免在系统 include 根目录创建
`common/`、`io/` 等通用名称；pkg-config 与 CMake 包都把 `<prefix>/include` 加入搜索路径，
公开头文件统一使用 `#include <IOv2/io/iostream.h>`。MIT 正文与项目声明安装到
`<prefix>/share/licenses/IOv2/`。

**消费：CMake**

两种模式下都链接同一个目标 `IOv2::iov2`，它带上 include 路径、C++23 与所需的宏，共享模式下还带上 `libiov2.so`：

```cmake
find_package(IOv2 REQUIRED)
target_link_libraries(app PRIVATE IOv2::iov2)
```

安装到非标准前缀时传 `-DCMAKE_PREFIX_PATH=<prefix>`。`IOv2_SHARED` 变量报告找到的是哪种安装。

**消费：pkg-config**

安装会附带对应模式的 pkg-config 文件：`iov2.pc`（header-only）或 `iov2-shared.pc`（共享库）。客户 Makefile 用包名切换模式，本身无需改动：

```make
IOV2_PKG ?= iov2          # 默认 header-only；改成 iov2-shared 即共享库

CXXFLAGS += -std=c++23 $(shell pkg-config --cflags $(IOV2_PKG))
LDLIBS   += $(shell pkg-config --libs   $(IOV2_PKG))

app: app.cpp
	$(CXX) $(CXXFLAGS) $< -o $@ $(LDLIBS)
```
```bash
make                        # header-only
make IOV2_PKG=iov2-shared   # 共享 .so（无需 -DIOV2_SHARED）
```

- **zlib / Botan 3 为可选依赖**：仅当使用压缩（`zlib_cvt`）或哈希（`hash_cvt`）转换器时才需要。两份 `.pc` 与 CMake 包都**不**强制链接它们；需要时自行追加 `$(shell pkg-config --cflags --libs zlib botan-3)`。
- **每种模式安装到各自的 PREFIX**：模式开关焙在单个头文件里，一棵头树只能对应一种模式。安装到非标准前缀时 `export PKG_CONFIG_PATH=<prefix>/<libdir>/pkgconfig`，可用 `pkg-config --modversion iov2` 验证。

**共享库：Windows 与 macOS**

- **Windows**：装出 `<prefix>/bin/iov2.dll` 与导入库 `<prefix>/lib/iov2.lib`，经 CMake 包消费（Windows 没有 pkg-config）。
  - **所有模块都用动态 CRT，且配置与库一致**：库与消费者都用 `/MD`，Debug 配置用 `/MDd`。静态 CRT 下每个模块各有一份堆与 `stdout`，跨模块释放内存会崩；Debug 与 Release 的堆不同，STL 的布局也不同。两种错误都在构建时报出：以 `/MT` 在共享模式下包含 IOv2 头文件，编译报错；配置与导入库不一致，链接时找不到 `IOv2::detail::pin_module_of_md`（或 `_mdd`）。
  - **Debug 版带后缀 `d`**（`iov2d.dll`、`iov2d.lib`），可与 Release 版装进同一前缀：分别以 Debug 与 Release 构建、安装（多配置生成器用 `--config`）。CMake 包按消费方的配置挑选：Debug 链接 `iov2d`，Release、RelWithDebInfo、MinSizeRel 链接 `iov2`。
  - **运行时要找得到 DLL**：把 `<prefix>/bin` 加进 `PATH`，或把 `iov2.dll` 复制到可执行文件旁边。
- **macOS**：`libiov2.dylib` 的安装名是 `@rpath/libiov2.2.dylib`，消费方要带上指向 `<prefix>/lib` 的 rpath。经 pkg-config 链接时加 `-Wl,-rpath,<prefix>/lib`；CMake 在构建树里会自动加上，安装出去的程序要自己设 `INSTALL_RPATH`。
- **想隐藏符号的消费者模块（Windows 以外）**：用 `-fvisibility-ms-compat` 代替 `-fvisibility=hidden`。它隐藏函数与变量、类型保持可见，库本身也是这样编译的。macOS 上这是必需的：libc++ 对隐藏的类型只按地址比较 `type_info`，库与该模块之间的 facet 查找与 `dynamic_cast` 会全部失败。

**编译宏一览**

| 宏 | 何时定义 | 作用 |
|---|---|---|
| （无） | 默认 | header-only；单例为 `inline` 变量 |
| `IOV2_SHARED` | 构建库时；消费方由**已安装头文件自动带上**（通常无需手动定义） | 启用共享库模式：头文件只对单例做 `extern` 声明 |
| `IOV2_EXPORTS` | **仅** `iov2_objects.cpp` | 标记“正在构建库本体”：Windows 上区分 `dllexport`/`dllimport`，Linux 与 macOS 上让库在登记 `pthread_atfork` 回调时把自己钉住（见下） |

> **注意**：`IOV2_SHARED` 必须在同一次链接的所有翻译单元中保持一致——把开关焙进已安装头文件正是为此提供保证。
>
> **多模块不支持 header-only，也不支持混用**：header-only 模式下每个模块各自定义一份单例，它们会不会被合并取决于编译器与载入方式——例如 gcc 的 STB_GNU_UNIQUE 会被动态链接器跨模块合并，而 clang 编出的弱符号在 `dlopen(RTLD_LOCAL)` 下每个插件各一份（实测），`-fvisibility=hidden` 与 Windows 多 DLL 同样各一份。各一份时，标准流各有各的缓冲与 `sync_with_stdio()` 状态，保护 tie 图的全局锁也不止一把，库的诸多保证随之失效。「header-only 主程序 + 链接 `libiov2.so` 的插件」这类混用同样不支持。有多个模块时，请让每个模块都使用共享库模式。
>
> **共享库模式下，包含流、locale 或 facet 头文件的模块不可卸载**：每个这样的模块在载入时把自己钉住（ELF / Mach-O 上经 `dlopen(RTLD_NOLOAD | RTLD_NODELETE)`，Windows 上经 `GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN)`），之后对它 `dlclose`（Windows 上 `FreeLibrary`）不会卸载它。原因是插件在标准流的 locale 等进程级缓存里留下的 facet，其 vtable、`type_info` 与控制块都在插件自己的映像里，插件一卸载，宿主下一次 `cout << 1` 就会读到已 unmap 的内存。代价：插件不能热重载，内存不回收，插件里静态对象的析构推迟到进程退出。只包含不经过 `common/iov2_export.h` 的头文件（`device/`、`cvt/`，以及 `io/iochannel.h` 等少数几个）的模块不会被钉住，能否卸载由加载器决定。`libiov2` 自己在 Linux 与 macOS 上载入后也不卸载：它登记了 `pthread_atfork` 回调，卸载后宿主再 `fork` 就会执行到已 unmap 的代码。

### 线程安全

线程安全在**流对象这一层**提供：每个流各自持有一把递归互斥量 `io_mutex()`，所有会触碰缓冲区或流状态的操作都在其保护下进行。

**库提供的保证**

- **单次操作是原子的**：`operator<<` / `operator>>` / `put` / `write` / `get` 等在其 sentry 的整个生命周期内持有 `io_mutex()`。多个线程同时对同一流做 I/O 时逐个进入，不会交错，也不会并发操作底层缓冲区。
- **不建 sentry 的操作同样加锁**：`tell` / `seek` / `rseek` / `detach` / `attach` / `adjust` / `retrieve` 以及 `locale(loc)` setter 都在流级锁下执行。
- **写与刷互斥、并发刷新被串行化**：`flush()` 亦经 sentry 加锁，且每个调用者都真正完成一次刷新，而非“先到者刷、其余跳过”。
- **tie 恒无环**：`tie()` setter 在进程级全局锁 `tie_graph_mutex()` 下把“成环检测”与“提交”合成一个原子步骤，因此即便两个线程并发 `A.tie(B)` 与 `B.tie(A)` 也无法成环；成环请求抛 `stream_error` 并保持原绑定不变。这比标准库把成环留作未定义行为更强。
- **状态位与其异常指针一致**：`clear`/`setstate`/`exceptions`/`handle_exception` 对「状态位 + 各失败类别所保存的 `exception_ptr`」的更新是一次完整事务，不会被并发撕开。读取（`rdstate`/`good`/`eof`/`operator bool`）为无锁原子读，无额外开销。标准库在这一层不提供任何保证——`std::basic_ios` 的状态字是裸 `int`，且 `[iostream.objects]` 的豁免只覆盖 formatted/unformatted I/O 函数，不含状态位访问器。

**不提供的保证（调用方责任）**

- **多次操作的组合不是原子的**：`os << a << b` 是两次各自加锁的操作，另一线程可能插入其间。同理 `while (is >> x)` 这类「先查状态再动作」：单次 `>>` 与单次状态读各自原子，但两者之间仍有窗口。需要整体原子时，用 `IOv2::sync`（RAII 锁住该流的 `io_mutex()`）把它们圈进同一个临界区。
- **返回内部引用的 getter**：`locale()` 与 `device()` 返回的是内部状态的引用，不要保存到临界区之外；跨多次操作使用时同样以 `IOv2::sync` 保护。
- **tie 目标的生命周期**：`tie()` 只保存裸指针，不做生命周期管理，也不会自动解绑（与 `std::basic_ios::tie` 一致）。
- **下层组件本身不是线程安全的**：device 与 converter 均按“并发由更高层处理”设计——并发保护正是由流层的 `io_mutex()` 统一提供（facet 各有各的契约，以其自身文档为准，例如 `ctype`、`messages` 明确声明线程安全）。因此两个**各自独立**的流对象若指向同一底层资源（如同一个 fd），彼此之间并不同步。

### 自移动赋值

IOv2 的类型自移动赋值（`x = std::move(x)`）后状态不变。标准对标准库类型只要求自移动后"有效但状态未指定"（[LWG2468](https://cplusplus.github.io/LWG/issue2468)），实现也确实会清空：libstdc++ 清空 `vector`、`string`、`list`、`deque`、`map`，libc++ 连 `unordered_map` 也清空。IOv2 自己持有状态的类在移动赋值里先判断自赋值，结果不随标准库而变。

例外：

- **只有公开数据成员的结构体**（如 `era_entry`、`zone_ref`、`code_cvt_access`、`setfill_t`，以及类似的参数、结果包装）与 `std::pair` 一样逐个成员移动，成员是标准库容器时，自移动的结果随标准库而定。
- **`stamp_input_iterator` 包装单趟、但能后退的迭代器时**（该迭代器有 `operator--`，又不是双向迭代器），同样逐个成员移动，自移动的结果由被包装的迭代器决定。
- **`detail` 命名空间内的类型**不作承诺。

### 开发环境与测试
- **标准**：C++23 及以上。
- **平台与编译器**：下表是 CI 实际构建并跑全部测试的组合，更早的编译器版本未经测试。

  | 平台 | 编译器 | 标准库 |
  | --- | --- | --- |
  | Linux（glibc） | GCC 15、Clang 19 | libstdc++ |
  | macOS 26（Apple silicon） | Apple clang 21（Xcode 26） | libc++ |
  | Windows（x64、x86） | MSVC 19.52（Visual Studio 2026）；clang-cl 22，仅 x64 | MSVC STL |

  个别功能与行为随平台而异，例如 Windows 上 `wchar_t` 是 UTF-16；`collate<char32_t>` 只在 glibc 上提供；没有时区数据库的平台（macOS）上 `%Z` 只认 `UTC` 与 `UNKNOWN`。详见各接口的文档与 [`CHANGELOG.md`](CHANGELOG.md)。
- **依赖**：核心头文件库本身无需构建，只依赖 C++ 标准库（macOS 上另需系统的 CoreFoundation）；压缩与哈希转换器分别依赖 zlib 与 Botan 3。

**运行测试**
`test` 目录包含了所有的单元测试与验证程序，由 CMake/CTest 构建，按目录划分成套件。测试套件是独立于根目录打包工程的 CMake 工程，根就是 `test` 目录，以下命令都在该目录下执行。运行测试前，请确保系统中已安装必要的依赖（如 `botan-3` 和 `zlib` 开发包）。

```bash
cd test
cmake --preset gcc-release                        # 配置
cmake --build --preset gcc-release --parallel "$(nproc)"     # 编译全部
ctest --preset gcc-release --parallel             # 运行全部套件
ctest --preset gcc-release -L io                  # 只跑 IO 模块
```
其它平台换用相应的 preset：macOS 上为 `macos-clang-release`（Botan 用 Homebrew 安装）；Windows 上为 `windows-msvc-release` 或 `windows-clangcl-release`，要在 MSVC 开发者命令行中运行，并把 `VCPKG_ROOT` 指向一份 vcpkg，zlib 与 Botan 在配置时按 `test/vcpkg.json` 安装。

构建产物位于仓库根目录的 `build/<preset>/`，不再污染源码树。更多用法（sanitizer、Valgrind、覆盖率、如何新增测试文件）参见 `test/README.md`，可用配置见 `cmake --list-presets`。

### 许可证
IOv2 依据 **MIT 许可证**分发，全文见 [`LICENSE`](LICENSE)。

本仓库有两条许可边界，克隆前请留意：

| 范围 | 许可证 |
| --- | --- |
| `main` 分支，`b40a29d` 及其之后 | MIT |
| `main` 历史中更早的修订版本 | 不按 MIT 提供，见下 |
| `book-v1` 分支与 `book-v1.0.*` 系列 tag | GPL-3.0-or-later |

早于 `b40a29d` 的修订版本，以及 `book-v1` 这条书籍配套线，含有衍生自 libstdc++（`GPL-3.0-or-later WITH GCC-exception-3.1`）与 glibc（`LGPL-2.1-or-later`）的代码。这些内容已从当前树中移除并重写；保留历史是有意为之，它是替换过程的审计记录。**许可是对作品的授予，不沿 Git 的 parent 关系传播**：本文件出现在某个提交上，不说明其祖先包含什么。

审计方法、结果、有意保留的内容与已知残留，记载于 [`PROVENANCE.md`](PROVENANCE.md)；完整条款与第三方声明见 [`NOTICE`](NOTICE)。

核心 header-only 组件仅依赖 C++ 标准库（macOS 上另需系统自带的 CoreFoundation 框架）；可选的 `zlib_cvt` 与 `hash_cvt`
分别要求外部提供 zlib 与 Botan。测试使用 GoogleTest（BSD-3-Clause），由 CMake
在 configure 阶段拉取，其源码未提交到本 Git 仓库。

---

## English

### Introduction
**IOv2** is a **Header-Only** reimagined Input/Output framework built from the ground up using Modern C++ (C++20/23). Its core library code resides entirely within the `include` directory, aiming to address the extensibility, composability, and performance abstraction limits of the traditional `iostream` library. The `test` directory contains programs dedicated to testing and validating the library.

By decoupling I/O into three orthogonal dimensions—**Physical Access (Device)**, **Representation Transformation (Converter)**, and **Semantic Interpretation (Facet/Locale)**—IOv2 enables developers to build complex processing pipelines through simple composition.

### Key Features
- **Header-Only Library**: Simply include the files from the `include` directory. No complex build or linking phase for the core library; when more than one module in a process uses IOv2, switch to the shared library — see "Usage Modes" below.
- **Cross-Platform**: Linux, macOS and Windows — see "Development Environment & Tests" below.
- **Highly Composable**: Use `operator|` to chain converters like building blocks.
- **Type-Safe with C++20 Concepts**: Formalizes atomic capabilities (e.g., Read, Write, Seek) using Concepts for robust compile-time validation.
- **Zero-Overhead Abstraction**: Powered by template metaprogramming and static polymorphism to ensure maximum flexibility without runtime penalties.
- **Stream-Level Thread Safety**: A single I/O operation is serialized as a whole at the stream layer — see "Thread Safety" below.

### Architecture & Core Components
The architecture is divided into the following orthogonal dimensions:

1. **Device Layer (Physical Access)**
   Handles raw data transmission. Built-in devices include:
   - `file_device`: File-based I/O.
   - `mem_device`: Memory buffer-based I/O.
   - `std_device`: Wrappers for standard streams (stdin, stdout, stderr).

2. **Converter Layer (Representation Transformation)**
   Manages intermediate transformations with support for infinite chaining. Built-in converters include:
   - **Encodings**: e.g., `code_cvt`, `code_cvt_stdio` for multibyte/wide-character conversions.
   - **Line endings**: `newline_cvt` turns `\r\n` into `\n` on reading and `\n` into `\r\n` on writing, emulating Windows text mode on any platform.
   - **Compression**: `zlib_cvt` (requires zlib) for data compression and decompression.
   - **Cryptography & Hashing**: `chacha20_cvt` (the modern ChaCha20 stream cipher; the present implementation is not yet authenticated encryption, and a stronger scheme is planned) and `vigenere_cvt` for encryption/decryption, and `hash_cvt` for hashing (requires Botan).
   - **Runtime Conversion**: `runtime_cvt` provides polymorphic converter dispatch at runtime via type erasure.

3. **Semantic Layer (Semantic Interpretation)**
   A reconstructed `facet` and `locale` system that makes cultural rule handling flexible:
   - Supports `collate`, `ctype`, `messages`, `monetary`, `numeric`, and `timeio` formatting and localization.

4. **Stream Objects & Channels**
   High-level interfaces providing intuitive `>>` and `<<` operators and efficient channel management:
   - `istream`, `ostream`, and `iostream` for block I/O and formatted interactions.
   - Pre-defined standard stream objects like `cin`, `cout`, `cerr`, `clog` and their wide-character counterparts.

### Quick Start

```cpp
#include <IOv2/io/iostream.h>
#include <IOv2/device/file_device.h>
#include <IOv2/io/traits/char_and_str.h>

using namespace IOv2;

int main() {
    // Bind to a file device and create a stream
    iostream stream(file_device<char>("hello.txt", file_open_flag::trunc));

    // Write a string
    stream << "Hello, IOv2 World!\n";
    return 0;
}
```

### Extension Point: Making Your Own Types Work with `<<` / `>>`

The whole library has exactly **one** I/O extension point: `IOv2::io_traits<TChar, T>` (declared in `IOv2/io/traits/traits_base.h`). Its primary template is **deliberately left undefined** -- "this type does not support this direction" is expressed as "the specialization does not exist". Specializations for the built-in types live under `IOv2/io/traits/` grouped by category (`char_and_str.h`, `arithmetic.h`, `tm.h`, `nullptr.h`, ...); the stream headers do **not** pull them in, so include the ones you use.

To make `os << t` / `is >> t` work for your own type, specialize it in namespace `IOv2` and provide whichever members you need. The `s` in the names means **static** and has nothing to do with the sentry.

```cpp
#include <IOv2/io/traits/traits_base.h>

namespace IOv2
{
template <typename TChar>
struct io_traits<TChar, my_point>
{
    // Insertion: operator<< owns the lock and the sentry; this only writes characters
    // through the iterator.
    template <typename TIter>
        requires (std::is_same_v<TChar, typename TIter::value_type>)
    static TIter swrite(TIter it, ios_base<TChar>& io, const locale<TChar>& loc,
                        const my_point& v);

    // Extraction: likewise, this only parses out of [it, end).
    template <typename TIter, std::sentinel_for<TIter> TSent>
        requires (std::is_same_v<TChar, typename TIter::value_type>)
    static TIter sread(TIter it, TSent end, ios_base<TChar>& io, const locale<TChar>& loc,
                       my_point& v);
};
}
```

Four things to know:

- **The direction is decided by which member exists**: `swrite` only means insertion only, `sread` only means extraction only, and both means both. Constraints cannot express this -- an `iostream` satisfies `istream_type` and `ostream_type` alike. Using one backwards leaves the operator on that side unsatisfied, so there is no viable overload and it does not compile.
- **Just throw on error**; do not touch the stream's state bits yourself. The operator catches and hands the exception to `handle_exception`, which turns it into the matching state bit and honours the stream's exception mask. Everything this library throws itself is a `stream_error`.
- The above is the **iterator form**, used by formatted I/O. Manipulators use the **stream form** instead -- `static void swrite(T& s, const my_point& v)` / `sread`, which get the stream itself with **no lock and no sentry**; do it yourself if you need one. The two forms are told apart by arity, and a specialization may provide **only one of them**: providing both is a compile error. The library's own manipulators have no `operator()`: all their logic lives in the extension point and `os << m` / `is >> m` is the only entry, so the standard's direct-call forms `std::ws(is)` and `std::endl(os)` do not exist here.
- **Specializing `io_traits` is the only supported way to extend; do not write your own `operator<<` / `operator>>` in your namespace.** Taking the lock, building the sentry, consuming `width` / `fill`, and routing exceptions to `handle_exception` are the operator's job, and a hand-written one bypasses all of it -- including mutual exclusion with other insertions under threads. The extension point has none of that risk: it does not take part in overload resolution, and the operator still does all of the above. And if you do both for one type -- specialize `io_traits` *and* write your own operator -- the two candidates are equally good and the call site is an ambiguity error.

A wrong type leaves no viable overload, and the compiler reports its generic `no match for 'operator<<'`; a forgotten `IOv2/io/traits/*.h` include produces the same error, so check your includes first when you see it.

For the details -- including the optional `parse_context_type` relay on the extraction side -- see the file-level comment in `IOv2/io/traits/traits_base.h`.

### Upgrading from 1.x

2.0 has incompatible changes, each listed under "Changed" and "Removed" in [`CHANGELOG.md`](CHANGELOG.md).

### Usage Modes: Header-Only vs Shared Library (DSO/DLL)

IOv2 ships in two modes; the default is header-only and works out of the box:

- **Header-Only (default)**: just `#include` as shown in Quick Start — no macros, no library to link, with two exceptions the CMake package and pkg-config already add: on macOS the messages facet reads the user's preferred languages through CoreFoundation, so link `-framework CoreFoundation`; on Linux link `-ldl`, an empty library from glibc 2.34 on. A module (a plugin) using IOv2's streams cannot be unloaded once loaded on macOS and Linux (glibc): it stays in memory after `dlclose`, and a `dlopen` of the same path gives the same one again, so a new version has to be loaded under a new file name. The module registers `fork()` handlers, which cannot be removed. The pre-defined standard streams (`cin/cout/cerr/clog` and their wide counterparts) and the localization cache — all process-wide singletons — are defined directly in the headers as C++17 `inline` variables, much like `std::cout`: include the header and use them. **Single module only**: all code that uses IOv2 is linked into one executable (or one shared library), and no other module in the process uses IOv2.

- **Shared Library (required with more than one module)**: when more than one module in the process uses IOv2 — shared libraries or `dlopen`ed plugins besides the main program — **every module must use shared-library mode** and link the same libiov2 (`libiov2.so` on Linux, `libiov2.dylib` on macOS, `iov2.dll` on Windows). This mode concentrates the one definition of each of those process-wide singletons in `src/iov2_objects.cpp` (the same approach `std::cout` uses inside libstdc++), so the process has exactly one.

**Install (root CMake project)**

```bash
# header-only: install headers, licence files, iov2.pc and the CMake package
cmake -S . -B build/pkg -DCMAKE_INSTALL_PREFIX=/usr/local
cmake --install build/pkg

# shared library: additionally libiov2.so + iov2-shared.pc
cmake -S . -B build/pkg-shared -DIOV2_BUILD_SHARED=ON -DCMAKE_INSTALL_PREFIX=/opt/iov2
cmake --build build/pkg-shared
cmake --install build/pkg-shared
```

Installing with `IOV2_BUILD_SHARED=ON` turns on the distribution switch in the *installed* copy of the headers, so **consumers do not pass `-DIOV2_SHARED` by hand** — the mode ships with the headers. Uninstall with `cmake --build <build dir> --target uninstall`: it removes what the last install from that build tree put in place, and the IOv2 directories that leaves empty, without touching anything else under the prefix.

- **Give the prefix at configure time**: the `.pc` files have it written in when configuring, so use `-DCMAKE_INSTALL_PREFIX` rather than relocating with `cmake --install --prefix`.
- **The library directory follows the platform**: `<libdir>` comes from GNUInstallDirs (e.g. `lib`, `lib64`); pass `-DCMAKE_INSTALL_LIBDIR=lib` to pin it.

Both modes place headers below `<prefix>/include/IOv2/`, rather than claiming
generic names such as `common/` and `io/` in the system include root. pkg-config
and the CMake package both add `<prefix>/include` to the search path; public headers
uniformly use `#include <IOv2/io/iostream.h>`. The MIT text and project notice are
installed under `<prefix>/share/licenses/IOv2/`.

**Consume: CMake**

Both modes link the same target, `IOv2::iov2`. It brings the include path, C++23 and the required macro, and in shared mode `libiov2.so` as well:

```cmake
find_package(IOv2 REQUIRED)
target_link_libraries(app PRIVATE IOv2::iov2)
```

For a non-standard prefix pass `-DCMAKE_PREFIX_PATH=<prefix>`. The `IOv2_SHARED` variable reports which kind of installation was found.

**Consume: pkg-config**

The install ships the pkg-config file for its mode: `iov2.pc` (header-only) or `iov2-shared.pc` (shared). A consumer Makefile switches modes by package name, with no other change:

```make
IOV2_PKG ?= iov2          # header-only by default; set to iov2-shared for the DSO

CXXFLAGS += -std=c++23 $(shell pkg-config --cflags $(IOV2_PKG))
LDLIBS   += $(shell pkg-config --libs   $(IOV2_PKG))

app: app.cpp
	$(CXX) $(CXXFLAGS) $< -o $@ $(LDLIBS)
```
```bash
make                        # header-only
make IOV2_PKG=iov2-shared   # shared .so (no -DIOV2_SHARED needed)
```

- **zlib / Botan 3 are optional**: needed only if you use the compression (`zlib_cvt`) or hashing (`hash_cvt`) converters. Neither `.pc` nor the CMake package links them; add `$(shell pkg-config --cflags --libs zlib botan-3)` yourself when you do.
- **Install each mode into its own PREFIX**: the mode switch is baked into a single header, so one header tree corresponds to exactly one mode. For a non-standard prefix, `export PKG_CONFIG_PATH=<prefix>/<libdir>/pkgconfig` and verify with `pkg-config --modversion iov2`.

**Shared library: Windows and macOS**

- **Windows**: the install has `<prefix>/bin/iov2.dll` and the import library `<prefix>/lib/iov2.lib`, consumed through the CMake package (Windows has no pkg-config).
  - **Every module uses the dynamic CRT, in the library's configuration**: the library and its consumers use `/MD`, or `/MDd` in the Debug configuration. With the static CRT each module has a heap and a `stdout` of its own, and freeing memory across modules crashes; Debug and Release differ in their heaps and in the STL's layout. Both mistakes are caught at build time: including IOv2 headers in shared mode under `/MT` is a compile error, and a configuration that does not match the import library fails to link on `IOv2::detail::pin_module_of_md` (or `_mdd`).
  - **The Debug library has a `d` suffix** (`iov2d.dll`, `iov2d.lib`) and can share a prefix with the Release one: build and install each configuration (with `--config` under a multi-config generator). The CMake package picks by the consumer's configuration: Debug links `iov2d`; Release, RelWithDebInfo and MinSizeRel link `iov2`.
  - **The DLL must be found at run time**: put `<prefix>/bin` on `PATH`, or copy `iov2.dll` next to the executable.
- **macOS**: `libiov2.dylib`'s install name is `@rpath/libiov2.2.dylib`, so a consumer needs an rpath pointing at `<prefix>/lib`. Through pkg-config, link with `-Wl,-rpath,<prefix>/lib`; CMake adds one in the build tree by itself, and an installed program sets `INSTALL_RPATH`.
- **A consumer module that hides its symbols (outside Windows)**: use `-fvisibility-ms-compat` instead of `-fvisibility=hidden`. It hides functions and variables but leaves types visible, and the library itself is built that way. On macOS this is required: libc++ compares a hidden type's `type_info` by address alone, and every facet lookup and `dynamic_cast` between the library and that module fails.

**Compile-time macros**

| Macro | When defined | Effect |
|---|---|---|
| (none) | default | header-only; singletons are `inline` variables |
| `IOV2_SHARED` | when building the library; consumers get it **automatically from the installed header** (rarely set by hand) | enables shared mode: headers only `extern`-declare the singletons |
| `IOV2_EXPORTS` | **only** in `iov2_objects.cpp` | marks "building the library itself": picks `dllexport`/`dllimport` on Windows, and on Linux and macOS has the library pin itself as it registers its `pthread_atfork` handlers (see below) |

> **Note**: `IOV2_SHARED` must be consistent across every translation unit in a single link — baking the switch into the installed header is exactly what guarantees that.
>
> **Header-only is not supported across modules, and neither is mixing modes**: in header-only mode each module defines its own singletons, and whether they get merged depends on the compiler and on how the module is loaded — gcc's STB_GNU_UNIQUE objects are merged across modules by the dynamic linker, while clang's weak objects stay one per plugin under `dlopen(RTLD_LOCAL)` (measured), as they do under `-fvisibility=hidden` and across Windows DLLs. With one per module, the standard streams each have their own buffer and `sync_with_stdio()` state, there is more than one lock guarding the tie graph, and many of the library's guarantees no longer hold. A header-only main program with plugins that link `libiov2.so` is not supported either. With more than one module, have every module use shared-library mode.
>
> **In shared-library mode, a module that includes the stream, locale or facet headers cannot be unloaded**: each such module pins itself when it is loaded (on ELF / Mach-O through `dlopen(RTLD_NOLOAD | RTLD_NODELETE)`, on Windows through `GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN)`), and a later `dlclose` (on Windows, `FreeLibrary`) does not unload it. The reason: a facet a plugin leaves in a process-wide cache, such as the standard streams' locales, has its vtable, `type_info` and control block in the plugin's own image, so once the plugin was unloaded the host's next `cout << 1` read unmapped memory. The cost: plugins cannot be hot-reloaded, their memory is not reclaimed, and their static destructors run only at process exit. A module that includes only headers that do not reach `common/iov2_export.h` (those of `device/` and `cvt/`, and a few others such as `io/iochannel.h`) is not pinned; whether it is unloaded is up to the loader. On Linux and macOS `libiov2` itself is never unloaded once loaded either: it registers `pthread_atfork` handlers, and once it was unloaded the host's next `fork` would run unmapped code.

### Thread Safety

Thread safety is provided **at the stream-object layer**: every stream owns a recursive mutex, `io_mutex()`, and every operation that touches the buffer or the stream state runs under it.

**What the library guarantees**

- **A single operation is atomic**: `operator<<` / `operator>>` / `put` / `write` / `get` hold `io_mutex()` for their sentry's entire lifetime. Threads doing I/O on the same stream enter one at a time — operations never interleave and the underlying buffer is never operated on concurrently.
- **Sentry-less operations lock too**: `tell` / `seek` / `rseek` / `detach` / `attach` / `adjust` / `retrieve` and the `locale(loc)` setter all run under the stream lock.
- **Write and flush are mutually excluded; concurrent flushes are serialized**: `flush()` also locks via the sentry, and every caller actually completes a flush rather than the weak "first caller flushes, the rest skip" semantics.
- **The tie graph is always acyclic**: the `tie()` setter fuses cycle detection and commit into one atomic step under the process-wide `tie_graph_mutex()`, so no cycle can form even under concurrent `A.tie(B)` / `B.tie(A)`. A cycling request throws `stream_error` and leaves the existing tie unchanged — stronger than the standard, which leaves cycles undefined.
- **State bits stay consistent with their exception pointers**: `clear`/`setstate`/`exceptions`/`handle_exception` update the state bits together with the `exception_ptr` saved per failure category as one complete transaction, never torn apart by concurrency. Reads (`rdstate`/`good`/`eof`/`operator bool`) are lock-free atomic loads and cost nothing extra. The standard library guarantees nothing here — `std::basic_ios` keeps its state in a plain `int`, and the `[iostream.objects]` exemption covers only formatted/unformatted I/O functions, not the state accessors.

**What it does not guarantee (caller's responsibility)**

- **A sequence of operations is not atomic**: `os << a << b` is two separately-locked operations and another thread may interleave between them. The same applies to check-then-act patterns like `while (is >> x)`: the `>>` and the state read are each atomic, but there is still a window between them. To make a group atomic, wrap it in one critical section with `IOv2::sync` (an RAII lock on that stream's `io_mutex()`).
- **Getters returning internal references**: `locale()` and `device()` hand back references to internal state — do not keep them past the critical section; guard cross-operation use with `IOv2::sync` as well.
- **Tie-target lifetime**: `tie()` stores a raw pointer only; it performs no lifetime management and never auto-unties (matching `std::basic_ios::tie`).
- **Lower-layer components are not thread-safe themselves**: devices and converters are designed as "concurrency is handled at a higher level" — that protection is exactly what the stream layer's `io_mutex()` provides. (Facets each state their own contract; `ctype` and `messages`, for instance, are explicitly thread-safe.) Consequently two **separate** stream objects over the same underlying resource (e.g. the same fd) are not synchronized with each other.

### Self-Move-Assignment

A self-move-assignment (`x = std::move(x)`) leaves an IOv2 object unchanged. The standard asks only that a self-moved standard library object be valid but unspecified ([LWG2468](https://cplusplus.github.io/LWG/issue2468)), and implementations do empty them: libstdc++ empties `vector`, `string`, `list`, `deque` and `map`, and libc++ empties `unordered_map` too. IOv2's classes with state of their own check for self-assignment in their move assignment, so the result does not depend on the standard library.

Exceptions:

- **Structs whose data members are all public** (such as `era_entry`, `zone_ref`, `code_cvt_access`, `setfill_t`, and similar argument and result wrappers) move member by member, as `std::pair` does; where a member is a standard library container, a self-move gives whatever the standard library gives.
- **`stamp_input_iterator` over a single-pass iterator that can step back** (one with `operator--` that is not bidirectional) moves member by member too; a self-move gives whatever the wrapped iterator gives.
- **Types in the `detail` namespace** carry no promise.

### Development Environment & Tests
- **Standard**: C++23 or later.
- **Platforms and compilers**: the combinations below are the ones CI builds and runs the whole test suite on; older compilers are untested.

  | Platform | Compiler | Standard library |
  | --- | --- | --- |
  | Linux (glibc) | GCC 15, Clang 19 | libstdc++ |
  | macOS 26 (Apple silicon) | Apple clang 21 (Xcode 26) | libc++ |
  | Windows (x64, x86) | MSVC 19.52 (Visual Studio 2026); clang-cl 22, x64 only | MSVC STL |

  A few features and behaviours differ by platform: for example, `wchar_t` is UTF-16 on Windows, `collate<char32_t>` is provided on glibc only, and where there is no time-zone database (macOS) `%Z` knows only `UTC` and `UNKNOWN`. See each interface's documentation and [`CHANGELOG.md`](CHANGELOG.md).
- **Dependencies**: The core library requires no build and depends only on the C++ standard library (plus the system's CoreFoundation on macOS); the compression and hashing converters depend on zlib and Botan 3 respectively.

**Running Tests**
The `test` directory contains all unit tests, built by CMake/CTest as one suite per directory. The test suite is a CMake project of its own, separate from the root packaging project and rooted at `test`, and the commands below run there. Ensure you have the necessary dependencies installed (e.g., `botan-3` and `zlib` development packages).

```bash
cd test
cmake --preset gcc-release                        # configure
cmake --build --preset gcc-release --parallel "$(nproc)"     # build everything
ctest --preset gcc-release --parallel             # run every suite
ctest --preset gcc-release -L io                  # run the IO module only
```
Other platforms use their own presets: `macos-clang-release` on macOS (with Botan from Homebrew); `windows-msvc-release` or `windows-clangcl-release` on Windows, run from an MSVC developer command prompt with `VCPKG_ROOT` naming a vcpkg checkout, where zlib and Botan are installed from `test/vcpkg.json` at configure time.

Build output goes to `build/<preset>/` at the repository root rather than into the source tree. For sanitizers, Valgrind, coverage and how to add a test file, see `test/README.md`; `cmake --list-presets` lists the available configurations.

### License
IOv2 is distributed under the **MIT License**. See [`LICENSE`](LICENSE) for the full text.

This repository has two licence boundaries. Note them before cloning:

| Scope | Licence |
| --- | --- |
| `main`, at `b40a29d` and later | MIT |
| Earlier revisions in `main`'s history | Not offered under MIT — see below |
| `book-v1` branch and the `book-v1.0.*` tags | GPL-3.0-or-later |

Revisions preceding `b40a29d`, and the `book-v1` line that accompanies the
book, contain code derived from libstdc++
(`GPL-3.0-or-later WITH GCC-exception-3.1`) and glibc (`LGPL-2.1-or-later`).
That material has been removed from the current tree and rewritten; the history
is kept deliberately, as the audit record of how it was replaced. **A licence is
granted over a work, and does not propagate along Git parent edges**: this file
appearing at one commit says nothing about what its ancestors contain.

The audit method, its results, what was deliberately kept, and what is known to
remain are recorded in [`PROVENANCE.md`](PROVENANCE.md). The full terms and
third-party notices are in [`NOTICE`](NOTICE).

The core header-only components depend only on the C++ standard library (and, on
macOS, the system's CoreFoundation framework). The
optional `zlib_cvt` and `hash_cvt` components require externally supplied zlib
and Botan, respectively. The tests use GoogleTest (BSD-3-Clause), fetched by
CMake at configure time; its source is not committed to this Git repository.
