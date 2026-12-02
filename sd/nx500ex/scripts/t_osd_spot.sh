#!/bin/sh
# 동작: 스팟 미터 켜고 끄기 (메뉴 체크박스와 같음)
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
toggle osd_spot "스팟 미터"
