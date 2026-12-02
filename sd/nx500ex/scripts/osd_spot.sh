#!/bin/sh
# 메뉴 화면 보조의 "스팟 미터" 체크박스 (켬). 실제 동작은 osd.sh
exec sh "${NX500EX:-/mnt/mmc/nx500ex}/scripts/osd.sh" on spot
