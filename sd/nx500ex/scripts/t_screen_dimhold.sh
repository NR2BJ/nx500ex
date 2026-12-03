#!/bin/sh
# 동작: 항상 어둡게 켜고 끄기 (메뉴 체크박스와 같음)
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
toggle screen_dimhold "항상 어둡게"
