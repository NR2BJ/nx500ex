# 사용 (카메라에서): sh rb.sh 폴더...  -> 폴더마다 읽기 모드로 한 장 찍고 정지 사진용 레지스터를 읽어 둔다 (rb_폴더_p1.bin, _se.bin, _tc.bin)
. /mnt/mmc/nx500ex/scripts/common.sh
cd $D
T="bin/busybox timeout -t 6"
dbg() { $T st cap iq ipc proc debug "$@" > /dev/null 2>&1; }
for c in "$@"; do
  [ $c = base ] || { dbg path param $c; dbg mode load; }
  n=$(dcim_count); shoot; wait_file $n 15; sleep 2; echo "$c $(ls /mnt/mmc/DCIM/*/ | tail -1)"
  bin/nxmem r 0xbb71f200 0x240 log/b1/rb_${c}_p1.bin > /dev/null 2>&1
  bin/nxmem r 0x208106b0 0x210 log/b1/rb_${c}_se.bin > /dev/null 2>&1
  dbg mode off
done
echo end
