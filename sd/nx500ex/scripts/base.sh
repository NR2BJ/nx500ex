#!/bin/sh
# 기반 톤과 색: 카메라의 색 처리 로더 (IPC 디버그 로더) 로 JPEG 의 톤 커브를 바꾼다. LUT 보다 앞 단계라 LUT, 필름 레시피와 겹쳐 쓸 수 있다.
#   base.sh tone <id>   base/tone/<id>.txt (22점 톤 커브) 를 켠다        base.sh tone off   톤만 끈다
#   base.sh off         전부 끄고 순정으로                                base.sh show       지금 켜 둔 것 보기
#   끝에 quiet 를 붙이면 팝업을 띄우지 않는다 (다른 스크립트가 부를 때. 팝업이 떠 있는 동안에는 셔터 키 주입이 안 먹는다, 2026-12-03 실기)
#   base.sh reapply     전원을 켤 때 (scripts/auto/base_reapply.sh): 로더는 RAM 상태라 전원을 끄면 풀리므로 다시 건다
# 동작: 고른 파일을 base/cur/gamma.txt 로 복사하고 로더의 폴더를 base/cur 로, 방식을 load 로 둔다.
#   카메라는 찍을 때마다 그 폴더의 파일을 읽는다. 파일이 없는 항목은 순정 값으로 찍힌다.
# 적용 범위: JPEG 만. RAW, 라이브 뷰, 영상은 바뀌지 않는다 (화면에는 순정으로 보이고 찍힌 사진에만 반영).
# 근거: docs/research/2026-12-03-ipc-loader-field-test.md. 프로필 파일은 tools/ipc/make_base.py 가 만든다.
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
CUR="$D/base/cur"
REL="${D#/mnt/mmc/}/base/cur"       # 로더는 mnt/mmc/<폴더> 로 연다 (앱의 작업 폴더가 / 라서 풀린다)
AUTO="$D/scripts/auto/base_reapply.sh"
dbg() { "$D/bin/busybox" timeout -t 6 st cap iq ipc proc debug "$@" > /dev/null 2>&1; }
tone_now() { cat "$D/conf/base_tone" 2>/dev/null | tr -d '\r\n '; }
case "$2$3" in *quiet) QUIET=1 ;; esac
say() { [ -n "$QUIET" ] || popup "$@"; }
name_of() { _n=$(grep "^$1|" "$D/base/tones.txt" 2>/dev/null | head -1 | cut -d'|' -f2); echo "${_n:-$1}"; }

# conf 에 적힌 대로 base/cur 를 다시 꾸미고 로더를 걸거나 푼다. 0 = 걸었음, 1 = 풀었음, 2 = 명령 실패
apply() {
  _t=$(tone_now)
  mkdir -p "$CUR"; rm -f "$CUR/gamma.txt"
  [ -n "$_t" ] && [ -f "$D/base/tone/$_t.txt" ] && cp "$D/base/tone/$_t.txt" "$CUR/gamma.txt"
  if [ -f "$CUR/gamma.txt" ]; then
    sync
    dbg path param "$REL" && dbg mode load || { jlog "base: loader command failed"; return 2; }
    printf '#!/bin/sh\n# 전원을 켤 때 기반 톤을 다시 건다 (base.sh 가 만들고 지운다)\nsh "${NX500EX:-/mnt/mmc/nx500ex}/scripts/base.sh" reapply\n' > "$AUTO"; sync
    return 0
  fi
  dbg mode off
  rm -f "$AUTO"; sync
  return 1
}

case "$1" in
  tone)
    if [ "$2" = off ] || [ -z "$2" ] || [ "$2" = quiet ]; then
      conf_set base_tone ""; apply; jlog "base tone off"; say "톤 끔 (순정)" 2
    else
      [ -f "$D/base/tone/$2.txt" ] || { say "톤 파일 없음: $2" 2; exit 1; }
      conf_set base_tone "$2"
      apply; case $? in
        0) jlog "base tone $2"; say "톤: $(name_of "$2")<br>JPEG 에만 반영" 2 ;;
        *) say "톤 적용 실패" 2; exit 1 ;;
      esac
    fi
    ;;
  off)
    conf_set base_tone ""; apply; jlog "base off"; say "톤과 색 끔 (순정)" 2
    ;;
  reapply)
    apply; case $? in 0) jlog "base reapply tone=$(tone_now)" ;; 2) jlog "base reapply failed" ;; esac
    ;;
  show|"")
    _t=$(tone_now)
    if [ -n "$_t" ]; then say "톤: $(name_of "$_t")" 3; else say "톤과 색: 순정" 2; fi
    ;;
esac
exit 0
