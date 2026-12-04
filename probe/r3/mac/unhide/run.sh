#!/bin/bash
# Build and run on macOS (real machine) or Linux. Usage: run.sh /path/to/IOv2/include
set -u
INC=${1:?include dir}
CXX=${CXX:-clang++}
if [ "$(uname)" = Darwin ]; then EXT=dylib; SH="-dynamiclib"; else EXT=so; SH="-shared -fPIC"; fi
F="-std=c++23 -O1 -D_POSIX_C_SOURCE=200809L"
$CXX $F $SH -I"$INC" p_plugin.cpp -o p_plain.$EXT || exit 1
$CXX $F $SH -DWITH_IOV2 -I"$INC" p_plugin.cpp -o p_iov2.$EXT || exit 1
$CXX $F $SH -DWITH_IOV2 -I"$PWD/mut" -I"$INC" p_plugin.cpp -o p_fixed.$EXT || exit 1
$CXX $F $SH q_plugin.cpp -o q.$EXT || exit 1
$CXX -std=c++23 -O1 host.cpp -o host || exit 1
for p in p_plain p_iov2 p_fixed; do ./host "$PWD/$p.$EXT" "$PWD/q.$EXT" L; done
./host "$PWD/p_plain.$EXT" "$PWD/q.$EXT" G
