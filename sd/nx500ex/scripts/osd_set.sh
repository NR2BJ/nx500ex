#!/bin/sh
# 화면 보조의 값 고르기: osd_set.sh crop <가로/세로 x 1000>  크롭 비율을 정하고 크롭 마크를 켠다 (체크박스 표식도 켬)
#                        osd_set.sh lzero   지금 좌우, 앞뒤 기울기를 수평계의 0 으로 삼는다 (수평으로 놓고 누른다. 10도 안쪽만). osd_set.sh lzero0 은 영점 지움
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
case "$1" in
  crop)
    conf_set osd_crop "$2"
    [ -f "$D/scripts/auto/osd_crop.sh" ] || { cp "$D/scripts/osd_crop.sh" "$D/scripts/auto/osd_crop.sh"; sync; }
    sh "$D/scripts/osd.sh" on crop "$2" ;;
  lzero)
    set -- $("$D/bin/nxosd" level0 2> /dev/null)
    case "$1$2" in ''|*[!0-9]*) popup "가속도계를 못 읽음" 3; exit 0 ;; esac
    [ -n "$2" ] || { popup "가속도계를 못 읽음" 3; exit 0; }
    # 센서가 몸체에 붙은 오차를 잡는 것이라 10도 안쪽만 받는다 (카메라를 든 채로 누르면 엉뚱한 값이 영점이 된다)
    for _v in $1 $2; do
      [ $_v -ge 900 ] && [ $_v -le 1100 ] || { popup "너무 기울어 있음 (수평으로 놓고 누르기)" 3; exit 0; }
    done
    conf_set osd_lzero "$1"; conf_set osd_pzero "$2"
    grep -q level /tmp/nx500ex-osd.flags 2> /dev/null && sh "$D/scripts/osd.sh" on level
    deg() { _d=$(($1 - 1000)); _s=""; [ $_d -lt 0 ] && { _s=-; _d=$((-_d)); }; echo "${_s}$((_d / 10)).$((_d % 10))"; }
    popup "수평계 영점: 좌우 $(deg $1)도, 앞뒤 $(deg $2)도를 0 으로" 3 ;;
  lzero0)
    rm -f "$D/conf/osd_lzero" "$D/conf/osd_pzero"; sync
    grep -q level /tmp/nx500ex-osd.flags 2> /dev/null && sh "$D/scripts/osd.sh" on level
    popup "수평계 영점 지움" 2 ;;
esac
exit 0
