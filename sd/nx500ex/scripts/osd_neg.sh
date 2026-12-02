#!/bin/sh
# 메뉴 화면 보조의 "네거 미리보기" 체크박스 (켬). 실제 동작은 osd.sh
exec sh "${NX500EX:-/mnt/mmc/nx500ex}/scripts/osd.sh" on neg
