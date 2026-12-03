# rtos.bin (0x80000000) 디스어셈블 도우미: dis.py refs <주소hex> | dis.py d <시작hex> <길이hex>
import sys, struct
from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM
d = open("rtos.bin", "rb").read(); BASE = 0x80000000
md = Cs(CS_ARCH_ARM, CS_MODE_ARM)
def refs(a):
    w = struct.pack("<I", a); out = []; i = d.find(w)
    while i >= 0:
        if i % 4 == 0: out.append(BASE + i)
        i = d.find(w, i + 1)
    return out
def dis(a, n):
    off = a - BASE; pos = off
    while pos < off + n:
        chunk = d[pos:pos + 4]
        ins = list(md.disasm(chunk, BASE + pos))
        if ins:
            i = ins[0]; extra = ""
            if "[pc" in i.op_str and i.mnemonic.startswith("ldr"):
                try:
                    imm = int(i.op_str.split("#")[1].rstrip("]"), 16) if "#" in i.op_str else 0
                    la = i.address + 8 + imm; v = struct.unpack("<I", d[la - BASE:la - BASE + 4])[0]
                    extra = "  ; =0x%08x" % v
                    if 0x80000000 <= v < 0x80d00000:
                        s = d[v - BASE:v - BASE + 24].split(b"\0")[0]
                        if len(s) >= 3 and all(32 <= c < 127 for c in s): extra += ' "%s"' % s.decode()
                except Exception: pass
            print("%08x  %-8s %s%s" % (i.address, i.mnemonic, i.op_str, extra))
        else:
            print("%08x  .word 0x%08x" % (BASE + pos, struct.unpack("<I", chunk)[0]))
        pos += 4
if sys.argv[1] == "refs":
    for a in sys.argv[2:]: print(a, [hex(x) for x in refs(int(a, 16))])
else:
    dis(int(sys.argv[2], 16), int(sys.argv[3], 16))
