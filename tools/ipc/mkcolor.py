# color.txt 를 값 그대로 만든다: mkq.py 이름 L9 H9 R2Y9 SE4 (쉼표로, 'd' 는 실측 기본값)
import os, sys
DEF = {"L": [128, 167, -54, 128, -55, -38, 128, -30, 140], "H": [128, 124, -34, 128, -41, -34, 128, -47, 150],
       "R": [77, 150, 29, -48, -95, 143, 143, -120, -23], "S": [128, 0, 0, 128]}
name = sys.argv[1]
v = {}
for k, a in zip("LHRS", sys.argv[2:6]): v[k] = DEF[k] if a == "d" else [int(round(float(x))) for x in a.split(",")]
ij = ["00", "01", "02", "10", "11", "12", "20", "21", "22"]
os.makedirs("cfg/" + name, exist_ok=True)
with open("cfg/%s/color.txt" % name, "w") as f:
    for p, k in (("CC_RGBL_MAT_", "L"), ("CC_RGBH_MAT_", "H"), ("R2Y_MAT_", "R")):
        for n, x in zip(ij, v[k]): f.write("%s%s %d\n" % (p, n, x))
    for n, x in zip(["00", "01", "10", "11"], v["S"]): f.write("SE_MAT_%s %d\n" % (n, x))
