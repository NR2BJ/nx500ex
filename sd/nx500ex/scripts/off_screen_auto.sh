#!/bin/sh
# 자동 화면 끄기 멈춤 (지금 덮여 있는 검은 창은 그대로 두고, 감시만 끝낸다)
PID=/tmp/nx500ex-screenauto.pid
[ -f $PID ] && kill $(cat $PID) 2>/dev/null
rm -f $PID
exit 0
