#!/bin/sh
# 어두운 곳 AF 의 초점 잠금 풀기 (키에 할당할 때 쓰는 이름. 메뉴는 dark_af.sh off 를 부른다)
exec sh "${NX500EX:-/mnt/mmc/nx500ex}/scripts/dark_af.sh" off
