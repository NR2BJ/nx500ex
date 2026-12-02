#!/bin/sh
# 동작: 채널 히스토그램 켜고 끄기 (필름 스캔용). 화면 보조의 "채널 히스토그램" 체크박스와 같다 (osd.sh 의 rgb).
# 값은 표시용 라이브 뷰 (화이트밸런스와 톤 커브가 들어간 뒤) 기준이라 RAW 의 클리핑과는 다를 수 있다.
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
toggle osd_rgb "채널 히스토그램"
