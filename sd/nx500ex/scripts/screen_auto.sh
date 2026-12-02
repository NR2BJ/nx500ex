#!/bin/sh
# 메뉴 "자동 화면 끄기" 체크박스 (켬): 키, 다이얼, 터치가 conf/screen_auto_sec 초 (기본 60) 동안 없으면 화면을 검은 창으로 덮는다.
# 아무 키나 터치로 걷힌다. 실제 일은 screen_auto_loop.sh 가 뒤에서 한다 (이 파일은 그것을 띄우고 바로 끝난다. auto 에 있으면 부팅 때마다).
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
sh "$D/scripts/off_screen_auto.sh"
"$D/bin/busybox" setsid sh "$D/scripts/screen_auto_loop.sh" < /dev/null > /dev/null 2>&1 &
exit 0
