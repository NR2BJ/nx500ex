#!/bin/sh
# 자동 화면 끄기의 감시 루프 (screen_auto.sh 가 띄운다). 입력이 N 초 없으면 screen_off.sh 를 불러 화면을 덮고, 걷히면 다시 센다.
# 입력: 키와 다이얼 (event0, event1), 터치 (event2). bin/nxwake 가 N 초 안에 입력이 오면 0, 안 오면 1 로 끝난다.
# 덮지 않는 때: 작업 중 (인터벌, 벌브 등. 그쪽은 "작업 중 화면 끄기" 가 따로 있다), 웹 원격으로 라이브 뷰를 보는 중, 메뉴가 떠 있을 때,
#   동영상 녹화 중, 이미 덮여 있을 때. 그때는 다음 N 초를 다시 기다린다.
# N 은 돌 때마다 conf/screen_auto_sec 를 다시 읽는다 (메뉴에서 바꾸면 다음 차례부터 적용).
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
PID=/tmp/nx500ex-screenauto.pid
echo $$ > $PID
WPID=""
trap '[ -n "$WPID" ] && kill $WPID 2>/dev/null; exit 0' TERM INT HUP
alive() { [ -f "$1" ] && [ -d "/proc/$(cat "$1" 2>/dev/null)" ]; }
busy() {
  job_running && return 0
  alive /tmp/nx500ex-webstream.pid && return 0
  alive /tmp/nx500ex-menu.pid && return 0
  alive /tmp/nx500ex-screenoff.pid && return 0
  [ -f /tmp/nx500ex-blackout.pid ] && return 0
  [ "$(cat /sys/kernel/debug/pmu/hevc/state 2>/dev/null)" = ON ] && return 0
  return 1
}
jlog "screen auto start ($(conf_get screen_auto_sec 60 10 3600)s)"
while :; do
  N=$(conf_get screen_auto_sec 60 10 3600)
  NXWAKE_TOUCH=1 "$D/bin/nxwake" 0 "$N" &
  WPID=$!
  wait $WPID; R=$?
  WPID=""
  [ "$R" = 1 ] || { [ "$R" = 0 ] || sleep 2; continue; }      # 0 = 입력이 있었음. 그 밖 (nxwake 실패) 은 잠깐 쉬고 다시
  busy && continue
  # 화면을 덮고, 걷힐 때까지 기다린다 (터치로도 걷히게 NXWAKE_TOUCH 를 넘긴다)
  NXWAKE_TOUCH=1 sh "$D/scripts/screen_off.sh" &
  WPID=$!
  wait $WPID
  WPID=""
done
