# 읽어 둔 레지스터를 풀어 보여 준다: rbget.py 폴더...
import struct, sys, subprocess
def s11(v): v &= 0x7ff; return v - 2048 if v >= 1024 else v
def hw(d, off, n):
    w = struct.unpack("<%dI" % n, d[off:off + 4 * n]); h = []
    for x in w: h += [x & 0xffff, x >> 16]
    return h
for s in sys.argv[1:]:
    for p in ("p1", "se"): subprocess.run(["curl", "-s", "-o", "rb_%s_%s.bin" % (s, p), "ftp://192.168.1.66/nx500ex/log/b1/rb_%s_%s.bin" % (s, p)])
    d = open("rb_%s_p1.bin" % s, "rb").read(); c = hw(d, 0, 10); r = hw(d, 0x1d8, 5)
    e = hw(open("rb_%s_se.bin" % s, "rb").read(), 0x204, 2)
    print("%-8s H %s L %s | R2Y %s | SE %s" % (s, [s11(v) for v in c[0:9]], [s11(v) for v in c[10:19]], [s11(v) for v in r[:9]], [s11(v) for v in e]))
