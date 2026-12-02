#!/bin/sh
# 반셔터 고정 (키 설정의 동작): 누르면 반셔터를 누른 채로 두고 (AF-S 의 초점, P/A/S 의 노출이 고정됨), 다시 누르면 놓는다.
# 초점을 못 잡아도 누른 상태는 유지된다 (반셔터를 계속 누르고 있는 것과 같다).
# 손으로 반셔터나 셔터를 누르면 카메라가 고정을 푼다 (2026-12-02 사용자 실기). 그래서 고정하는 동안 그 두 키 (입력 코드 125, 126) 를
# 지켜보다가 눌리면 표식을 지운다 (bin/nxwake, NXWAKE_ONLY). 안 그러면 풀린 줄 모르고 다음에 눌렀을 때 "풀림" 이라고 떴다.
# 한 시간이 지나면 스스로 놓는다.
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
F=/tmp/nx500ex-s1lock
WP=/tmp/nx500ex-s1lock.pid
job_running && { popup "촬영 작업 중" 2; exit 0; }
if [ -f $F ]; then
  rm -f $F
  [ -f $WP ] && kill $(cat $WP) 2>/dev/null
  rm -f $WP
  keys_release; popup "반셔터 고정 풀림" 1
else
  # 먼저 놓고 누른다: 손 반셔터로 고정이 풀린 뒤에도 st key 쪽은 s1 을 누른 것으로 남아 있어서, 그대로 다시 누르면 아무 일도 안 일어났다
  # (2026-12-02 사용자 실기: 고정 -> 손 반셔터로 풀림 -> 고정 (안 됨) -> 풀림 -> 고정 (됨))
  keys_release; sleep 0.2
  s1_hold; : > $F
  (
    trap 'kill $W 2>/dev/null; exit 0' TERM
    NXWAKE_ONLY=125,126 "$D/bin/nxwake" 300 3600 &
    W=$!
    wait $W; R=$?
    [ -f $F ] || exit 0
    rm -f $F $WP
    [ $R -eq 0 ] || keys_release      # 시간이 다 됨: 우리가 놓는다. 손으로 눌러 풀린 경우 (0) 는 건드리지 않는다 (누르고 있는 셔터를 방해하지 않게)
  ) < /dev/null > /dev/null 2>&1 &
  echo $! > $WP
  popup "반셔터 고정 (다시 누르면 풀림)" 1
fi
