# 사용 (카메라에서): sh shots.sh 폴더1 폴더2 ...  -> 폴더마다 읽기 모드로 한 장
. /mnt/mmc/nx500ex/scripts/common.sh
cd $D
T="bin/busybox timeout -t 6"
dbg() { $T st cap iq ipc proc debug "$@" > /dev/null 2>&1; }
one() { n=$(dcim_count); shoot; wait_file $n 15; sleep 2; echo "$1 $(ls /mnt/mmc/DCIM/*/ | tail -1)"; }
for c in "$@"; do
  if [ $c = base ]; then one base; continue; fi
  dbg path param $c; dbg mode load
  one $c
  dbg mode off
  [ "$(ps ax | grep -c '[d]i-camera-app')" = 1 ] || { echo "APP DEAD at $c"; break; }
done
echo end
