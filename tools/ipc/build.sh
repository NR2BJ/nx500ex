#!/bin/sh
# nxcc 빌드 (zig, 정적 ARM). 결과: sd/nx500ex/bin/nxcc
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
command -v zig > /dev/null || { echo "zig 가 없습니다: brew install zig"; exit 1; }
zig cc -target arm-linux-musleabi -mcpu=generic+v7a -O2 -static -Wall -Wextra -s -o "$HERE/../../sd/nx500ex/bin/nxcc" "$HERE/nxcc.c"
ls -la "$HERE/../../sd/nx500ex/bin/nxcc"
