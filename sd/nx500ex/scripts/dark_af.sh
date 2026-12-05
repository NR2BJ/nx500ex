#!/bin/sh
# 어두운 곳 AF (느린 정밀 AF): 초점 모터를 직접 옮기며 라이브 뷰의 선명도를 재서 가장 선명한 자리에 세우고 초점을 잠근다.
# 삼각대용이다 (45초 ~ 1분 15초 걸리고 그동안 카메라와 대상이 움직이면 안 된다). 순정 AF 가 헤매다 포기하는 대상 (어둡고 밋밋한 것) 을 위한 것.
#   dark_af.sh        찾고 잠근다 (촬영 서비스의 MF 를 켜 둔다: 반셔터를 눌러도 초점을 다시 잡지 않는다)
#   dark_af.sh off    잠금을 푼다 (전원을 꺼도 풀린다)
# 재는 것은 bin/nxfocus (tools/focus/nxfocus.c). 재는 영역은 화면 가운데이고 크기는 메뉴의 "재는 영역" (conf/dark_af_area, 화면의 %, 기본 33).
# 그 영역에 무늬가 없으면 (초점을 옮겨도 선명도가 안 변하면) 화면의 90% 로 넓혀 맞추고 그렇게 했다고 알린다.
# 한계 (2026-12-05 실기, docs/research/2026-12-05-dark-af.md):
#   - 라이브 뷰에 보이는 만큼만 잰다. M 모드에서 ISO 를 낮게 고정하면 라이브 뷰가 새까매져 못 재므로 찾는 동안만 ISO 를 자동으로 바꿨다 되돌린다.
#     그래도 화면이 새까마면 (프레임이 안 바뀌거나 평균 밝기 1/255 미만) 실패로 끝난다. 밝기 2/255 인 화면은 된다 (여러 장을 더해 잰다).
#   - 잠근 동안에는 카메라의 초점 모드가 MF 로 읽힌다 (st cap capt mf on 의 효과). 그래서 다시 찾을 때는 먼저 잠금을 푼다.
#   - 렌즈 스위치가 AF 일 때만 (MF 에서 모터 명령은 촬영 서비스를 죽인다). 녹화 중과 촬영 작업 중에는 안 한다.
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
if [ "$1" = off ]; then
  st cap capt mf off > /dev/null 2>&1; rm -f /tmp/nx500ex-daf.lock
  popup "초점 잠금 풂" 2; jlog "dark_af unlock"; exit 0
fi
job_running && { popup "다른 작업 중" 3; exit 0; }
[ "$(cat /sys/kernel/debug/pmu/hevc/state 2>/dev/null)" = ON ] && { popup "녹화 중에는 못 함" 2; exit 0; }
# 잠겨 있으면 (초점 모드가 MF 로 읽힌다) 풀고 본다
[ -f /tmp/nx500ex-daf.lock ] && { st cap capt mf off > /dev/null 2>&1; rm -f /tmp/nx500ex-daf.lock; sleep 0.7; }
focus_is_af || { popup "AF 렌즈, 렌즈 스위치 AF<br>에서만 됩니다" 3; exit 0; }
[ -x "$D/bin/nxfocus" ] || { popup "bin/nxfocus 없음" 3; exit 0; }
PCT=$(conf_get dark_af_area 33 20 90)
W=$((720 * PCT / 100 / 2 * 2)); H=$((480 * PCT / 100 / 2 * 2))
popup "초점 찾는 중 (1분쯤)<br>카메라를 움직이지 마세요<br>(EV 두번=중단)" 4
(
  iso_hex() { st cap capdtm getusr ISO 2>/dev/null | tr -d '\000\r' | sed -n 's/.*(\(0x[0-9a-fA-F]*\)).*/\1/p' | tail -1; }
  ISO0=""; CH=""
  fin() { [ -n "$CH" ] && kill $CH 2>/dev/null; [ -n "$ISO0" ] && st cap capdtm setusr ISO $ISO0 > /dev/null 2>&1; }
  trap 'trap "" TERM; fin; st cap capt mf off > /dev/null 2>&1; jlog "dark_af stopped"; rm -f $JOBPID /tmp/nx500ex-daf.out; exit 0' TERM
  # M 모드에서 ISO 가 고정이면 라이브 뷰가 노출대로 어두워진다: 찾는 동안만 자동으로
  if [ "$(dial)" = DIALMODE_MANUAL ]; then
    _i=$(iso_hex)
    case "$_i" in 0x50000|'') ;; *) ISO0=$_i; st cap capdtm setusr ISO 0x50000 > /dev/null 2>&1; sleep 2 ;; esac
  fi
  st cap capt mf on > /dev/null 2>&1; sleep 0.5      # 찾는 동안과 그 뒤에 카메라가 초점을 다시 잡지 않게
  "$D/bin/nxfocus" af $W $H > /tmp/nx500ex-daf.out 2>&1 &
  CH=$!; wait $CH; RC=$?; CH=""
  R=$(grep '^RESULT' /tmp/nx500ex-daf.out | tail -1)
  jlog "dark_af area=${PCT}% iso0=${ISO0:-auto} $(grep '^range' /tmp/nx500ex-daf.out | tail -1) | $R"
  fin
  if [ "$RC" = 0 ]; then
    P=$(echo "$R" | sed -n 's/.* pos=\([0-9]*\).*/\1/p')
    : > /tmp/nx500ex-daf.lock
    case "$R" in
      *" rect=1 "*) popup "초점 맞춤 (위치 $P), 잠금<br>가운데에 무늬가 없어<br>화면 전체로 맞춤" 5 ;;
      *) popup "초점 맞춤 (위치 $P), 잠금<br>풀기: 촬영 도구 > 어두운 곳 AF" 4 ;;
    esac
  else
    st cap capt mf off > /dev/null 2>&1
    case "$R" in
      *dark*) popup "실패: 화면이 너무 어두움<br>(처음 위치로 돌아감)" 4 ;;
      *flat*) popup "실패: 대상이 너무 밋밋함<br>(처음 위치로 돌아감)" 4 ;;
      *) popup "실패 (초점 위치를 못 읽음)" 4 ;;
    esac
  fi
  rm -f $JOBPID /tmp/nx500ex-daf.out
) < /dev/null > /dev/null 2>&1 &
echo $! > $JOBPID
