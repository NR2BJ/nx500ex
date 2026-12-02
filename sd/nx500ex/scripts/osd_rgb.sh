#!/bin/sh
# 메뉴 화면 보조의 "채널 히스토그램" 체크박스 (켬). 실제 동작은 osd.sh
exec sh "${NX500EX:-/mnt/mmc/nx500ex}/scripts/osd.sh" on rgb
