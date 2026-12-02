#!/bin/sh
# 메뉴 화면 보조의 "모두 끄기": 켜 둔 보조 표시를 다 끄고 체크박스 표식도 지운다
exec sh "${NX500EX:-/mnt/mmc/nx500ex}/scripts/osd.sh" off all
