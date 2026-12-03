#!/bin/sh
# 항상 어둡게 끔
PID=/tmp/nx500ex-dimhold.pid
[ -f $PID ] && kill $(cat $PID) 2>/dev/null
rm -f $PID
exit 0
