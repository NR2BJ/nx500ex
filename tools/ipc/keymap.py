# 색 처리 로더 함수를 훑어 키 -> (스택 구조체 오프셋, 칸 크기, 비트 위치, 비트 폭) 을 뽑는다 (rtos.bin 이 있는 폴더에서, capstone 필요).
# 사용: keymap.py <함수 시작 hex> <길이 hex> <안 씀> [스택 틀 크기 hex] [r5 가 가리키는 sp 오프셋 hex]
#   wbee: keymap.py 0x8039c920 0xdf0 8 0x5d8 0x18   cfai: keymap.py 0x80393fb0 0xccc 8   lcac: keymap.py 0x80392e88 0x2c0 8
# 결과는 wbee_map.txt, cfai_map.txt, lcac_map.txt (docs/research/2026-12-05-sharpening-table.md 1장)
import sys, struct, re
from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM
d = open("rtos.bin", "rb").read(); B = 0x80000000
md = Cs(CS_ARCH_ARM, CS_MODE_ARM)
start, n, tmp = int(sys.argv[1], 16), int(sys.argv[2], 16), int(sys.argv[3], 16)
FIND = 0x803c5b74
FRAME = int(sys.argv[4], 16) if len(sys.argv) > 4 else 0
R5 = int(sys.argv[5], 16) if len(sys.argv) > 5 else 0
ins = []
for a in range(start, start + n, 4):
    l = list(md.disasm(d[a - B:a - B + 4], a))
    ins.append(l[0] if l else None)
def lit(i):
    m = re.search(r"\[pc, #(-?0x[0-9a-f]+|\d+)\]", i.op_str)
    if not m: return None
    la = i.address + 8 + int(m.group(1), 0); v = struct.unpack("<I", d[la - B:la - B + 4])[0]
    if 0x80000000 <= v < 0x80d00000:
        s = d[v - B:v - B + 40].split(b"\0")[0]
        if len(s) >= 3 and all(32 <= c < 127 for c in s): return s.decode()
    return None
# 호출마다: 그 앞에서 가장 가까운 r1 리터럴이 키
calls = []
for k, i in enumerate(ins):
    if i and i.mnemonic == "bl" and int(i.op_str[1:], 16) == FIND:
        key = None
        for j in range(k - 1, max(k - 14, 0), -1):
            if ins[j] and ins[j].mnemonic == "ldr" and ins[j].op_str.startswith("r1, [pc"): key = lit(ins[j]); break
        calls.append((k, key))
out = []
for c, (k, key) in enumerate(calls):
    end = calls[c + 1][0] if c + 1 < len(calls) else min(k + 16, len(ins))
    seg = [i for i in ins[k + 1:end] if i]
    store = None; bf = None; raw = []
    mw = None
    for i in seg:
        if i.mnemonic == "movw" and i.op_str.startswith("r3, #"): mw = int(i.op_str.split("#")[1], 0)
        if i.mnemonic == "bfi" and mw is not None and bf is None:
            p = i.op_str.split(", "); bf = (int(p[2][1:], 0), int(p[3][1:], 0)); store = (FRAME + mw - 0x10000, 2)
        mm5 = re.match(r"str(b|h|)ne$", i.mnemonic)
        if mm5 and "[r5" in i.op_str:
            q = re.search(r"\[r5(?:, #(0x[0-9a-f]+|\d+))?\]", i.op_str); store = (R5 + int(q.group(1) or "0", 0), {"b": 1, "h": 2, "": 4}[mm5.group(1)])
        if i.mnemonic.endswith("ne") or i.mnemonic in ("cmp",): raw.append("%s %s" % (i.mnemonic, i.op_str))
        m = re.match(r"str(b|h|)ne$", i.mnemonic)
        if m:
            mm = re.search(r"\[sp(?:, #(0x[0-9a-f]+|\d+))?\]", i.op_str)
            if mm: store = (int(mm.group(1) or "0", 0), {"b": 1, "h": 2, "": 4}[m.group(1)])
        if i.mnemonic == "bfine":
            p = i.op_str.split(", "); bf = (int(p[2][1:], 0), int(p[3][1:], 0))
    out.append((key, store, bf, raw))
for key, store, bf, raw in out:
    if store is None: print("%-26s ??? %s" % (key, " | ".join(raw)))
    else: print("%-26s off 0x%03x size %d %s" % (key, store[0], store[1], "bits %d..%d (w %d)" % (bf[0], bf[0] + bf[1] - 1, bf[1]) if bf else "whole"))
print("calls", len(calls), "last call at 0x%x" % ins[calls[-1][0]].address)
