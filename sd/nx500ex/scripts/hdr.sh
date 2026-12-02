#!/bin/sh
# HDR 브라케팅: M 모드에서 셔터 속도만 바꿔 N 장 (N = conf/hdr_count 2~9, 기본 5. 간격 s = conf/hdr_ev).
# 지금 셔터를 가운데로 어두운 장부터 밝은 장으로. 홀수면 가운데 장이 지금 셔터, 짝수면 가운데가 두 장 사이 (2장, 2 EV 면 -1, +1).
# 셔터 속도 값(APPPREF_SHUTTER_SPEED_INDEX)은 1스톱 = 16 (실기 EXIF 확인: 1/30 기준 2 EV 간격이 1/500, 1/125, 1/30, 1/8, 1/2).
# 범위는 30초(-80) ~ 1/6000(200). 값은 log/jobs.log 에 남긴다.
# 드라이브는 그동안 단사로 바꿨다가 되돌린다.
# 셔터 값을 바꾼 뒤 화면 갱신(st app mode m)을 하면 눌러 둔 반셔터가 풀리는 것으로 보여(2026-10-19 실기: 첫 장 뒤 안 찍힘)
# 장마다 반셔터를 다시 누른다 (초점을 다시 잡음). 장마다 사진이 생겼는지 확인하고, 안 생기면(초점 실패) 중단한다.
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
job_running && { popup "다른 작업 중" 3; exit 0; }
screen_wake   # 화면 끄기 중이면 걷고 진행: 검은 창이 떠 있으면 팝업이 닫힌 뒤 셔터 키가 안 먹어 첫 장이 안 찍힌다 (2026-12-02 실기)
[ "$(dial)" = DIALMODE_MANUAL ] || { popup "M 모드에서 사용" 3; exit 0; }
E=$(conf_get hdr_ev 2 1 3)
N=$(conf_get hdr_count 5 2 9)
IDX=$(shutter_idx)
case "$IDX" in ''|*[!0-9-]*) popup "셔터 값을 읽지 못함" 3; exit 0 ;; esac
# ISO 자동이면 카메라가 셔터에 맞춰 ISO 를 바꿔 밝기가 같아진다 (2026-10-19 실기: 1/160 ISO1250, 1/40 ISO320, 1/10 ISO100)
ISO=$(iso_now)
jlog "hdr check iso=$ISO silent=$(silent_on && echo on || echo off) idx=$IDX"
case "$ISO" in *AUTO*) false ;; *) true ;; esac || { popup "ISO 자동에서는 HDR 불가<br>ISO 를 고정하세요" 4; exit 0; }
# 무음 셔터는 1/5 초보다 긴 노출이 막힌다. 가장 긴 장 (IDX - (N-1)/2 x 간격) 이 그보다 길면 거부
if silent_on && [ $((IDX - (N - 1) * 8 * E)) -lt $SILENT_MIN_IDX ]; then
  popup "무음: 1/5초보다 느린 장이 생김<br>가운데 셔터나 간격을 줄이세요" 4; exit 0
fi
H=$(( (N - 1) * E * 5 )); popup "HDR ${N}장 ±$((H / 10)).$((H % 10))EV (EV 두번=중단)" 2
(
  fin() { keys_release; lcd_restore; shutter_set $IDX; drive_restore; }
  trap 'trap "" TERM; fin; jlog "hdr stopped"; group_done; rm -f $JOBPID; exit 0' TERM
  S=$((8 * E))            # 반 간격 (1스톱 = 16)
  i=0
  drive_save; drive_single
  group_mark
  jlog "hdr start idx=$IDX n=$N ev=$E iso=$ISO"
  k=0
  while [ $k -lt $N ]; do
    e=$((2 * k - (N - 1)))  # 반 간격 단위의 자리. 음수가 어두운 쪽
    k=$((k + 1))
    v=$((IDX - e * S))      # 값이 클수록 빠른 셔터(어두움). 첫 장이 가장 어두운 장
    [ $v -gt 200 ] && v=200
    [ $v -lt -80 ] && v=-80
    shutter_set $v
    sleep 0.3
    # 기다릴 시간: 8초 + 노출 시간(1초 이상일 때)
    w=8; if [ $v -le 0 ]; then e2=1; n=$((-v)); while [ $n -ge 16 ]; do e2=$((e2 * 2)); n=$((n - 16)); done; w=$((10 + e2 * 2)); fi   # 장노출 노이즈 제거가 노출만큼 더 걸림 (2026-11-06)
    n0=$(dcim_count)
    s1_hold; sleep 0.5; s2_click; key release s1
    if ! wait_file $n0 $w; then
      fin; jlog "hdr stopped: no photo at shot=$k idx=$v (focus failed?)"
      popup "사진 없음 (초점 실패?), 중단" 3; group_done; rm -f $JOBPID; exit 0
    fi
    i=$((i + 1))
    jlog "hdr shot $k/$N half_ev=$((e * E)) idx=$v"
    [ $i -eq 1 ] && lcd_dark
  done
  fin; jlog "hdr done"
  popup "HDR 완료" 2
  group_done; rm -f $JOBPID
) < /dev/null > /dev/null 2>&1 &
echo $! > $JOBPID
