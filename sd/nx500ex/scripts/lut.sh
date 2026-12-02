#!/bin/sh
# 3D LUT: 카메라 이미지 처리 메모리의 3D LUT 표 42개를 전부 우리 표로 바꾼다.
#   lut.sh <id> [quiet]  lut/<id>_a.bin (구간 A, 0x810c3500 부터 표 20개) 와 lut/<id>_b.bin (구간 B, 0x81123d00 부터 22개) 를 쓰고
#                        반셔터 키를 넣어 다시 적재시킨다. quiet 는 film.sh 가 부를 때 (팝업과 메뉴 대기 없음, conf/lut_by_film 표식 유지)
#   lut.sh again       마지막 LUT 를 지금 강도로 다시 쓴다 (메뉴에서 강도를 바꾼 뒤)
#   lut.sh off [quiet]   처음에 남긴 원래 표 (conf/lut_orig_a.bin, lut_orig_b.bin) 를 되쓴다
#   lut.sh reapply   전원을 켤 때 (scripts/auto/lut_reapply.sh): 원래 표를 새로 남기고 마지막 LUT 를 다시 쓴다
# 강도 (conf/lut_pct, 0~100, 기본 100): 100 보다 작으면 원래 표와 LUT 표를 그 비율로 섞어 쓴다 (bin/nxlutmix, tools/lut/nxlutmix.c.
#   표마다 항목마다 원래 값 + (LUT 값 - 원래 값) x 강도). 0 은 원래 표와 같다. 필름 레시피가 켜는 LUT 에도 같은 강도가 들어간다.
# 근거: docs/research/2026-10-25-lut-dump-analysis.md. 표는 RAM 에만 있어 전원을 끄면 순정으로 돌아온다.
# 적재는 반셔터(AF 시작) 때 일어나고 키 주입으로도 된다. MF 에서는 재생에 갔다 오면 된다 (common.sh lut_reload). 라이브 뷰는 표준에서 표 17 을 쓰지만
# 정지 사진은 밝기, 색온도에 따라 다른 표를 골라서 (표 17 만 바꾸면 사진이 안 바뀐 경우 있음) 42개 전부를 바꾼다.
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
ADDR_A=0x810c3500; SIZE_A=0x603c4    # 394180
ADDR_B=0x81123d00; SIZE_B=0x69dc4    # 433604
ORIG_A="$D/conf/lut_orig_a.bin"
ORIG_B="$D/conf/lut_orig_b.bin"
AUTO="$D/scripts/auto/lut_reapply.sh"
LOCK=/tmp/nx500ex-lut.pid
QUIET=$2
BYFILM="$D/conf/lut_by_film"   # 필름 레시피가 켠 LUT 라는 표식 (film.sh 가 만들고 지운다. 메뉴에서 직접 고르면 지운다)
say() { [ -n "$QUIET" ] || popup "$@"; }

[ -f $LOCK ] && [ -d /proc/$(cat $LOCK) ] && exit 0
echo $$ > $LOCK
trap 'rm -f $LOCK' EXIT
job_running && { say "촬영 작업 중" 2; exit 0; }

size_ok() { [ -s "$1" ] && [ "$(wc -c < "$1" | tr -d " ")" = "$2" ]; }
# 원래 표를 처음 한 번 남긴다
orig_save() {
  size_ok "$ORIG_A" $((SIZE_A)) && size_ok "$ORIG_B" $((SIZE_B)) && return 0
  mkdir -p "$D/conf"
  nxmem r $ADDR_A $SIZE_A "$ORIG_A" > /dev/null 2>&1
  nxmem r $ADDR_B $SIZE_B "$ORIG_B" > /dev/null 2>&1
  size_ok "$ORIG_A" $((SIZE_A)) && size_ok "$ORIG_B" $((SIZE_B)) || { rm -f "$ORIG_A" "$ORIG_B"; jlog "lut orig read failed"; return 1; }
  sync; jlog "lut orig saved"
}
# 두 구간을 쓰고 반셔터를 넣어 다시 적재시킨다
bank_write() {
  nxmem w $ADDR_A "$1" > /dev/null 2>&1 || return 1
  nxmem w $ADDR_B "$2" > /dev/null 2>&1 || return 1
  lut_reload
}
# 표 파일 찾기: lut/<id>_a.bin, 또는 사용자 표 lut/user/*/<id>_a.bin (zip 마다 자기 폴더)
find_lut() {
  [ -f "$D/lut/$1_a.bin" ] && { echo "$D/lut"; return 0; }
  for _a in "$D"/lut/user/*/"$1"_a.bin; do
    [ -f "$_a" ] && { echo "${_a%/*}"; return 0; }
  done
  return 1
}
# 강도가 100 보다 작으면 원래 표와 섞은 파일을 /tmp 에 만들어 그쪽을 쓴다. FA, FB 를 바꿔 놓는다 (실패하면 그대로 = 100%)
PCT=$(conf_get lut_pct 100 0 100)
mix_files() {
  [ "$PCT" -lt 100 ] || return 0
  [ -x "$D/bin/nxlutmix" ] || { jlog "lut: nxlutmix missing, using 100%"; PCT=100; return 0; }
  if "$D/bin/nxlutmix" "$ORIG_A" "$FA" /tmp/nx500ex-lut_a.bin "$PCT" 2>/dev/null && "$D/bin/nxlutmix" "$ORIG_B" "$FB" /tmp/nx500ex-lut_b.bin "$PCT" 2>/dev/null; then
    FA=/tmp/nx500ex-lut_a.bin; FB=/tmp/nx500ex-lut_b.bin
  else
    jlog "lut: mix failed, using 100%"; PCT=100
  fi
}
name_of() {
  _n=$(grep "^$1|" "$D/lut/luts.txt" 2>/dev/null | head -1 | cut -d'|' -f2)
  [ -n "$_n" ] || { _d=$(find_lut "$1") && _n=$(head -n 1 "$_d/$1.txt" 2>/dev/null | tr -d '\r|'); }
  echo "${_n:-$1}"
}

case "$1" in
  off)
    size_ok "$ORIG_A" $((SIZE_A)) || { say "LUT 를 쓰고 있지 않음" 2; exit 0; }
    bank_write "$ORIG_A" "$ORIG_B" && jlog "lut off" || jlog "lut off write failed"
    rm -f "$AUTO"; conf_set lut_last ""
    [ -n "$QUIET" ] || rm -f "$BYFILM"
    say "LUT 끔" 2
    ;;
  reapply)
    ID=$(cat "$D/conf/lut_last" 2>/dev/null)
    LD=$(find_lut "$ID") || { rm -f "$AUTO"; exit 0; }
    rm -f "$ORIG_A" "$ORIG_B"; orig_save || exit 0
    FA="$LD/${ID}_a.bin"; FB="$LD/${ID}_b.bin"; mix_files
    bank_write "$FA" "$FB" && jlog "lut reapply $ID ${PCT}%" || jlog "lut reapply $ID failed"
    rm -f /tmp/nx500ex-lut_a.bin /tmp/nx500ex-lut_b.bin
    ;;
  again)
    ID=$(cat "$D/conf/lut_last" 2>/dev/null)
    [ -n "$ID" ] || { say "켜 둔 LUT 가 없음" 2; exit 0; }
    rm -f $LOCK; trap - EXIT
    exec sh "$D/scripts/lut.sh" "$ID" again
    ;;
  ""|help)
    say "사용자 LUT: PC 에서 변환한 파일을<br>SD 의 nx500ex/lut/user 에 넣고<br>전원을 다시 켜세요" 4
    ;;
  *)
    LD=$(find_lut "$1") || { say "LUT 파일 없음: $1" 2; exit 1; }
    FA="$LD/$1_a.bin"; FB="$LD/$1_b.bin"
    size_ok "$FA" $((SIZE_A)) && size_ok "$FB" $((SIZE_B)) || { say "LUT 파일 없음: $1" 2; exit 1; }
    orig_save || { say "원래 표를 못 읽음" 2; exit 1; }
    [ "$QUIET" = again ] && QUIET=""       # lut.sh again 이 넘긴 표식: 팝업은 보이고, 필름 레시피 표식은 건드리지 않는다
    [ -n "$QUIET" ] || sleep 0.5   # 메뉴가 닫힐 때까지
    mix_files
    if bank_write "$FA" "$FB"; then
      conf_set lut_last "$1"
      printf '#!/bin/sh\n# 전원을 켤 때 마지막 LUT 를 다시 쓴다 (lut.sh 가 만들고 지운다)\nsh "${NX500EX:-/mnt/mmc/nx500ex}/scripts/lut.sh" reapply\n' > "$AUTO"; sync
      [ -n "$QUIET" ] || [ "$2" = again ] || rm -f "$BYFILM"
      jlog "lut $1 ${PCT}%${QUIET:+ (film)}"
      if [ "$PCT" -lt 100 ]; then say "LUT: $(name_of "$1") ${PCT}%" 2; else say "LUT: $(name_of "$1")" 2; fi
      rm -f /tmp/nx500ex-lut_a.bin /tmp/nx500ex-lut_b.bin
    else
      jlog "lut $1 write failed"
      say "LUT 쓰기 실패" 2
      exit 1
    fi
    ;;
esac
