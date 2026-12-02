#!/bin/sh
# 채널별 히스토그램: 화면 오른쪽 아래에 R, G, B 히스토그램과 채널별 최댓값, 클리핑 비율 (250 이상) 을 띄운다 (bin/nxosd hist, tools/nxosd).
# 필름 스캔용 (순정 라이브 뷰는 통합 히스토그램만 보여 준다). 다시 실행하면 끈다. 촬영 도구 메뉴의 버튼과 키 설정의 동작 (rgbhist).
# 값은 표시용 라이브 뷰 (화이트밸런스와 톤 커브가 들어간 뒤) 기준이라 RAW 의 클리핑과는 다를 수 있다.
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
PID=/tmp/nx500ex-rgbhist.pid
if [ -f $PID ] && [ -d /proc/$(cat $PID) ]; then
  kill $(cat $PID) 2>/dev/null; rm -f $PID; exit 0
fi
[ -x "$D/bin/nxosd" ] || { popup "nxosd 없음" 2; exit 0; }
nice -n 10 "$D/bin/nxosd" hist 0 < /dev/null > /dev/null 2>&1 &
echo $! > $PID
exit 0
