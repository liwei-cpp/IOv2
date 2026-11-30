# 已核查清单（第二期）

第二期审查的工作记录：已经审查过的检查项，供后续审查跳过，不必复查。结论为"代码正确"的直接列出；
发现问题并已修复的列在"已修复"下，附回归用例与提交。第一期见 `checked-epoch-01.md`。

每轮一节，按时间追加在末尾；条目编号整期连续；行号以写作时为准，会漂移。每轮的完整报告先写在
仓库根目录的 `issues.md`，并入本清单后删除。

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

- 并发部分没跑 TSan；macOS 分支没上真机；`cl.exe` 本机无法验证。
- Windows CI 只跑 `windows-latest`，依赖 NLS 数据的行为在旧版 Windows 上测不到。
- 刻意不做：宽字符输入命中字节键树里的非 ASCII 条目（需要转码；现有唯一用法时区树的键全是
  ASCII）。
