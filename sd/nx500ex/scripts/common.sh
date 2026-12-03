# nx500ex 공통 함수. 각 스크립트가 . "$NX500EX/scripts/common.sh" 로 불러 쓴다.
D=${NX500EX:-/mnt/mmc/nx500ex}
PATH=$D/bin:$PATH
PRESETS=$D/presets
# 팝업은 줄바꿈 없이 그려지고 창 너비가 글 길이를 따른다. 화면(720)보다 길면 보이지 않으므로 한 줄은 한글 20자 안팎으로 쓰고,
# 더 필요하면 <br> 로 줄을 나눈다. 팝업은 bin/nxpopup (tools/nxmenu): 불투명 바탕, 줄 수만큼 높이.
# (popup_timeout 은 반투명 바탕이 첫 줄만 덮고 카메라 화면이 겹쳐 보였다. 2026-10-19 실기)
# 팝업은 띄워 두고 바로 돌아온다 (기다리면 keyscan 이 그동안 멈춘다)
popup() { "$D/bin/nxpopup" "$1" "${2:-2}" > /dev/null 2>&1 & }
# 확인 창. NX-KS 의 popup_ok 빌드는 첫 버튼(확인)이 255, 두 번째(취소)가 0 을 돌려준다 (상류 소스와 반대, 디스어셈블로 확인)
confirm() { "$D/bin/popup_ok" "$1" "${2:-확인}" "${3:-취소}" > /dev/null 2>&1; [ $? -eq 255 ]; }
# 프로필을 불러온 뒤 현재 다이얼 모드를 다시 적용해 화면에 반영한다 (NX-KS 방식)
reapply_mode() {
  set -- $(st cap capdtm getusr DIALMODE)
  case "$3" in
    DIALMODE_SMARTAUTO) st app mode auto ;;
    DIALMODE_APERTURE) st app mode a ;;
    DIALMODE_SHUTTERSPEED) st app mode s ;;
    DIALMODE_MANUAL) st app mode m ;;
    DIALMODE_SMARTPRO) st app mode smart-pro ;;
    *) st app mode p ;;
  esac > /dev/null 2>&1
}
# WiFi IP (연결 전이면 빈 값)
wifi_ip() { ip addr ls mlan0 2>/dev/null | sed -n 's/.*inet \([0-9.]*\).*/\1/p'; }
# 터치: prefman 0xa690 (NX500). 1 = 켜짐
touch_get() { set -- $(prefman get 0 0x0000a690 b 2>/dev/null); echo "$6"; }
touch_set() { prefman set 0 0x0000a690 b "$1" > /dev/null 2>&1; }

# 진단 기록이 켜져 있으면 각 스크립트의 시작/끝 시각(uptime)을 log/timing.log 에 남긴다
if [ -e "$D/scripts/auto/debug.sh" ]; then
  _T0=$(cut -d' ' -f1 /proc/uptime)
  _NAME=${0##*/}
  trap 'echo "$_NAME start=$_T0 end=$(cut -d" " -f1 /proc/uptime)" >> "$D/log/timing.log"; sync' EXIT
fi

# ---- 촬영 작업 (벌브, 인터벌, HDR, 포커스 스태킹) ----
# 한 번에 하나만 돈다. EV 두 번으로 중단 (EV_EV.sh), 블루투스를 꺼도 중단 (watch.sh).
JOBPID=/tmp/nx500ex-job.pid
job_running() { [ -f $JOBPID ] && [ -d /proc/$(cat $JOBPID) ]; }
job_stop() { job_running && kill $(cat $JOBPID) 2>/dev/null; rm -f $JOBPID; }
jlog() { echo "$(date '+%Y-%m-%d %H:%M:%S') $*" >> "$D/log/jobs.log"; sync; }
# st 명령을 빠르게 보낸다. stapp 은 st 를 새로 띄우지 않고 메시지 큐로 보낸다 (실패하면 stapp 이 st 로 대신 실행)
sta() { "$D/bin/stapp" "$*" > /dev/null 2>&1; }
# 키 입력은 st 로 보낸다 (응답을 기다려 순서와 누락이 확실하다. stapp 은 벌브 해제가 빠지는 일이 있었다)
key() { st key "$@" > /dev/null 2>&1; }
# 반셔터, 셔터를 누르고 뗀다 (지금 AF, 드라이브 설정을 따른다)
shoot() { key push s1; key push s2; key release s2; key release s1; }
# 반셔터를 누른 채 두기. AF-S 는 그동안 초점을 다시 잡지 않는다 (사람이 반셔터를 누른 채 셔터만 여러 번 누르는 것과 같다)
s1_hold() { key push s1; }
s2_click() { key push s2; key release s2; }
keys_release() { key release s2; key release s1; }
# /proc/uptime 의 1/100 초 단위 시각
now_cs() { read _u _r < /proc/uptime; echo "${_u%.*}${_u#*.}"; }
# 셔터 속도 값 (APPPREF_SHUTTER_SPEED_INDEX). HDR, 벌브 기록용
# 1스톱 = 16, 1초 = 0, 1/30 = 80, 1/2 = 16 (실기 EXIF 로 확인). 1초보다 긴 값은 음수이고 16비트 2의 보수로 저장된다 (BULB = 65440 = -96)
shutter_idx() { _s=$(prefman get 0 0xa340 l 2>/dev/null | sed -n 's/.*value = \([0-9-]*\).*/\1/p'); [ -n "$_s" ] && [ "$_s" -gt 32767 ] && _s=$((_s - 65536)); echo "$_s"; }
shutter_set() { _s=$1; [ "$_s" -lt 0 ] && _s=$((_s + 65536)); prefman set 0 0xa340 l $_s > /dev/null 2>&1; st app mode m > /dev/null 2>&1; }
BULB_IDX=-96
# 지금 셔터 속도를 초로 (올림). idx 0 = 1초, 음수는 더 긴 값 (-16 = 2초, -53 = 10초, -80 = 30초), 양수는 1초 미만 -> 1. BULB 는 0 (모름)
shutter_sec() { _i=$(shutter_idx); case "$_i" in ''|*[!0-9-]*) echo 1; return ;; esac; [ "$_i" = "$BULB_IDX" ] && { echo 0; return; }; [ "$_i" -gt 0 ] && { echo 1; return; }; awk -v i="$_i" 'BEGIN { s = exp(-i / 16 * log(2)); printf "%d\n", (s == int(s)) ? s : int(s) + 1 }'; }
# 사진 한 장이 파일로 나올 때까지 기다릴 초: 노출 + 장노출 노이즈 제거 (노출만큼 더) + 여유 10초
shot_wait() { _s=$(shutter_sec); echo $(( _s * 2 + 10 )); }
# 셔터 버튼을 하드웨어 수준에서 누르기 (bin/nxgpio, tools/nxgpio): 버튼이 연결된 GPIO 선을 출력 0 으로 (= 버튼이 GND 로 당김), 뗌은 입력으로.
# st key 와 evdev 주입은 카메라 앱의 벌브 종료 판정 (드라이버에 버튼 상태를 묻는 폴링) 을 못 속이지만 이 방법은 물리 버튼과 같다 (2026-10-26 실기).
# 반셔터 = gpio-59 (gpio7 블록 0x10020000 선 3), 셔터 = gpio-27 (gpio3 블록 0x10003000 선 3). 켜져 있는 동안 반드시 뗀다 (trap).
hw_s1() { "$D/bin/nxgpio" 10020000 3 "$1" > /dev/null 2>&1; }
hw_s2() { "$D/bin/nxgpio" 10003000 3 "$1" > /dev/null 2>&1; }
hw_release_all() { hw_s2 release; hw_s1 release; }
# 라이브 뷰가 움직이는지 (표시용 NV12 버퍼 4곳의 첫 두 줄을 0.4초 간격으로 비교, nxmem). 벌브/장노출이 시작되면 라이브 뷰가 멈춘다.
# 0 = 움직임 (촬영 화면), 1 = 멈춤 (노출 중, 재생 화면 등). 비교는 busybox md5sum (cmp 는 작업 환경에 없음, 2026-10-26)
lv_moving() {
  _B="$D/bin/busybox"
  _h1=""; for _a in bbaea500 bbb68e00 bbbe7700 bba6bc00; do "$D/bin/nxmem" r 0x$_a 1440 /tmp/nx500ex-lv_$_a > /dev/null 2>&1; _h1="$_h1 $($_B md5sum < /tmp/nx500ex-lv_$_a)"; done
  sleep 0.4
  _h2=""; for _a in bbaea500 bbb68e00 bbbe7700 bba6bc00; do "$D/bin/nxmem" r 0x$_a 1440 /tmp/nx500ex-lv_$_a > /dev/null 2>&1; _h2="$_h2 $($_B md5sum < /tmp/nx500ex-lv_$_a)"; done
  [ -n "$NXLVLOG" ] && echo "$(now_cs) $([ "$_h1" = "$_h2" ] && echo same || echo moving)" >> /tmp/nx500ex-lvlog
  [ "$_h1" != "$_h2" ]
}
# 앞 다이얼 (jog1) 을 돌려 셔터 값을 목표 idx 로 (M 모드). st key jog 는 앱을 거치므로 BULB 까지 앱 상태가 제대로 바뀐다 (prefman 으로 BULB 를 쓰면 30초 장노출로 동작)
jog_shutter_to() {
  _n=0
  while [ "$(shutter_idx)" != "$1" ] && [ $_n -lt 70 ]; do
    if [ "$(shutter_idx)" -gt "$1" ] 2>/dev/null; then st key jog jog1_ccw > /dev/null 2>&1; else st key jog jog1_cw > /dev/null 2>&1; fi
    _n=$((_n + 1)); sleep 0.2
  done
  [ "$(shutter_idx)" = "$1" ]
}
# 화면 끄기 (screen_off.sh 의 검은 창) 가 떠 있으면 걷는다. 검은 창이 있으면 다이얼 클릭 (st key jog) 이 안 먹는다 (2026-10-26 실기)
screen_wake() {
  for _p in /proc/[0-9]*; do grep -q -a "bin/blackout" $_p/cmdline 2>/dev/null && kill ${_p#/proc/} 2>/dev/null; done
  [ -f /tmp/nx500ex-blackout.pid ] && kill $(cat /tmp/nx500ex-blackout.pid) 2>/dev/null   # 어둡게 덮개 (nxosd box) 는 이름으로 못 찾는다
  [ -f /tmp/nx500ex-screenoff.pid ] && kill $(cat /tmp/nx500ex-screenoff.pid) 2>/dev/null
  rm -f /tmp/nx500ex-screenoff.pid /tmp/nx500ex-blackout.pid /tmp/nx500ex-blackout.job /tmp/nx500ex-blackout.dim
}
# 무음 셔터: 실제 노출이 약 0.2 초에서 멈춘다. 1/5 까지는 맞고, 1/4 는 약 0.2 스톱 모자라고, 그보다 느리면 모두 약 0.2 초,
# 수 초 이상은 사진이 깨진다 (2026-10-19 RAW 실측, ISO 100 F22 1/10 ~ 2초 14장). 1/5 (셔터 값 37) 보다 느리면 거부
SILENT_MIN_IDX=37
silent_on() { [ -f "$D/scripts/auto/silent.sh" ]; }
iso_now() { st cap capdtm getusr ISO 2>/dev/null | tr -d '\000\r' | sed -n 's/.*is \([A-Z_0-9]*\).*/\1/p'; }
dial() { set -- $(st cap capdtm getusr DIALMODE 2>/dev/null); echo "$3"; }
# 작업 중 화면 끄기 (메뉴 체크박스 = auto/screen_dark.sh 가 있으면).
# 화면 전체를 검은 창(blackout, NX-KS)으로 덮는다. AMOLED 라 검은 화소는 꺼진 것과 같다.
# (st app bb lcd off 는 실기에서 rc=0 이지만 변화 없었음)
# 화면 끄기 (screen_off.sh) 로 이미 검은 창이 떠 있으면 새로 띄우지 않고, 작업이 띄운 것 (표식 /tmp/nx500ex-blackout.job) 만 걷는다.
# (전에는 표식 없이 pid 파일을 덮어써서, 화면 끄기 중에 작업을 돌리면 작업이 끝날 때 화면이 켜진 채 남았다. 2026-12-02 실기)
# 덮개 띄우기 (화면 끄기, 자동 화면 끄기, 작업 중 화면 끄기가 같이 쓴다). 메뉴 "끄는 대신 어둡게" (auto/screen_dim.sh) 가 켜져 있으면
# 검은 창 대신 반투명 검정 (nxosd box) 으로 덮어 화면이 아주 어둡게 보인다 (라이브 뷰와 카메라 표시가 conf/screen_dim_pct % 밝기로, 기본 20).
# 어둡게 덮개는 입력을 가로채지 않는다 (검은 창은 다이얼 클릭과 녹화 키 주입을 막는다). pid 파일은 같은 것을 써서 걷는 쪽은 구분하지 않는다.
dim_argb() { _p=$(conf_get screen_dim_pct 20 5 60); printf '0x%02X000000' $(( (100 - _p) * 255 / 100 )); }
cover_start() {
  if [ -f "$D/scripts/auto/screen_dim.sh" ]; then
    "$D/bin/nxosd" box 0 0 720 480 $(dim_argb) 14400 < /dev/null > /dev/null 2>&1 &
    : > /tmp/nx500ex-blackout.dim   # 화면 보조 (nxosd assist) 가 이 표식을 보고 쉬지 않고 계속 그린다
  else
    rm -f /tmp/nx500ex-blackout.dim
    "$D/bin/blackout" < /dev/null > /dev/null 2>&1 &
  fi
  echo $! > /tmp/nx500ex-blackout.pid
}
lcd_dark() {
  [ -f "$D/scripts/auto/screen_dark.sh" ] || return 0
  [ -f /tmp/nx500ex-blackout.pid ] && [ -d /proc/$(cat /tmp/nx500ex-blackout.pid) ] && return 0
  cover_start
  : > /tmp/nx500ex-blackout.job; jlog "blackout on"
}
lcd_restore() {
  [ -f /tmp/nx500ex-blackout.job ] || return 0
  [ -f /tmp/nx500ex-blackout.pid ] && kill $(cat /tmp/nx500ex-blackout.pid) 2>/dev/null
  rm -f /tmp/nx500ex-blackout.pid /tmp/nx500ex-blackout.job /tmp/nx500ex-blackout.dim
}
# 드라이브: 작업 동안 단사로 바꾸고 끝나면 되돌린다.
# 연사 상태에서 셔터를 누르는 동안(st 한 번에 0.3~1초) 2~4장씩 찍히고, 카메라가 그것을 연사 묶음으로 보여 주고,
# 무음 셔터도 적용되지 않았다 (2026-10-19 실기).
# 드라이브 설정은 prefman 0 0xa5b8 (APPPREF_DRIVE_P, P/A/S/M 공통으로 보임) 에 있다.
# st app drive 와 capdtm setusr 로는 연사 저속(DRIVE_CONTILOW)이 돌아오지 않았다 (2026-10-19 실기). 설정 값을 직접 되돌리고 화면을 갱신한다
drive_now() { st cap capdtm getusr DRIVE 2>/dev/null | tr -d '\000\r' | sed -n 's/.*is \([A-Z_]*\).*/\1/p'; }
drive_save() {
  prefman get 0 0xa5b8 l 2>/dev/null | sed -n 's/.*value = \([0-9]*\).*/\1/p' > /tmp/nx500ex-drive.saved
  jlog "drive was $(drive_now) pref=$(cat /tmp/nx500ex-drive.saved)"
}
drive_single() { st app drive single > /dev/null 2>&1; }
drive_restore() {
  [ -s /tmp/nx500ex-drive.saved ] || return 0
  _d=$(cat /tmp/nx500ex-drive.saved); rm -f /tmp/nx500ex-drive.saved
  # 원래 단사였으면 되돌릴 것이 없다 (화면 갱신은 AF 위치를 가운데로 되돌리는 것으로 보여 필요할 때만)
  [ "$_d" = 0 ] && return 0
  prefman set 0 0xa5b8 l "$_d" > /dev/null 2>&1
  reapply_mode
  jlog "drive restore pref=$_d -> $(drive_now)"
}
# 3D LUT 재적재 (lut.sh, off_lut_reapply.sh, lutcal.sh). 표를 바꾼 뒤 카메라가 다시 적재하게 하는 방법:
# "OLED 색" 설정 (capdtm OLEDCOLOR, 끄기 0x6c0000 / 켜기 0x6c0001) 을 반대로 바꿨다가 되돌리면 라이브 뷰가 표를 다시 적재한다.
# AF, MF 모두 즉시, 화면 끊김 없음 (2026-10-26 실기. metol 문서에서 본 방법을 우리 실기로 확인해 채택).
# 그 전 방식 (반셔터 주입은 AF 에서만, MF 는 재생 화면 왕복 약 2초) 은 OLEDCOLOR 를 못 읽을 때의 대비책으로만 남긴다.
# 안 되는 것 (실기): AF 모드 재설정, LCD 껐다 켜기, 터치, 같은 모드 재진입, AEL, 드라이브, 화면 마법사 토글.
# 금지 (촬영 서비스가 죽음): 다이얼과 다른 st app mode, st cap capt stop, 렌즈 스위치 MF 에서 st cap iq af mv.
# AFMODE: AFMODE_MANUAL (MF, 렌즈 스위치 MF 도 포함) / 그 밖의 AFMODE_* (AF). FOCUSMODE 는 없는 이름 (2026-10-25 실기)
focus_is_af() { _m=$(st cap capdtm getusr AFMODE 2>/dev/null | tr -d '\000\r'); case "$_m" in *AFMODE_MANUAL*) return 1 ;; *AFMODE_*) return 0 ;; *) return 1 ;; esac; }
oled_get() { st cap capdtm getusr OLEDCOLOR 2>/dev/null | tr -d '\000\r' | sed -n 's/.*(\(0x[0-9a-fA-F]*\)).*/\1/p'; }
lut_reload() {
  _o=$(oled_get)
  case "$_o" in
    0x6c0000) _t=0x6c0001 ;;
    0x6c0001) _t=0x6c0000 ;;
    *) _t= ;;
  esac
  if [ -n "$_t" ]; then
    st cap capdtm setusr OLEDCOLOR $_t > /dev/null 2>&1; sleep 0.5; st cap capdtm setusr OLEDCOLOR $_o > /dev/null 2>&1
    [ "$(oled_get)" = "$_o" ] || { st cap capdtm setusr OLEDCOLOR $_o > /dev/null 2>&1; jlog "lut_reload: oledcolor restore retried"; }
    return 0
  fi
  jlog "lut_reload: OLEDCOLOR unreadable ($_o), fallback"
  key push s1; sleep 0.4; key release s1
  focus_is_af && return 0
  sleep 0.3; key click pb; sleep 1.2; key push s1; sleep 0.4; key release s1; sleep 0.3
}

# 체크박스 기능 켜고 끄기 (키 할당용, 메뉴의 체크박스와 같은 동작): toggle 스크립트이름 표시이름
toggle() {
  if [ -f "$D/scripts/auto/$1.sh" ]; then
    rm -f "$D/scripts/auto/$1.sh"; sync
    [ -f "$D/scripts/off_$1.sh" ] && sh "$D/scripts/off_$1.sh"
    popup "$2 끔" 1
  else
    cp "$D/scripts/$1.sh" "$D/scripts/auto/$1.sh"; sync
    sh "$D/scripts/$1.sh"
    popup "$2 켬" 1
  fi
}
# 메모리 카드의 사진 파일 수 (첫 장이 실제로 찍혔는지 확인용)
dcim_count() { find /mnt/mmc/DCIM -type f 2>/dev/null | wc -l; }
# 새 파일이 생길 때까지 최대 $2 초 기다린다 ($1 = 기다리기 전 파일 수)
wait_file() {
  _end=$(( $(now_cs) + ${2:-8} * 100 ))
  while [ $(now_cs) -lt $_end ]; do
    sleep 0.3
    [ "$(dcim_count)" -gt "$1" ] && return 0
  done
  return 1
}
# 첫 장: 반셔터를 누른 채(s1_hold 뒤) 셔터를 누르고, 새 파일이 생기는지 최대 $1 초 기다린다.
# AF-S 는 초점을 못 잡으면 셔터가 눌리지 않아 파일이 생기지 않는다.
# 렌즈 AF/MF 스위치가 AF 면 카메라 설정으로 MF 전환이 막혀 있어서(2026-10-19 실기) MF 전환 대신 반셔터를 계속 누르고 있는다.
first_shot() {
  _n=$(dcim_count); s2_click
  wait_file $_n "${1:-8}"
}
# 재생 화면 묶기 (메뉴 체크박스, auto/group.sh): 작업으로 찍은 사진을 순정 연사처럼 한 묶음으로 보이게 한다 (bin/nxgroup).
# 작업 시작 때 group_mark 로 있던 파일 목록을 남기고, 끝날 때 group_done 이 새로 생긴 JPG, SRW 를 묶는다.
# 카드의 파일 시각은 2초 단위라 시각 비교 대신 파일 목록을 비교한다.
GROUPLIST=/tmp/nx500ex-group.$$   # 작업마다 따로 (작업을 멈추자마자 다음 작업을 시작해도 섞이지 않게)
group_on() { [ -f "$D/scripts/auto/group.sh" ]; }
group_mark() { group_on && find /mnt/mmc/DCIM -type f \( -iname '*.JPG' -o -iname '*.SRW' \) 2>/dev/null | sort > $GROUPLIST; }
group_new() { find /mnt/mmc/DCIM -type f \( -iname '*.JPG' -o -iname '*.SRW' \) 2>/dev/null | sort | grep -vxF -f $GROUPLIST; }
group_done() {
  group_on && [ -f $GROUPLIST ] || return 0
  # 마지막 사진의 저장이 끝날 때까지: 새 파일 목록과 크기가 2초 동안 그대로일 때까지 (최대 20초)
  _p=; _i=0
  while [ $_i -lt 20 ]; do
    _s=$(group_new | xargs -r ls -l 2>/dev/null | md5sum)
    [ "$_s" = "$_p" ] && break
    _p=$_s; sleep 2; _i=$((_i + 2))
  done
  _f=$(group_new); rm -f $GROUPLIST
  _n=$(for _x in $_f; do echo "${_x%.*}"; done | sort -u | wc -l)
  [ "$_n" -ge 2 ] || return 0
  "$D/bin/nxgroup" $_f >> "$D/log/jobs.log" 2>&1
  jlog "group $_n shots rc=$?"
}
# 숫자 설정은 메뉴(nxmenu 의 num 항목)가 conf/<이름> 에 쓴다. 스크립트는 읽기만 한다
# conf_get 이름 기본값 [최소 최대]
conf_get() {
  _c=$(cat "$D/conf/$1" 2>/dev/null)
  case "$_c" in ''|*[!0-9]*) _c=$2 ;; esac
  [ -n "$3" ] && { [ "$_c" -lt "$3" ] || [ "$_c" -gt "$4" ]; } && _c=$2
  echo "$_c"
}
conf_set() { mkdir -p "$D/conf"; echo "$2" > "$D/conf/$1"; sync; }
