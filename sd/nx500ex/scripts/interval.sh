#!/bin/sh
# 인터벌 촬영 (간단한 타임랩스): 정한 간격으로 정한 장수만큼 찍는다. 0장 = 중단할 때까지.
# 간격, 장수는 메뉴 인터벌 촬영 > (conf/iv_sec, conf/iv_count).
# 드라이브는 그동안 단사로 바꿨다가 되돌린다. 반셔터를 누른 채 두고 셔터만 누른다: 첫 장에서 초점(과 P/A/S 의 노출)이 잡히면 끝날 때까지 다시 잡지 않는다.
# 첫 장이 초점 실패로 찍히지 않으면 중단한다. 촬영이 밀리면 몰아서 찍지 않고 그 시점부터 다시 간격을 센다.
# 시작 지연 (conf/iv_delay 초): 누른 뒤 그만큼 기다렸다 시작.
# 노출 램핑 (conf/iv_ramp_up, iv_ramp_dn, 단위 1/3 스톱 한 칸): M 모드이고 장수가 정해져 있을 때 첫 장부터 마지막 장까지 셔터 속도를
#   고르게 그만큼 옮긴다 (밝게 = 느린 셔터 쪽, 어둡게 = 빠른 셔터 쪽. 해 질 녘과 해 뜰 녘 타임랩스). 셔터는 앞 다이얼 클릭 (st key jog) 으로
#   바꾸는데 반셔터를 누른 채로는 안 먹어서 (2026-12-02 실기) 그 장 앞에서 반셔터를 잠깐 놓았다 다시 누른다 (AF 렌즈면 그때 초점을 다시 잡음).
#   30초보다 길게는 안 간다. 램핑하는 장은 3~4초 더 걸리므로 (st 명령이 느림) 간격은 10초 이상을 권한다. 짧으면 밀린 만큼 늦게 찍는다. 장마다 셔터 값을 log/interval.csv 에 남긴다 (PC 디플리커용). 끝나면 처음 셔터 값으로 되돌린다.
. "${NX500EX:-/mnt/mmc/nx500ex}/scripts/common.sh"
job_running && { popup "다른 작업 중" 3; exit 0; }
screen_wake   # 화면 끄기 중이면 걷고 진행: 검은 창이 떠 있으면 팝업이 닫힌 뒤 셔터 키가 안 먹어 첫 장이 안 찍힌다 (2026-12-02 실기)
G=$(conf_get iv_sec 10 2 3600)
if silent_on && [ "$(shutter_idx)" -lt $SILENT_MIN_IDX ] 2>/dev/null; then
  popup "무음: 1/5초보다 느린 셔터 불가<br>셔터를 빠르게 하세요" 4; exit 0
fi
C=$(conf_get iv_count 0 0 9999)
DLY=$(conf_get iv_delay 0 0 3600)
RAMP=$(( $(conf_get iv_ramp_up 0 0 30) - $(conf_get iv_ramp_dn 0 0 30) ))   # 양수 = 점점 밝게 (느린 셔터), 단위 1/3 스톱
RN=""
if [ "$RAMP" -ne 0 ]; then
  if [ "$(dial)" != DIALMODE_MANUAL ] || [ "$C" -lt 2 ]; then RAMP=0; RN="<br>램핑은 M 모드 + 장수 지정에서만"
  elif [ "$RAMP" -gt 0 ]; then RN="<br>밝게 ${RAMP}칸"; else RN="<br>어둡게 $((-RAMP))칸"; fi
fi
[ "$DLY" -gt 0 ] && RN="$RN<br>${DLY}초 뒤 시작"
if [ "$C" -eq 0 ]; then CN=계속; else CN=${C}장; fi
if [ "$(dial)" = DIALMODE_MANUAL ]; then
  popup "인터벌 ${G}초 x ${CN} (EV 두번=중단)$RN" 3
else
  popup "M 모드 아님<br>첫 장의 노출로 고정됨$RN" 3
fi
(
  trap 'trap "" TERM; keys_release; lcd_restore; ramp_back; drive_restore; jlog "interval stopped after $k"; group_done; rm -f $JOBPID; exit 0' TERM
  k=0; RC=0; IDX0=""
  # 램핑으로 옮긴 셔터를 처음 값으로 (반셔터를 놓은 뒤에 불러야 다이얼이 먹는다)
  ramp_back() { [ -n "$IDX0" ] && [ "$RC" -ne 0 ] && { sleep 0.5; jog_shutter_to "$IDX0" || jlog "interval: shutter restore failed ($(shutter_idx) != $IDX0)"; }; }
  # 이번 장 (k+1 번째) 앞에서 램핑 목표만큼 다이얼을 돌린다
  ramp_step() {
    [ "$RAMP" -eq 0 ] && return 0
    _a=$RAMP; [ $_a -lt 0 ] && _a=$((-_a))
    _t=$(( (_a * k * 2 + (C - 1)) / (2 * (C - 1)) )); [ "$RAMP" -lt 0 ] && _t=$((-_t))
    [ $_t -eq $RC ] && return 0
    # 30초 (idx -80) 보다 길게는 안 간다: 처음 값에서 갈 수 있는 칸 수 (한 칸 = 16/3) 로 막는다 (칸마다 값을 읽으면 느려서)
    _m=$(( (IDX0 + 80) * 3 / 16 )); [ $_t -gt $_m ] && { _t=$_m; [ $RC -ge $_m ] && { jlog "interval ramp: 30s limit"; RAMP=0; return 0; }; }
    keys_release
    while [ $RC -ne $_t ]; do
      if [ $_t -gt $RC ]; then st key jog jog1_ccw > /dev/null 2>&1; RC=$((RC + 1))
      else st key jog jog1_cw > /dev/null 2>&1; RC=$((RC - 1)); fi
      sleep 0.15
    done
    s1_hold; sleep 0.7
    SEC=$(shutter_sec); W=$((SEC * 2 + 10))
  }
  _d=$((DLY + 3)); while [ $_d -gt 0 ]; do sleep 1; _d=$((_d - 1)); done
  jlog "interval start every ${G}s count ${C} dial=$(dial)"
  drive_save; drive_single
  group_mark
  s1_hold; sleep 1
  W=$(shot_wait); SEC=$(shutter_sec)   # 긴 노출 (밤) 이면 파일이 늦게 나온다: 8초 고정이라 10초 노출에서 "초점 실패" 로 오판했음 (2026-11-06)
  jlog "interval shutter ${SEC}s, wait up to ${W}s per shot, ramp ${RAMP}, delay ${DLY}s"
  [ "$RAMP" -ne 0 ] && { IDX0=$(shutter_idx); echo "$(date '+%Y-%m-%d %H:%M:%S'),start,$C,$RAMP" >> "$D/log/interval.csv"; }
  csv() { [ -n "$IDX0" ] && echo "$(date '+%Y-%m-%d %H:%M:%S'),$1,$(shutter_idx),$RC" >> "$D/log/interval.csv"; }
  if ! first_shot $W; then
    keys_release; drive_restore; rm -f $JOBPID; jlog "interval stopped: no photo on first shot (focus failed?)"
    popup "첫 장 초점 실패로 중단" 3; exit 0
  fi
  k=1; csv 1
  T0=$(now_cs)
  jlog "interval shot 1"
  lcd_dark
  while [ "$C" -eq 0 ] || [ $k -lt "$C" ]; do
    ramp_step
    NEXT=$((T0 + k * G * 100))
    while [ $(now_cs) -lt $NEXT ]; do sleep 0.1; done
    NOW=$(now_cs)
    # 1초 넘게 밀렸으면 이번 장부터 기준을 다시 잡는다
    [ $NOW -gt $((NEXT + 100)) ] && { jlog "interval late $(( (NOW - NEXT) / 100 ))s, rebase"; T0=$((NOW - k * G * 100)); }
    _n=$(dcim_count)
    s2_click; k=$((k + 1)); csv $k
    jlog "interval shot $k t=$(printf '%d.%02d' $(( (NOW - T0) / 100 )) $(( (NOW - T0) % 100 )))s"
    # 노출이 간격보다 길면 다음 셔터 입력이 무시되므로 파일이 나올 때까지 기다린 뒤 다음 장을 센다 (간격은 "찍고 나서" 기준이 됨)
    if [ "$SEC" -ge "$G" ]; then wait_file $_n $W > /dev/null; T0=$(( $(now_cs) - k * G * 100 )); fi
  done
  [ "$SEC" -ge "$G" ] || { _n=$(dcim_count); [ "$SEC" -ge 2 ] && wait_file $((_n - 1)) $W > /dev/null; }   # 마지막 장이 긴 노출이면 끝날 때까지 기다렸다가 정리
  keys_release; lcd_restore; ramp_back; drive_restore; sync; jlog "interval done $k"
  popup "인터벌 완료 ${k}장" 3
  group_done; rm -f $JOBPID
) < /dev/null > /dev/null 2>&1 &
echo $! > $JOBPID
