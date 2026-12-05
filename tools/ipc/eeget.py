# wbee (선명화) 레지스터 되읽기 풀기와 wbee.txt 만들기. 사용: eeget.py <이름>...  (wbee_map.txt 가 있는 폴더에서)
# c3_<이름>_ee.bin 은 카메라에서 nxmem r 0xbb71e580 0x780 으로 읽은 것 (정지 사진 블록 + 0x1280 부터. 라이브 뷰는 0xbb71c580)
import sys, re, struct
def fields(mapfile="wbee_map.txt"):
    out = []
    for l in open(mapfile):
        m = re.match(r"(\S+)\s+off 0x([0-9a-f]+) size (\d) (whole|bits (\d+)\.\.(\d+))", l)
        if not m: continue
        off, size = int(m.group(2), 16), int(m.group(3))
        lsb, w = (0, size * 8) if m.group(4) == "whole" else (int(m.group(5)), int(m.group(6)) - int(m.group(5)) + 1)
        out.append((m.group(1), off, size, lsb, w))
    return out
def pos(off): return 0x18 + off - 0x0c if off < 0x44 else 0x84 + off - 0x44
def decode(name, F):
    d = open("c3_%s_ee.bin" % name, "rb").read(); r = {}
    for k, off, size, lsb, w in F:
        p = pos(off); v = int.from_bytes(d[p:p + size], "little"); r[k] = (v >> lsb) & ((1 << w) - 1)
    return r
def write(path, vals, F):
    open(path, "w", newline="\n").write("".join("%s %d\n" % (k, vals[k]) for k, *_ in F))
if __name__ == "__main__":
    F = fields(); names = sys.argv[1:]
    R = [decode(n, F) for n in names]
    print("%-22s" % "key", " ".join("%10s" % n for n in names))
    for k, off, size, lsb, w in F:
        print("%-22s" % k, " ".join("%10d" % r[k] for r in R), "  (w%d)" % w)
