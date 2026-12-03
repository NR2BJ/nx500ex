# 되읽은 정지 사진 레지스터 (0xbb71f200 부터 0x240) 에서 톤 커브 두 벌과 CC, R2Y 를 푼다: tcget.py 이름...
import struct, sys, subprocess
def sx(v, b): v &= (1 << b) - 1; return v - (1 << b) if v >= (1 << (b - 1)) else v
def parse(d):
    h = struct.unpack("<%dH" % (len(d) // 2), d)
    tc = h[0x28 // 2:]
    out = {}
    for n, o in (("1", 0), ("2", 0xd8 // 2)):
        out["X" + n] = [sx(v, 15) for v in tc[o:o + 22]]
        out["Y" + n] = [sx(v, 11) for v in tc[o + 22:o + 44]]
        out["S" + n] = list(tc[o + 44:o + 66]); out["Q" + n] = list(tc[o + 66:o + 88])
    c = h[0:20]; out["H"] = [sx(v, 11) for v in c[0:9]]; out["L"] = [sx(v, 11) for v in c[10:19]]
    out["R"] = [sx(v, 11) for v in h[0x1d8 // 2:0x1d8 // 2 + 9]]
    return out
if __name__ == "__main__":
    base = None
    for s in sys.argv[1:]:
        subprocess.run(["curl", "-s", "-o", "t_%s.bin" % s, "ftp://192.168.1.66/nx500ex/log/b1/t_%s.bin" % s])
        subprocess.run(["curl", "-s", "-o", "t_%s_se.bin" % s, "ftp://192.168.1.66/nx500ex/log/b1/t_%s_se.bin" % s])
        p = parse(open("t_%s.bin" % s, "rb").read())
        e = struct.unpack("<4H", open("t_%s_se.bin" % s, "rb").read()[0x204:0x20c])
        p["E"] = [sx(v, 11) for v in e]
        if base is None: base = p; print(s); [print("  ", k, v) for k, v in p.items()]
        else:
            diff = [k for k in p if p[k] != base[k]]
            print(s, "다른 것:", diff or "없음")
            for k in diff: print("  ", k, p[k])
