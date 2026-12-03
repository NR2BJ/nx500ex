#!/bin/sh
# 기반 톤과 색: 카메라의 색 처리 로더 (IPC 디버그 로더) 로 JPEG 의 톤 커브와 색 행렬을 바꾼다. LUT 보다 앞 단계라 LUT, 필름 레시피와 겹쳐 쓸 수 있다.
#   base.sh tone <id>    base/tone/<id>.txt (22점 톤 커브) 를 켠다         base.sh tone off    톤만 끈다
#   base.sh color <id>   base/color/<id>.txt (채도, 흑백 필터 등) 를 켠다   base.sh color off   색만 끈다
#   base.sh off          전부 끄고 순정으로                                 base.sh show        지금 켜 둔 것 보기
#   끝에 quiet 를 붙이면 팝업을 띄우지 않는다 (다른 스크립트가 부를 때. 팝업이 떠 있는 동안에는 셔터 키 주입이 안 먹는다, 2026-12-03 실기)
#   base.sh reapply      전원을 켤 때 (scripts/auto/base_reapply.sh): 로더는 RAM 상태라 전원을 끄면 풀리므로 다시 건다
# 동작: 로더의 폴더를 base/cur 로, 방식을 load 로 둔다. 카메라는 찍을 때마다 그 폴더의 gamma.txt 와 color.txt 를 읽는다 (없는 쪽은 순정 값).
#   톤: 고른 파일을 base/cur/gamma.txt 로 복사.
#   색: color.txt 는 색 행렬 전부 (CC, R2Y, SE) 를 적어야 하는데 CC 는 카메라가 화이트 밸런스와 픽처 위저드에 따라 그때그때 정한다.
#       그래서 bin/nxcc 가 뒤에서 돌며 라이브 뷰 쪽 레지스터의 CC 를 읽어 base/cur/color.txt 에 적고, 프로필의 R2Y 와 SE 를 붙인다 (tools/ipc/nxcc.c).
# 적용 범위: JPEG 만. RAW, 라이브 뷰, 영상은 바뀌지 않는다 (화면에는 순정으로 보이고 찍힌 사진에만 반영).
# 근거: docs/research/2026-12-03-ipc-loader-field-test.md. 프로필 파일은 tools/ipc/make_base.py 가 만든다.
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
CUR="$D/base/cur"
REL="${D#/mnt/mmc/}/base/cur"       # 로더는 mnt/mmc/<폴더> 로 연다 (앱의 작업 폴더가 / 라서 풀린다). 램 디스크 (/tmp) 는 못 읽는다
AUTO="$D/scripts/auto/base_reapply.sh"
CCPID=/tmp/nx500ex-basecc.pid
dbg() { "$D/bin/busybox" timeout -t 6 st cap iq ipc proc debug "$@" > /dev/null 2>&1; }
tone_now() { cat "$D/conf/base_tone" 2>/dev/null | tr -d '\r\n '; }
color_now() { cat "$D/conf/base_color" 2>/dev/null | tr -d '\r\n '; }
case "$2$3" in *quiet) QUIET=1 ;; esac
say() { [ -n "$QUIET" ] || popup "$@"; }
name_of() { _n=$(grep "^$2|" "$D/base/$1.txt" 2>/dev/null | head -1 | cut -d'|' -f2); echo "${_n:-$2}"; }
cc_stop() { [ -f $CCPID ] && kill $(cat $CCPID) 2>/dev/null; rm -f $CCPID; }
summary() {
  _t=$(tone_now); _c=$(color_now)
  _s=""
  [ -n "$_t" ] && _s="톤: $(name_of tones "$_t")"
  [ -n "$_c" ] && _s="${_s:+$_s<br>}색: $(name_of colors "$_c")"
  echo "${_s:-톤과 색: 순정}"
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
    printf '#!/bin/sh\n# 전원을 켤 때 기반 톤과 색을 다시 건다 (base.sh 가 만들고 지운다)\nsh "${NX500EX:-/mnt/mmc/nx500ex}/scripts/base.sh" reapply\n' > "$AUTO"; sync
    [ $_ccfail = 1 ] && return 3
    return 0
  fi
  dbg mode off
  rm -f "$AUTO"; sync
  [ $_ccfail = 1 ] && return 2
  return 1
}
# 고르기: pick tone|color <id>
pick() {
  _k=$1; _id=$2
  [ "$_k" = tone ] && { _dir=tone; _lst=tones; _lab=톤; } || { _dir=color; _lst=colors; _lab=색; }
  if [ "$_id" = off ] || [ -z "$_id" ] || [ "$_id" = quiet ]; then
    conf_set base_$_k ""; apply; jlog "base $_k off"; say "$_lab 끔<br>$(summary)" 2
    return 0
  fi
  [ -f "$D/base/$_dir/$_id.txt" ] || { say "$_lab 파일 없음: $_id" 2; return 1; }
  _old=$(cat "$D/conf/base_$_k" 2>/dev/null)
  conf_set base_$_k "$_id"
  apply; case $? in
    0) jlog "base $_k $_id"; say "$(summary)<br>JPEG 에만 반영" 2 ;;
    *) conf_set base_$_k "$_old"; apply; say "$_lab 적용 실패" 2; return 1 ;;
  esac
}

case "$1" in
  tone|color) pick "$1" "$2" || exit 1 ;;
  off)
    conf_set base_tone ""; conf_set base_color ""; apply; jlog "base off"; say "톤과 색 끔 (순정)" 2
    ;;
  reapply)
    apply; case $? in 0) jlog "base reapply tone=$(tone_now) color=$(color_now)" ;; 2|3) jlog "base reapply failed or partial" ;; esac
    ;;
  show|"")
    say "$(summary)" 3
    ;;
esac
exit 0
