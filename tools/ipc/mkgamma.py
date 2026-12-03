# 톤 커브 설정 폴더 만들기: mk.py 이름 x0,x1,.. y0,y1,..  (22개씩)
import os, sys
name, xs, ys = sys.argv[1], sys.argv[2].split(","), sys.argv[3].split(",")
assert len(xs) == 22 and len(ys) == 22
os.makedirs("cfg/" + name, exist_ok=True)
with open("cfg/%s/gamma.txt" % name, "w") as f:
    for i in range(22):
        f.write("TC_LOW_ANCHOR_X%02d %s\nTC_LOW_ANCHOR_Y%02d %s\n" % (i, xs[i], i, ys[i]))
