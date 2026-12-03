#!/bin/sh
# 화면 보조 (bin/nxosd assist, tools/nxosd): 라이브 뷰 위에 제브라, 피킹, 격자 같은 보조 표시를 겹친다. 여러 개를 한꺼번에 켤 수 있다.
#   osd.sh on <이름> [값]   osd.sh off <이름>   osd.sh off all (메뉴의 "모두 끄기": 체크박스 표식도 지움)
# 이름: zebra (값 = 밝기 문턱 0~255) peak false grid crop (값 = 가로/세로 x 1000) rgb wave neg spot level (값 = 방향:좌우 영점:앞뒤 영점. 방향 1 그대로, 2 뒤집기)
# 켜 둔 것의 목록은 /tmp/nx500ex-osd.flags 한 줄 (쉼표로 구분). nxosd 가 1초마다 다시 읽고, 비면 스스로 끝난다.
# 메뉴 체크박스는 osd_<이름>.sh / off_osd_<이름>.sh 가 이 스크립트를 부른다 (켠 것은 scripts/auto 에 남아 다음 부팅에도 켜진다).
# 화면 끄기 (blackout) 중에는 nxosd 가 그리기를 쉰다 (끄는 대신 어둡게일 때는 쉬지 않고, 덮개 아래에서 같이 어두워진다). 값은 표시용 라이브 뷰 기준이라 RAW 와는 다를 수 있다.
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
FLAGS=/tmp/nx500ex-osd.flags
PID=/tmp/nx500ex-osd.pid
LOCK=/tmp/nx500ex-osd.lock
OP=$1; NAME=$2; VAL=$3
[ -n "$NAME" ] || exit 0
# 동시에 두 번 눌려도 목록이 꼬이지 않게 (mkdir 는 원자적)
_n=0; while ! mkdir $LOCK 2>/dev/null; do _n=$((_n + 1)); [ $_n -gt 20 ] && { rmdir $LOCK 2>/dev/null; break; }; sleep 0.1; done
trap 'rmdir $LOCK 2>/dev/null' EXIT
if [ "$NAME" = all ]; then
  rm -f "$D"/scripts/auto/osd_*.sh; sync
  NEW=""
else
  # 지금 목록에서 이 이름을 빼고, 켜는 것이면 다시 넣는다
  NEW=$(tr ',' '\n' < $FLAGS 2>/dev/null | grep -v -e "^$NAME\$" -e "^$NAME=" | grep . | tr '\n' ',')
  if [ "$OP" = on ]; then
    case "$NAME" in
      zebra) [ -n "$VAL" ] || VAL=$(( $(conf_get osd_zebra 92 50 100) * 255 / 100 )) ;;
      crop) [ -n "$VAL" ] || VAL=$(conf_get osd_crop 2390 500 4000) ;;
      level) [ -n "$VAL" ] || VAL="$(conf_get osd_level 1 1 2):$(conf_get osd_lzero 1000 900 1100):$(conf_get osd_pzero 1000 900 1100)" ;;   # 방향:좌우 영점:앞뒤 영점 (도 x 10 + 1000, osd_set.sh lzero 가 잼)
    esac
    NEW="$NEW$NAME${VAL:+=$VAL}"
  fi
  NEW=${NEW%,}
fi
echo "$NEW" > $FLAGS.tmp; mv $FLAGS.tmp $FLAGS      # /tmp 는 램 디스크라 덮어쓰는 이름 바꾸기가 안전하다 (SD 의 exFAT 과 다름)
if [ -n "$NEW" ]; then
  if ! { [ -f $PID ] && [ -d /proc/$(cat $PID) ]; }; then
    [ -x "$D/bin/nxosd" ] || { popup "nxosd 없음" 2; exit 0; }
    # 우선순위는 보통 (nice 0). nice 10 으로는 초당 3장, 보통이면 6~8장 (2026-12-02 실기). 카메라 앱은 nice -10 이라 밀리지 않는다
    "$D/bin/nxosd" assist $FLAGS < /dev/null > /dev/null 2>&1 &
    echo $! > $PID
  fi
else
  [ -f $PID ] && kill $(cat $PID) 2>/dev/null
  rm -f $PID
fi
exit 0
