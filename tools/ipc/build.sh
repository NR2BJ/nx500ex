#!/bin/sh
# nxcc, nxee 빌드 (zig, 정적 ARM). 결과: sd/nx500ex/bin/nxcc, sd/nx500ex/bin/nxee
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
command -v zig > /dev/null || { echo "zig 가 없습니다: brew install zig"; exit 1; }
for n in nxcc nxee; do
  zig cc -target arm-linux-musleabi -mcpu=generic+v7a -O2 -static -Wall -Wextra -s -o "$HERE/../../sd/nx500ex/bin/$n" "$HERE/$n.c"
  ls -la "$HERE/../../sd/nx500ex/bin/$n"
done
