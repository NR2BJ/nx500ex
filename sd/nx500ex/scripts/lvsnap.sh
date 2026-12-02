#!/bin/sh
# 라이브 뷰 스냅: 지금 라이브 뷰 화면 (720x480) 을 JPEG 한 장으로 저장한다 (bin/nxweb -S). 셔터를 쓰지 않아 소리와 셔터 횟수가 없다.
# 구도 기록, 타임랩스 미리 보기, 원격 확인용. 저장 위치: nx500ex/snap/LV_날짜_시각.jpg (DCIM 이 아니라 카메라 재생 화면에는 안 보인다. 웹 원격이나 FTP 로 꺼낸다).
# 화면 보조 (제브라 등) 와 순정 아이콘은 안 찍힌다 (라이브 뷰 버퍼만 읽는다). 재생 화면에서는 마지막 라이브 뷰가 찍힌다.
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
mkdir -p "$D/snap"
F="$D/snap/LV_$(date '+%Y%m%d_%H%M%S').jpg"
if "$D/bin/nxweb" -S "$F" 2> /dev/null; then
  sync; jlog "lvsnap $F"
  [ "$1" = quiet ] || popup "라이브 뷰 스냅 저장<br>${F##*/}" 2
else
  rm -f "$F"; jlog "lvsnap failed"
  [ "$1" = quiet ] || popup "라이브 뷰를 못 읽음" 3
fi
