#!/bin/sh
# 화면 끄기: 화면 전체를 검은 창 (bin/blackout, NX-KS) 으로 덮고 아무 키나 눌릴 때까지 기다렸다가 걷는다 (bin/nxwake, tools/nxwake).
# AMOLED 라 검은 화소는 꺼진 것과 같아 번인과 열이 줄어든다. (st app bb lcd off 는 효과 없음, 2026-10-18 실기)
# 메뉴 더 보기의 "화면 끄기" 버튼과 키 설정의 동작 (screen_off). 반셔터, 메뉴, 십자 등 어떤 키든 누르면 걷힌다.
# 메뉴 "끄는 대신 어둡게" 가 켜져 있으면 완전히 덮지 않고 아주 어둡게만 한다 (화면을 보면서 번인만 줄이고 싶을 때).
# 카메라 자체 절전 (자동 전원 끄기) 은 그대로 돈다. 안전: 최대 4 시간 뒤에는 키가 없어도 걷는다. 이미 덮는 중이면 걷는 쪽으로 동작.
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
PID=/tmp/nx500ex-screenoff.pid
restore() { [ -f /tmp/nx500ex-blackout.pid ] && kill $(cat /tmp/nx500ex-blackout.pid) 2>/dev/null; rm -f /tmp/nx500ex-blackout.pid /tmp/nx500ex-blackout.job /tmp/nx500ex-blackout.dim $PID; }
if [ -f $PID ] && [ -d /proc/$(cat $PID) ]; then
  kill $(cat $PID) 2>/dev/null; restore; exit 0
fi
echo $$ > $PID
sleep 0.3
if [ -f /tmp/nx500ex-blackout.pid ] && [ -d /proc/$(cat /tmp/nx500ex-blackout.pid) ]; then
  rm -f /tmp/nx500ex-blackout.job   # 촬영 작업이 띄운 검은 창이 이미 있다: 새로 띄우지 않고 넘겨받는다 (작업이 끝나도 안 걷힘, 키를 누르면 걷힘)
else
  cover_start   # 검은 창, 또는 "끄는 대신 어둡게" 가 켜져 있으면 반투명 검정 (common.sh)
fi
echo "$(date '+%Y-%m-%d %H:%M:%S') screen off" >> "$D/log/jobs.log"
# nxwake 를 뒤로 돌리고 기다린다: 이 스크립트가 밖에서 죽을 때 (다시 실행해 걷기, screen_wake) nxwake 도 같이 끝내려고.
# (앞에서 바로 돌리면 셸만 죽고 nxwake 가 4 시간 동안 남았다. 2026-12-02 실기: 남은 것 2개)
"$D/bin/nxwake" 500 14400 &
WPID=$!
trap 'kill $WPID 2>/dev/null; restore; exit 0' TERM INT HUP
wait $WPID
R=$?
restore
echo "$(date '+%Y-%m-%d %H:%M:%S') screen on (wake rc=$R)" >> "$D/log/jobs.log"; sync
exit 0
