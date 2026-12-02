#!/bin/sh
# 모션 감지 촬영: 라이브 뷰가 바뀌면 (무언가 지나가면) 한 장 찍는다. 삼각대에 세워 두고 쓴다.
# 감지는 bin/nxosd motion (라이브 뷰 밝기 평면을 90x60 칸으로 줄여 0.1초 전과 비교, tools/nxosd/motion.inc).
# 민감도 1~5 (conf/motion_sens, 기본 3): 바뀐 칸이 화면의 5%, 2%, 1%, 0.5%, 0.2% 이상이면 촬영.
# 장수 (conf/motion_count, 0 = 중단할 때까지), 촬영 뒤 쉬는 시간 (conf/motion_gap 초),
# 구역 (conf/motion_zone 1 = 가운데 절반만), 밝기 급증 (conf/motion_flash N: 평균 밝기가 N 넘게 오르면 촬영. 번개, 불꽃. 0 = 끔).
# 인터벌처럼 반셔터를 누른 채 두고 셔터만 누른다: 시작할 때 한 번 초점과 노출이 잡히고 그 뒤로는 다시 잡지 않아 늦지 않게 찍힌다.
# 처음 한 번은 nxosd 가 1.5초 조용해질 때까지 기다리며 잡음 크기를 잰다 (그동안 화면 밖으로 비켜난다).
# 두 번째 장부터는 조용해지기를 기다리지 않고 (arm=0) 라이브 뷰가 다시 흐르면 0.5초 뒤 바로 감시한다: 대상이 계속 움직이면 쉬는 시간마다 계속 찍힌다.
# (전에는 매번 조용해지기를 기다려서, 계속 움직이면 문턱만 올라가 두 장 뒤로 안 찍혔다. 2026-12-02 사용자 실기)
# P/A/S 모드의 자동 노출 변화, 깜빡이는 조명, 어두운 곳의 잡음은 움직임으로 잡힐 수 있다 (잡음은 nxosd 가 문턱을 올려 맞춘다).
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
job_running && { popup "다른 작업 중" 3; exit 0; }
screen_wake   # 화면 끄기 중이면 걷고 진행: 검은 창이 떠 있으면 팝업이 닫힌 뒤 셔터 키가 안 먹어 첫 장이 안 찍힌다 (2026-12-02 실기)
SENS=$(conf_get motion_sens 3 1 5)
C=$(conf_get motion_count 20 0 999)
GAP=$(conf_get motion_gap 2 0 600)
ZONE=$(conf_get motion_zone 0 0 1)
FLASH=$(conf_get motion_flash 0 0 60)
case "$SENS" in 1) PM=50 ;; 2) PM=20 ;; 4) PM=5 ;; 5) PM=2 ;; *) PM=10 ;; esac
if silent_on && [ "$(shutter_idx)" -lt $SILENT_MIN_IDX ] 2>/dev/null; then
  popup "무음: 1/5초보다 느린 셔터 불가<br>셔터를 빠르게 하세요" 4; exit 0
fi
if [ "$C" -eq 0 ]; then CN=계속; else CN=${C}장; fi
popup "모션 감지 민감도 $SENS, $CN<br>3초 뒤 시작 (EV 두번=중단)" 3
OUT=/tmp/nx500ex-motion.out
(
  MP=""
  fin() { [ -n "$MP" ] && kill $MP 2>/dev/null; keys_release; lcd_restore; drive_restore; group_done; rm -f $JOBPID $OUT $OUT.err; }
  trap 'trap "" TERM; jlog "motion stopped after $k"; fin; exit 0' TERM
  k=0; miss=0; THR=""
  sleep 4
  drive_save; drive_single
  group_mark
  s1_hold; sleep 1
  W=$(shot_wait)
  jlog "motion start sens=$SENS pm=$PM count=$C gap=$GAP zone=$ZONE flash=$FLASH wait=${W}s"
  lcd_dark
  while [ "$C" -eq 0 ] || [ $k -lt "$C" ]; do
    "$D/bin/nxosd" motion pm=$PM zone=$ZONE flash=$FLASH ${THR:+thr=$THR arm=0} > $OUT 2> $OUT.err &
    MP=$!; wait $MP; rc=$?; MP=""
    if [ $rc -ne 0 ]; then
      jlog "motion: detector ended rc=$rc"; fin
      [ $rc -eq 2 ] && popup "라이브 뷰를 못 읽음" 3
      exit 0
    fi
    _t=$(sed -n 's/.* thr \([0-9]*\).*/\1/p' $OUT); [ -n "$_t" ] && THR=$_t
    _n=$(dcim_count); s2_click
    if wait_file $_n $W; then
      k=$((k + 1)); miss=0
      jlog "motion shot $k: $(cat $OUT) ($(tail -n 1 $OUT.err))"
    else
      miss=$((miss + 1)); jlog "motion: trigger but no photo ($(cat $OUT)) miss=$miss"
      # 반셔터가 풀렸을 수 있다 (초점 실패 등): 다시 눌러 본다. 세 번 연달아 안 찍히면 중단
      [ $miss -ge 3 ] && { fin; jlog "motion stopped: no photo 3 times"; popup "사진이 안 찍혀 중단" 3; exit 0; }
      keys_release; sleep 0.5; s1_hold; sleep 1
    fi
    _g=$GAP; while [ $_g -gt 0 ]; do sleep 1; _g=$((_g - 1)); done
  done
  fin; jlog "motion done $k"
  popup "모션 감지 끝 (${k}장)" 3
) < /dev/null > /dev/null 2>&1 &
echo $! > $JOBPID
