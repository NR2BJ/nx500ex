#!/bin/sh
# 메뉴 "항상 어둡게" 체크박스 (켬): 화면 전체를 반투명 검정 (bin/nxosd box) 으로 덮어 conf/screen_dim_pct % 밝기 (기본 20) 로 둔다.
# 번인 방지용. 화면 끄기와 달리 키를 눌러도 걷히지 않고, 입력을 가로채지 않아 그대로 조작할 수 있다. 끄려면 체크를 푼다 (off_screen_dimhold.sh).
# auto 에 있으면 부팅 때마다 켜진다. 화면 끄기 (검은 창) 는 이 위에 따로 뜬다. 밝기 값을 바꾸면 체크를 껐다 켜야 반영된다.
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
sh "$D/scripts/off_screen_dimhold.sh"
"$D/bin/busybox" setsid "$D/bin/nxosd" box 0 0 720 480 $(dim_argb) 86400 < /dev/null > /dev/null 2>&1 &
echo $! > /tmp/nx500ex-dimhold.pid
exit 0
