#!/bin/sh
# 벌브 ND 계산: 지금 셔터 속도 (필터 없이 맞춘 노출) 에 ND 필터 스톱 수를 곱해 벌브 노출 (conf/bulb_sec) 에 넣는다.
#   nd.sh <스톱>   예: nd.sh 10 (ND1000), 1/30 초면 2^10 / 32 = 32초
# 셔터 값은 1스톱 = 16, 1초 = 0, 값이 클수록 빠름 (common.sh). 노출 시간 = 2^(-값/16) 초, ND 를 끼우면 2^(스톱 - 값/16) 초.
# 카메라의 1/30 은 실제 1/32 (2의 거듭제곱) 라 표시도 그렇게 나온다. 결과는 1~3600 초로 자른다 (벌브 메뉴의 범위).
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
N=$1
case "$N" in ''|*[!0-9]*) exit 0 ;; esac
IDX=$(shutter_idx)
case "$IDX" in ''|*[!0-9-]*) popup "셔터 값을 읽지 못함" 3; exit 0 ;; esac
[ "$IDX" -le -96 ] && { popup "셔터가 BULB 입니다<br>필터 없이 맞는 셔터로 둔 뒤 누르세요" 4; exit 0; }
# 2^(e/16) 를 밀리초로. 소수 부분은 표 (1000 x 2^(k/16)), 정수 부분은 2배씩
pow_ms() {
  _e=$1; _w=0
  while [ $_e -lt 0 ]; do _e=$((_e + 16)); _w=$((_w - 1)); done
  while [ $_e -ge 16 ]; do _e=$((_e - 16)); _w=$((_w + 1)); done
  set -- 1000 1044 1091 1139 1189 1242 1297 1354 1414 1477 1542 1610 1682 1756 1834 1915
  shift $_e; _m=$1
  while [ $_w -gt 0 ]; do _m=$((_m * 2)); _w=$((_w - 1)); [ $_m -gt 100000000 ] && break; done
  while [ $_w -lt 0 ]; do _m=$((_m / 2)); _w=$((_w + 1)); done
  echo $_m
}
# 지수 (1/16 스톱 단위, 2^(e/16) 초) 를 읽기 좋게: 1초 이상은 초, 그보다 짧으면 1/N
label() { if [ $1 -ge 0 ]; then echo "$(( ($(pow_ms $1) + 500) / 1000 ))초"; else echo "1/$(( ($(pow_ms $((-$1))) + 500) / 1000 ))"; fi; }
EB=$((-IDX)); ET=$((16 * N - IDX))
B=$(pow_ms $EB)
T=$(pow_ms $ET)
S=$(( (T + 500) / 1000 ))
if [ $T -lt 1000 ]; then
  popup "ND ${N}스톱: $(label $EB) → $(label $ET)<br>1초보다 짧아 벌브가 필요 없음" 4; exit 0
fi
NOTE=""
[ $S -gt 3600 ] && { S=3600; NOTE="<br>(1시간으로 자름)"; }
[ $S -le 30 ] && NOTE="<br>(30초 이하: 셔터 다이얼로도 됨)"
conf_set bulb_sec $S
jlog "nd $N stops: idx=$IDX base=${B}ms -> ${T}ms, bulb_sec=$S"
popup "ND ${N}스톱: $(label $EB) → ${S}초<br>벌브 노출에 넣음$NOTE" 4
