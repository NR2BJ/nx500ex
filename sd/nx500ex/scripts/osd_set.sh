#!/bin/sh
# 화면 보조의 값 고르기: osd_set.sh crop <가로/세로 x 1000>  크롭 비율을 정하고 크롭 마크를 켠다 (체크박스 표식도 켬)
#                        osd_set.sh lzero   지금 기울기를 수평계의 0 으로 삼는다 (순정 수평계로 수평을 맞춘 채 누른다). osd_set.sh lzero0 은 영점 지움
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
case "$1" in
  crop)
    conf_set osd_crop "$2"
    [ -f "$D/scripts/auto/osd_crop.sh" ] || { cp "$D/scripts/osd_crop.sh" "$D/scripts/auto/osd_crop.sh"; sync; }
    sh "$D/scripts/osd.sh" on crop "$2" ;;
  lzero)
    Z=$("$D/bin/nxosd" level0 2> /dev/null)
    case "$Z" in ''|*[!0-9]*) popup "가속도계를 못 읽음" 3; exit 0 ;; esac
    conf_set osd_lzero "$Z"
    grep -q level /tmp/nx500ex-osd.flags 2> /dev/null && sh "$D/scripts/osd.sh" on level
    _d=$((Z - 1000)); _s=""; [ $_d -lt 0 ] && { _s=-; _d=$((-_d)); }
    popup "수평계 영점: 센서 값 ${_s}$((_d / 10)).$((_d % 10))도를 0 으로" 3 ;;
  lzero0)
    rm -f "$D/conf/osd_lzero"; sync
    grep -q level /tmp/nx500ex-osd.flags 2> /dev/null && sh "$D/scripts/osd.sh" on level
    popup "수평계 영점 지움" 2 ;;
esac
exit 0
