#!/usr/bin/env bash
# 把 notes/ 下的审查命令安装到本仓库的 .claude/commands/。
# 用法：bash notes/review-install.sh
# 修改 notes/ 下的命令文件后，重新运行一次。
set -euo pipefail

commands=(review-full review-diff review-decide review-rework)

die() { printf '错误：%s\n' "$*" >&2; exit 1; }

[ $# -eq 0 ] || die "不接受参数。用法：bash notes/review-install.sh"

src=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
root=$(git -C "$src" rev-parse --show-toplevel 2>/dev/null) || die "$src 不在 git 仓库中"
root=$(cd -- "$root" && pwd -P)
[ "$src" = "$root/notes" ] || die "请把这些文件放在 $root/notes/ 下（当前在 $src）"
dest="$root/.claude/commands"

# 先检查齐全再复制，避免只装上一部分。
[ -f "$src/rules.md" ] || die "缺少 $src/rules.md"
for c in "${commands[@]}"; do
    [ -f "$src/$c.md" ] || die "缺少 $src/$c.md"
done

mkdir -p -- "$dest" "$src/review" "$root/.review/runs"
for c in "${commands[@]}"; do
    if [ ! -e "$dest/$c.md" ]; then
        cp -- "$src/$c.md" "$dest/$c.md"
        echo "已安装 /$c"
    elif cmp -s -- "$src/$c.md" "$dest/$c.md"; then
        echo "无变化 /$c"
    else
        cp -- "$dest/$c.md" "$dest/$c.md.bak"
        cp -- "$src/$c.md" "$dest/$c.md"
        echo "已更新 /$c（旧版存为 $c.md.bak）"
    fi
done

# 个人工具的产物不进 .gitignore（见该文件开头的说明），只在本地排除。
for p in /.review/ /.claude/commands/; do
    git -C "$root" check-ignore -q "${p#/}x" ||
        echo "提醒：${p#/} 没有被 git 忽略，建议在 .git/info/exclude 中加一行 $p"
done
if git -C "$root" check-ignore -q notes/review/x/state.md; then
    echo "提醒：notes/review/ 被 git 忽略了，审查状态将无法提交"
fi
cat <<'EOF'

完成。请重新启动 claude，输入 /review- 应能看到这些命令：

  /review-full   <文件>...               审全量，用于新代码
  /review-diff   <文件>...               只审上次之后的改动
  /review-decide <文件>...               判断下一步：全量、diff 还是停止
  /review-rework <大改前的 commit>       引入大功能后，更新各模块的契约与状态

常用流程：full → 修复 → decide → 按结论继续
中断后：  claude -c，然后输入“继续”
详细说明：notes/review-usage.md
EOF
