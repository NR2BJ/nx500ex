#!/bin/sh
# 기반 톤과 색, 선명화: 카메라의 색 처리 로더 (IPC 디버그 로더) 로 JPEG 의 톤 커브와 색 행렬을 바꾸고, 선명화 조정 표를 바꾼다.
# LUT 보다 앞 단계라 LUT, 필름 레시피와 겹쳐 쓸 수 있다.
#   base.sh tone <id>    base/tone/<id>.txt (22점 톤 커브) 를 켠다         base.sh tone off    톤만 끈다
#   base.sh color <id>   base/color/<id>.txt (채도, 흑백 필터 등) 를 켠다   base.sh color off   색만 끈다
#   base.sh sharp <id>   base/sharps.txt 의 선명화 프로필을 켠다            base.sh sharp off   선명화만 순정으로
#   base.sh off          전부 끄고 순정으로                                 base.sh show        지금 켜 둔 것 보기
#   끝에 quiet 를 붙이면 팝업을 띄우지 않는다 (다른 스크립트가 부를 때. 팝업이 떠 있는 동안에는 셔터 키 주입이 안 먹는다, 2026-12-03 실기)
#   base.sh reapply      전원을 켤 때 (scripts/auto/base_reapply.sh): 로더는 RAM 상태라 전원을 끄면 풀리므로 다시 건다
# 동작: 로더의 폴더를 base/cur 로, 방식을 load 로 둔다. 카메라는 찍을 때마다 그 폴더의 gamma.txt 와 color.txt 를 읽는다 (없는 쪽은 순정 값).
#   톤: 고른 파일을 base/cur/gamma.txt 로 복사.
#   색: color.txt 는 색 행렬 전부 (CC, R2Y, SE) 를 적어야 하는데 CC 는 카메라가 화이트 밸런스와 픽처 위저드에 따라 그때그때 정한다.
#       그래서 bin/nxcc 가 뒤에서 돌며 라이브 뷰 쪽 레지스터의 CC 를 읽어 base/cur/color.txt 에 적고, 프로필의 R2Y 와 SE 를 붙인다 (tools/ipc/nxcc.c).
#   선명화: bin/nxee 가 이미지 처리 펌웨어의 RAM 에 있는 정지 사진용 선명화 표 (ISO 줄 11개) 에 비율을 곱한다 (세기, 넘침 한계, 노이즈 문턱).
#       로더와 무관하고 ISO 별 차이는 순정대로 남는다. 원래 표는 처음 쓸 때 conf/ee_orig.bin 에 남긴다 (tools/ipc/nxee.c).
# 적용 범위: JPEG 만. RAW, 라이브 뷰, 영상은 바뀌지 않는다 (화면에는 순정으로 보이고 찍힌 사진에만 반영).
# 근거: docs/research/2026-12-03-ipc-loader-field-test.md, 2026-12-05-sharpening-table.md. 프로필 파일은 tools/ipc/make_base.py 가 만든다.
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
CUR="$D/base/cur"
REL="${D#/mnt/mmc/}/base/cur"       # 로더는 mnt/mmc/<폴더> 로 연다 (앱의 작업 폴더가 / 라서 풀린다). 램 디스크 (/tmp) 는 못 읽는다
AUTO="$D/scripts/auto/base_reapply.sh"
CCPID=/tmp/nx500ex-basecc.pid
EEORIG="$D/conf/ee_orig.bin"
dbg() { "$D/bin/busybox" timeout -t 6 st cap iq ipc proc debug "$@" > /dev/null 2>&1; }
tone_now() { cat "$D/conf/base_tone" 2>/dev/null | tr -d '\r\n '; }
color_now() { cat "$D/conf/base_color" 2>/dev/null | tr -d '\r\n '; }
sharp_now() { cat "$D/conf/base_sharp" 2>/dev/null | tr -d '\r\n '; }
case "$2$3" in *quiet) QUIET=1 ;; esac
say() { [ -n "$QUIET" ] || popup "$@"; }
name_of() { _n=$(grep "^$2|" "$D/base/$1.txt" 2>/dev/null | head -1 | cut -d'|' -f2); echo "${_n:-$2}"; }
cc_stop() { [ -f $CCPID ] && kill $(cat $CCPID) 2>/dev/null; rm -f $CCPID; }
summary() {
  _t=$(tone_now); _c=$(color_now); _e=$(sharp_now)
  _s=""
  [ -n "$_t" ] && _s="톤: $(name_of tones "$_t")"
  [ -n "$_c" ] && _s="${_s:+$_s<br>}색: $(name_of colors "$_c")"
  [ -n "$_e" ] && _s="${_s:+$_s<br>}선명화: $(name_of sharps "$_e")"
  echo "${_s:-톤, 색, 선명화: 순정}"
}

# conf 에 적힌 대로 base/cur 를 다시 꾸미고 로더를 걸거나 푼다. 0 = 걸었음, 1 = 풀었음 (켠 것이 없음), 2 = 실패, 3 = 걸었지만 색은 못 걸었음
apply() {
  _t=$(tone_now); _c=$(color_now); _ccfail=0
  cc_stop
  mkdir -p "$CUR"; rm -f "$CUR/gamma.txt" "$CUR/color.txt"
  [ -n "$_t" ] && [ -f "$D/base/tone/$_t.txt" ] && cp "$D/base/tone/$_t.txt" "$CUR/gamma.txt"
  if [ -n "$_c" ] && [ -f "$D/base/color/$_c.txt" ]; then
    # 먼저 한 번 써서 파일이 있는 것을 확인한 뒤 로더를 건다 (CC 를 못 읽으면 색은 걸지 않는다)
    if "$D/bin/nxcc" once "$D/base/color/$_c.txt" "$CUR/color.txt" > /dev/null 2>&1 && [ -s "$CUR/color.txt" ]; then
      "$D/bin/nxcc" "$D/base/color/$_c.txt" "$CUR/color.txt" < /dev/null > /dev/null 2>&1 &
      echo $! > $CCPID
    else
      rm -f "$CUR/color.txt"; jlog "base: nxcc failed, color skipped"; _ccfail=1
    fi
  fi
  if [ -f "$CUR/gamma.txt" ] || [ -f "$CUR/color.txt" ]; then
    sync
    dbg path param "$REL" && dbg mode load || { cc_stop; jlog "base: loader command failed"; return 2; }
    [ $_ccfail = 1 ] && return 3
    return 0
  fi
  dbg mode off
  [ $_ccfail = 1 ] && return 2
  return 1
}
# conf 에 적힌 선명화 프로필을 표에 쓰거나 순정 표로 되돌린다. 0 = 걸었음, 1 = 순정, 2 = 실패
sharp_apply() {
  _e=$(sharp_now)
  if [ -n "$_e" ]; then
    _p=$(grep "^$_e|" "$D/base/sharps.txt" 2>/dev/null | head -1 | cut -d'|' -f3)
    [ -n "$_p" ] || { jlog "base: sharp profile not found ($_e)"; return 2; }
    "$D/bin/nxee" set $_p "$EEORIG" > /dev/null 2>&1 || { jlog "base: nxee set failed ($_e: $_p)"; return 2; }
    return 0
  fi
  [ -f "$EEORIG" ] || return 1
  "$D/bin/nxee" off "$EEORIG" > /dev/null 2>&1 || { jlog "base: nxee off failed"; return 2; }
  return 1
}
# 켜 둔 것이 하나라도 있으면 전원을 켤 때 다시 걸리게 한다 (로더와 표 모두 RAM 상태라 전원을 끄면 풀린다)
auto_sync() {
  if [ -f "$CUR/gamma.txt" ] || [ -f "$CUR/color.txt" ] || [ -n "$(sharp_now)" ]; then
    printf '#!/bin/sh\n# 전원을 켤 때 기반 톤, 색, 선명화를 다시 건다 (base.sh 가 만들고 지운다)\nsh "${NX500EX:-/mnt/mmc/nx500ex}/scripts/base.sh" reapply\n' > "$AUTO"
  else
    rm -f "$AUTO"
  fi
  sync
}
# 고르기: pick tone|color <id>
pick() {
  _k=$1; _id=$2
  [ "$_k" = tone ] && { _dir=tone; _lst=tones; _lab=톤; } || { _dir=color; _lst=colors; _lab=색; }
  if [ "$_id" = off ] || [ -z "$_id" ] || [ "$_id" = quiet ]; then
    conf_set base_$_k ""; apply; auto_sync; jlog "base $_k off"; say "$_lab 끔<br>$(summary)" 2
    return 0
  fi
  [ -f "$D/base/$_dir/$_id.txt" ] || { say "$_lab 파일 없음: $_id" 2; return 1; }
  _old=$(cat "$D/conf/base_$_k" 2>/dev/null)
  conf_set base_$_k "$_id"
  apply; case $? in
    0) auto_sync; jlog "base $_k $_id"; say "$(summary)<br>JPEG 에만 반영" 2 ;;
    *) conf_set base_$_k "$_old"; apply; auto_sync; say "$_lab 적용 실패" 2; return 1 ;;
  esac
}
# 선명화 고르기: pick_sharp <id>|off
pick_sharp() {
  _id=$1
  if [ "$_id" = off ] || [ -z "$_id" ] || [ "$_id" = quiet ]; then
    conf_set base_sharp ""; sharp_apply; _rc=$?; auto_sync; jlog "base sharp off"
    [ $_rc = 2 ] && { say "선명화 되돌리기 실패" 2; return 1; }
    say "선명화 순정<br>$(summary)" 2
    return 0
  fi
  grep -q "^$_id|" "$D/base/sharps.txt" 2>/dev/null || { say "선명화 프로필 없음: $_id" 2; return 1; }
  _old=$(cat "$D/conf/base_sharp" 2>/dev/null)
  conf_set base_sharp "$_id"
  sharp_apply; case $? in
    0) auto_sync; jlog "base sharp $_id"; say "$(summary)<br>JPEG 에만 반영" 2 ;;
    *) conf_set base_sharp "$_old"; sharp_apply; auto_sync; say "선명화 적용 실패" 2; return 1 ;;
  esac
}

case "$1" in
  tone|color) pick "$1" "$2" || exit 1 ;;
  sharp) pick_sharp "$2" || exit 1 ;;
  off)
    conf_set base_tone ""; conf_set base_color ""; conf_set base_sharp ""; apply; sharp_apply; auto_sync; jlog "base off"; say "톤, 색, 선명화 끔 (순정)" 2
    ;;
  reapply)
    apply; _ra=$?; sharp_apply; _rs=$?
    jlog "base reapply tone=$(tone_now) color=$(color_now) sharp=$(sharp_now) rc=$_ra,$_rs"
    ;;
  show|"")
    say "$(summary)" 3
    ;;
esac
exit 0
