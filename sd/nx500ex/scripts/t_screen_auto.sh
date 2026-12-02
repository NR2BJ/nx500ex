#!/bin/sh
# 동작: 자동 화면 끄기 켜고 끄기 (메뉴 체크박스와 같음)
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
toggle screen_auto "자동 화면 끄기"
