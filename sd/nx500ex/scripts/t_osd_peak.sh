#!/bin/sh
# 동작: 피킹 켜고 끄기 (메뉴 체크박스와 같음)
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
toggle osd_peak "피킹"
