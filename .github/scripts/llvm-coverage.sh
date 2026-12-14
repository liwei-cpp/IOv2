#!/usr/bin/env bash
# Turns the .profraw files a clang coverage run left under <build>/profiles
# into an LCOV report of the repo's own headers, as the gcc coverage job's lcov
# steps do for gcov. Used by the macOS and Windows (clang-cl) coverage steps in
# ci.yml; runs in Git Bash on Windows.
#
#   llvm-coverage.sh <build dir> <output .info>
#
# LLVM_PROFDATA and LLVM_COV name the tools (default: llvm-profdata, llvm-cov);
# they must come from the LLVM that compiled the tests, as the raw profile
# format changes between versions.
set -euo pipefail

build=$1
out=$2
profdata=${LLVM_PROFDATA:-llvm-profdata}
cov=${LLVM_COV:-llvm-cov}

# Relative paths from here on: native Windows tools get no MSYS path to
# misread, and the file list stays short.
out_abs="$(cd "$(dirname "$out")" && pwd)/$(basename "$out")"
cd "$build"

# A list file, not arguments: every death test and forked child writes a
# profile of its own, and a Windows command line holds only so many.
find profiles -name '*.profraw' > profraw.list
n=$(wc -l < profraw.list)
[ "$n" -gt 0 ] || { echo "[!] no .profraw under $build/profiles"; exit 1; }
echo "merging $n raw profiles"
# --failure-mode=all: a profile that cannot be read is reported and skipped,
# and only none at all is an error. The partial-write tests run under an
# RLIMIT_FSIZE that cuts their processes' profiles off after a few bytes; gcov
# loses those processes' counts on Linux the same way.
"$profdata" merge -sparse --failure-mode=all -f profraw.list -o coverage.profdata

# Every instrumented binary the suites ran: the test executables and the
# plugins they load. A binary built without coverage contributes nothing.
objects=()
while IFS= read -r f; do objects+=("$f"); done < <(
  find bin -maxdepth 1 -type f \
       \( -name 'test_*.exe' -o -name '*.dll' -o -name '*.dylib' -o -name '*.so' \
          -o \( -name 'test_*' -not -name '*.*' -perm -u+x \) \) | sort)
[ "${#objects[@]}" -gt 0 ] || { echo "[!] no test binaries under $build/bin"; exit 1; }
args=("${objects[0]}")
for f in "${objects[@]:1}"; do args+=(-object "$f"); done

# llvm-cov warns that thousands of functions "have mismatched data". Those are
# the copies of one inline function that differ between translation units or
# binaries (a header's code can depend on what was included before it): the
# profile holds the counts of the copy each binary kept, and the other copies'
# records are skipped. The same lines are reported through the copy that ran.
"$cov" export -format=lcov -instr-profile=coverage.profdata "${args[@]}" > coverage.full.info

# Only the repo's headers, under the repo-relative path Codecov files them by.
# The paths are as the compiler saw them: absolute, and on Windows with
# backslashes. Everything else -- tests, GoogleTest, the standard library,
# Botan -- is dropped, as lcov --extract does on Linux.
awk '
  /^SF:/ {
    p = substr($0, 4)
    gsub(/\\/, "/", p)
    keep = match(p, /\/include\/IOv2\//)
    if (keep) print "SF:" substr(p, RSTART + 1)
    next
  }
  keep { print }
  /^end_of_record$/ { keep = 0 }
' coverage.full.info > "$out_abs"

files=$(grep -c '^SF:' "$out_abs" || true)
[ "$files" -gt 0 ] || { echo "[!] the report has no file under include/IOv2"; exit 1; }
echo "$files headers in $out"
