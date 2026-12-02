#!/bin/sh
# 화면 보조의 값 고르기: osd_set.sh crop <가로/세로 x 1000>  크롭 비율을 정하고 크롭 마크를 켠다 (체크박스 표식도 켬)
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
case "$1" in
  crop)
    conf_set osd_crop "$2"
    [ -f "$D/scripts/auto/osd_crop.sh" ] || { cp "$D/scripts/osd_crop.sh" "$D/scripts/auto/osd_crop.sh"; sync; }
    sh "$D/scripts/osd.sh" on crop "$2" ;;
esac
exit 0
