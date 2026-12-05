#!/bin/sh
# 효과 바로 가기: 카메라 앱의 설정 값 (capdtm) 으로 스마트 필터와 색공간을 바꾼다. JPEG 에만 듣는다 (RAW 는 그대로).
#   fx.sh vig | water | off    스마트 필터: 비네팅, 수채화, 끔. 순정 메뉴의 스마트 필터와 같은 것이고 여기서는 바로 가기
#   fx.sh galaxy | srgb        색공간: 갤럭시 (순정 메뉴에 없는 값. EXIF 색공간이 미지정이 되고 어두운 쪽이 조금 뜬다), sRGB
#   fx.sh show                 지금 값
# 근거: docs/research/2026-12-03-ipc-loader-field-test.md 5장. 실기로 듣는 것만 넣었다 (네거티브, 로모, 미스트는 값은 받지만 사진이 그대로).
# 값은 카메라 앱이 들고 있어서 순정 메뉴에서 바꾸거나 모드를 바꾸면 그쪽 값으로 돌아갈 수 있다. 녹화 중에는 바꾸지 않는다.
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
job_running && { popup "촬영 작업 중" 2; exit 0; }
[ "$(cat /sys/kernel/debug/pmu/hevc/state 2>/dev/null)" = ON ] && { popup "녹화 중에는 못 바꿈" 2; exit 0; }
val() { st cap capdtm getusr "$1" 2>/dev/null | tr -d '\000\r' | sed -n 's/.*(\(0x[0-9a-fA-F]*\)).*/\1/p' | tail -1; }
# 넣고 되읽어 확인한다
setv() {
  st cap capdtm setusr "$1" "$2" > /dev/null 2>&1; sleep 0.3
  [ "$(val "$1")" = "$2" ]
}
apply() {   # 이름 값 표시
  if setv "$1" "$2"; then jlog "fx $1 $2"; popup "$3" 2; else jlog "fx $1 $2 rejected ($(val "$1"))"; popup "안 들어감 (이 모드에서 못 씀)" 2; exit 1; fi
}
case "$1" in
  vig)    apply SMARTFILTERTYPE 0x3e0001 "스마트 필터: 비네팅" ;;
  water)  apply SMARTFILTERTYPE 0x3e0006 "스마트 필터: 수채화" ;;
  off)    apply SMARTFILTERTYPE 0x3e0000 "스마트 필터 끔" ;;
  galaxy) apply COLORSPACE 0x320002 "색공간: 갤럭시" ;;
  srgb)   apply COLORSPACE 0x320000 "색공간: sRGB" ;;
  show)
    case "$(val SMARTFILTERTYPE)" in 0x3e0000) F="끔" ;; 0x3e0001) F="비네팅" ;; 0x3e0006) F="수채화" ;; *) F="다른 것 ($(val SMARTFILTERTYPE))" ;; esac
    case "$(val COLORSPACE)" in 0x320000) C="sRGB" ;; 0x320001) C="AdobeRGB" ;; 0x320002) C="갤럭시" ;; *) C="?" ;; esac
    popup "스마트 필터: $F<br>색공간: $C" 3
    ;;
  *) popup "fx.sh vig | water | off | galaxy | srgb | show" 3 ;;
esac
