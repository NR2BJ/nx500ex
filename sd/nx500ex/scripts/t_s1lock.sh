#!/bin/sh
# 반셔터 고정 (키 설정의 동작): 누르면 반셔터를 누른 채로 두고 (AF-S 의 초점, P/A/S 의 노출이 고정됨), 다시 누르면 놓는다.
# 고정한 채 셔터를 끝까지 누르면 초점을 다시 잡지 않고 찍힌다 (st key 로는 확인: 고정 중 셔터 두 번에 두 장, 2026-12-02 실기).
# 손으로 누른 셔터 버튼을 뗄 때 고정이 같이 풀리는지는 미확인이다 (풀린다면 이 키를 한 번 더 눌러 표식을 지우고 다시 건다).
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
F=/tmp/nx500ex-s1lock
job_running && { popup "촬영 작업 중" 2; exit 0; }
if [ -f $F ]; then
  keys_release; rm -f $F; popup "반셔터 고정 풀림" 1
else
  s1_hold; : > $F; popup "반셔터 고정 (다시 누르면 풀림)" 1
fi
