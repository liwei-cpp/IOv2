# Microsoft UCRT — a compound locale name that sets one category twice crashes the process

- **Upstream tracker**: Microsoft Security Response Center, Researcher Portal (no public tracker). Case: `VULN-290082`.
- **Upstream project / component**: Windows, Universal C Runtime (`ucrtbase.dll`; the static `libucrt.lib` of the Windows SDK has the same code)
- **Bug ID**: VULN-290082
- **Reported**: 2026-12-09 by liwei-cpp
- **Last modified upstream**: n/a. MSRC cases are private; the status is only visible to the submitter in the portal.
- **Current status**: `Reported`, just submitted (checked 2026-12-09).

[中文](#中文) | [English](#english)

---

## 中文

### 创建时间

2026-12-09。来源是第四轮 `common/` 审查「需真机」里的 C2 R-6，见 `notes/checked-epoch-02.md` 条目 62 的第四轮更正、条目 86，以及第四轮「真机核实」。审查员先在 Wine 下发现，后来在 GitHub Actions 的真 Windows 上复现。因为出现访问冲突，在弄清是否只是拒绝服务之前，不宜先公开复现方法，所以走 MSRC 的私下渠道，没有走公开的 Developer Community。

### 当前状态

`Reported`，刚提交（2026-12-09 核对）。案件只有提交人能在 MSRC 研究者门户里查看，状态变化以门户和通知邮件为准，由维护者转告后更新本文件。

### Bug 描述

传给 `setlocale`、`_wsetlocale`、`_create_locale`、`_wcreate_locale`（`LC_ALL`）的复合 locale 名里，同一类别出现两次，并且两次都改变该类别时，进程发生访问冲突（0xC0000005）或被终止（0xC0000409）。两次中有一次不改变该类别时，名字被正常接受，以后一个为准。

| 环境 | `/MT` | `/MD`（系统 `ucrtbase.dll`） |
|---|---|---|
| Windows Server 2025 Datacenter 10.0.26100.33828，MSVC 14.52.37025，SDK 10.0.26100.0 | 崩溃 | 崩溃 |
| Windows Server 2022 Datacenter 10.0.20348.5870，MSVC 14.44.35207，SDK 10.0.26100.0 | 崩溃 | 崩溃 |

12 个含重复类别的名字 × 4 种调用（`_wsetlocale`、窄 `setlocale`、`_wcreate_locale`、per-thread 模式下的 `_wsetlocale`）：两次都改变该类别的 9 个名字共崩溃 36 次，另外 3 个名字正常接受。本机 xwin 静态 UCRT 加 Wine 下 `/MT` 同样崩溃；Wine 下 `/MD` 用的是 Wine 自己的 `ucrtbase.dll`，不复现。

根因分析和复现程序已随报告提交给 MSRC，案件公开（修复发布或结案）之前不收入本仓库。报告中的影响类型选 Denial of Service，攻击向量选 Local，并说明了可能的释放后使用，以及应用把外部输入转给 `setlocale` 时的场景；Windows Insider Canary 未测。

### IOv2 的处理

**不受影响，无需规避。**

- `clocale_wrapper` 在调用 CRT 之前，用自己的检查器验证复合名，含重复类别的名字直接抛 `io_error`，不交给 CRT。fuzz 的"重复"一类输入全部被拒绝，没有崩溃。
- 因此"拒绝重复类别"在 Windows 上是承重的防线（条目 62）。将来若照 glibc 放宽，必须由 IOv2 逐类别设置，不能把这样的名字原样交给 CRT。
- 修复发布后，可用原来的探针在新的 Windows 镜像上重跑这 12 个名字，作为独立核实。

---

## English

### Created at

2026-12-09. Found through C2 R-6 under "needs a real machine" in the fourth `common/` review round; see the fourth round's correction to entry 62 in `notes/checked-epoch-02.md`, entry 86, and the fourth round's "real-machine checks". The reviewer found it under Wine, and it was reproduced on real Windows on GitHub Actions. Because the process takes an access violation, the reproducer should not be made public before it is known whether this is only a denial of service. So it went to MSRC's private channel rather than the public Developer Community.

### Current status

`Reported`, just submitted (checked 2026-12-09). Only the submitter can see the case, in the MSRC Researcher Portal. The portal and its notification emails are authoritative; this file is updated when the maintainer passes on a change.

### Bug description

When a compound locale name passed to `setlocale`, `_wsetlocale`, `_create_locale` or `_wcreate_locale` (with `LC_ALL`) gives the same category twice, and both settings change that category, the process takes an access violation (0xC0000005) or is terminated (0xC0000409). If one of the two settings does not change the category, the name is accepted and the later setting wins.

| Environment | `/MT` | `/MD` (system `ucrtbase.dll`) |
|---|---|---|
| Windows Server 2025 Datacenter 10.0.26100.33828, MSVC 14.52.37025, SDK 10.0.26100.0 | crashes | crashes |
| Windows Server 2022 Datacenter 10.0.20348.5870, MSVC 14.44.35207, SDK 10.0.26100.0 | crashes | crashes |

12 names containing a repeated category × 4 calls (`_wsetlocale`, narrow `setlocale`, `_wcreate_locale`, and `_wsetlocale` in per-thread mode): the 9 names in which both settings change the category crashed 36 times in all, and the other 3 names were accepted. The static UCRT from xwin under Wine crashes the same way with `/MT`. Under Wine, `/MD` uses Wine's own `ucrtbase.dll` and does not reproduce it.

The root cause analysis and the reproducer went to MSRC with the report. They stay out of this repository until the case is public, through a fix or its closure. The report gives the impact as Denial of Service and the attack vector as Local, and describes the possible use after free and the scenario of an application that passes outside input to `setlocale`. Windows Insider Canary was not tested.

### What IOv2 does

**Not affected; no workaround needed.**

- `clocale_wrapper` checks a compound name with its own checker before calling the CRT, and throws `io_error` for one with a repeated category instead of passing it on. Every input in the fuzz run's "repeated" class was rejected, with no crash.
- On Windows, rejecting repeated categories is therefore a load-bearing defense (entry 62). If this is ever relaxed to match glibc, IOv2 has to set the categories one at a time, and must not pass such a name to the CRT as it is.
- Once a fix ships, rerunning the original probe's 12 names on a newer Windows image gives an independent check.
