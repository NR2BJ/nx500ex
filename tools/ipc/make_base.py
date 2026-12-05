# -*- coding: utf-8 -*-
# 기반 톤과 색 프로필 만들기: sd/nx500ex/base/tone/<id>.txt (색 처리 로더의 gamma.txt 내용), base/color/<id>.txt (color.txt 가운데 R2Y 와 SE.
# CC 는 카메라에서 bin/nxcc 가 그때그때의 값으로 채운다), 메뉴 scripts/gui_base*.NX500, 이름 목록 base/tones.txt, base/colors.txt,
# 선명화 프로필 목록 base/sharps.txt (값은 bin/nxee 에 넘기는 비율 셋).
# 사용: python3 tools/ipc/make_base.py   (저장소 루트에서. 표준 라이브러리만 씀)
#
# 순정 톤 커브 (2026-12-03 실기, 정지 사진용 레지스터 0xbb71f228 되읽기. docs/research/2026-12-03-ipc-loader-field-test.md 6장):
#   X 는 선형 센서 값 (검정 0, 포화 16383, 음수 구간 있음), Y 는 출력 (0~1023). 레지스터에는 곡선이 두 벌 있고 순정 사진은 둘째 벌과 같다
#   (첫째 벌을 넣으면 밝은 쪽이 Y 202 -> 191 로 어두워짐, 번갈아 3번 촬영). 로더는 두 벌을 같은 값으로 덮어쓴다.
#   ISO 100/1600/6400, 화이트 밸런스, 픽처 위저드 표준/비비드, 스마트 레인지에 따라 달라지지 않았다 (픽처 위저드 클래식만 다른 곡선).
# 프로필은 순정 곡선의 출력에 함수 f (0~1 -> 0~1) 를 씌워 만든다. 앵커의 X 는 순정 그대로.
import os

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "sd", "nx500ex")
X = [-1024, -439, -146, 0, 32, 74, 140, 232, 365, 550, 810, 1169, 1664, 2338, 3243, 4438, 5980, 7894, 10180, 12840, 15872, 16383]
Y_STOCK = [-219, -146, -73, 0, 16, 36, 64, 105, 156, 223, 305, 397, 500, 606, 704, 786, 860, 918, 960, 991, 1019, 1023]
Y_STOCK_1 = [-204, -136, -68, 0, 15, 34, 60, 99, 147, 210, 287, 374, 471, 570, 663, 743, 818, 885, 938, 983, 1019, 1023]   # 첫째 벌 (참고)


def smooth(v):
    return 3 * v * v - 2 * v * v * v


def contrast(k):
    """k > 0 이면 대비를 올리고 (중간 기울기 1 + k/2, 양 끝 1 - k), k < 0 이면 내린다. 0 과 1 은 그대로"""
    return lambda v: v + k * (smooth(v) - v)


def shadows(s):
    """어두운 쪽만 들어 올린다 (0 에서 기울기 1 + s). 밝은 쪽은 거의 그대로"""
    return lambda v: v + s * v * (1 - v) ** 3


def highlights(s):
    """밝은 쪽만 끌어내려 흰색 근처의 단계를 넓힌다 (shadows 를 뒤집은 것)"""
    g = shadows(s)
    return lambda v: 1 - g(1 - v)


def fade(lo, hi, k):
    """검정을 lo 로 띄우고 흰색을 hi 로 낮춘 바랜 느낌"""
    c = contrast(k)
    return lambda v: lo + (hi - lo) * c(v)


TONES = [
    ("soft", "부드럽게", contrast(-0.35)),
    ("flat", "플랫", contrast(-0.7)),
    ("hard", "강하게", contrast(0.35)),
    ("hard2", "아주 강하게", contrast(0.6)),
    ("shadow", "그림자 살리기", shadows(0.9)),
    ("highlight", "하이라이트 살리기", highlights(0.9)),
    ("fade", "페이드", fade(0.04, 0.97, -0.25)),
]


# 색: R2Y (톤 커브 뒤 RGB -> YCbCr, 256 이 1.0) 와 SE (CbCr 2x2, 128 이 1.0). 순정은 R2Y 77,150,29 / -48,-95,143 / 143,-120,-23, SE 128,0,0,128.
# 흑백 필터는 SE 를 0 으로 (색을 지움) 하고 R2Y 의 밝기 줄을 필터 색 쪽으로 기울인다 (합 256). 빨강 필터 값은 12-03 낮 실기에서 쓴 것.
R2Y_STOCK = [77, 150, 29, -48, -95, 143, 143, -120, -23]


def sat(pct):
    v = int(round(128 * pct / 100.0))
    return R2Y_STOCK, [v, 0, 0, v]


def mono(r, g, b):
    return [r, g, b] + R2Y_STOCK[3:], [0, 0, 0, 0]


COLORS = [
    ("sat75", "채도 낮게", sat(75)),
    ("sat125", "채도 높게", sat(125)),
    ("mono", "흑백", mono(77, 150, 29)),
    ("mono_y", "흑백 노랑 필터", mono(102, 154, 0)),
    ("mono_o", "흑백 주황 필터", mono(154, 102, 0)),
    ("mono_r", "흑백 빨강 필터", mono(230, 26, 0)),
    ("mono_g", "흑백 초록 필터", mono(38, 205, 13)),
]
IJ = ["00", "01", "02", "10", "11", "12", "20", "21", "22"]

# 선명화: bin/nxee 가 정지 사진용 선명화 표의 모든 ISO 줄에 곱하는 비율 (세기 %, 넘침 한계 %, 노이즈 문턱 %). 100 100 100 이 순정.
#   세기 0 이면 선명화가 꺼진다. 한계를 낮추면 테두리의 밝고 어두운 띠 (넘침) 가 줄고, 문턱을 올리면 잔결과 노이즈에는 선명화가 걸리지 않는다
#   (2026-12-05 실기: ISO 1600 에서 가운데 영역의 라플라시안 표준편차가 순정 6.2, 세기 0 은 2.3, 세기 60 한계 40 은 4.5, 문턱 200 은 3.6).
SHARPS = [
    ("none", "선명화 없음", (0, 100, 100)),
    ("low", "약하게", (50, 100, 100)),
    ("soft", "부드럽게 (띠 적게)", (70, 40, 100)),
    ("smooth", "매끈하게 (잔결 덜)", (100, 100, 200)),
    ("fine", "잔결 살리기", (100, 100, 50)),
    ("high", "강하게", (140, 100, 100)),
    ("max", "아주 강하게", (180, 130, 100)),
]


def color_txt(r2y, se):
    return "".join("R2Y_MAT_%s %d\n" % (n, v) for n, v in zip(IJ, r2y)) + "".join("SE_MAT_%s %d\n" % (n, v) for n, v in zip(["00", "01", "10", "11"], se))


def anchors(f):
    e = 1e-4
    slope0 = (f(e) - f(0)) / e
    ys = []
    for y in Y_STOCK:
        v = f(y / 1023.0) * 1023 if y > 0 else f(0) * 1023 + y * slope0   # 검정 아래 (음수) 는 0 에서의 기울기로 잇는다
        ys.append(int(round(max(-1024, min(1023, v)))))
    for i in range(1, len(ys)):
        ys[i] = max(ys[i], ys[i - 1])                                      # 뒤집히지 않게
    return ys


def gamma_txt(ys):
    return "".join("TC_LOW_ANCHOR_X%02d %d\nTC_LOW_ANCHOR_Y%02d %d\n" % (i, X[i], i, ys[i]) for i in range(22))


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def main():
    tone_dir = os.path.join(ROOT, "base", "tone")
    os.makedirs(tone_dir, exist_ok=True)
    for n in os.listdir(tone_dir):
        if n.endswith(".txt"):
            os.remove(os.path.join(tone_dir, n))
    lst = []
    for tid, label, f in TONES:
        ys = anchors(f)
        write(os.path.join(tone_dir, tid + ".txt"), gamma_txt(ys))
        lst.append("%s|%s\n" % (tid, label))
        print("%-10s %-10s %s" % (tid, label, " ".join("%d" % y for y in ys)))
    write(os.path.join(tone_dir, "stock.txt"), gamma_txt(Y_STOCK))          # 확인용: 넣어도 순정과 같아야 한다
    lst.append("stock|순정 곡선 (확인용)\n")
    write(os.path.join(ROOT, "base", "tones.txt"), "# 자동 생성 (tools/ipc/make_base.py). id|표시 이름\n" + "".join(lst))
    color_dir = os.path.join(ROOT, "base", "color")
    os.makedirs(color_dir, exist_ok=True)
    for n in os.listdir(color_dir):
        if n.endswith(".txt"):
            os.remove(os.path.join(color_dir, n))
    for cid, label, (r2y, se) in COLORS:
        write(os.path.join(color_dir, cid + ".txt"), color_txt(r2y, se))
    write(os.path.join(ROOT, "base", "colors.txt"), "# 자동 생성 (tools/ipc/make_base.py). id|표시 이름\n" + "".join("%s|%s\n" % (c, l) for c, l, _ in COLORS))
    head = "# 자동 생성 (tools/ipc/make_base.py)\n"
    write(os.path.join(ROOT, "scripts", "gui_base_color.NX500"),
          head + "back|gui_base\n" + "".join("button|%s|base.sh color %s\n" % (label, cid) for cid, label, _ in COLORS) + "button|색 끄기|base.sh color off\n")
    write(os.path.join(ROOT, "scripts", "gui_base.NX500"),
          head + "back|gui_ini\npage|톤 >|gui_base_tone\npage|색 >|gui_base_color\npage|선명화 >|gui_base_sharp\npage|효과 바로 가기 >|gui_fx\nbutton|전부 끄기 (순정)|base.sh off\nbutton|지금 설정 보기|base.sh show\n")
    write(os.path.join(ROOT, "base", "sharps.txt"), "# 자동 생성 (tools/ipc/make_base.py). id|표시 이름|세기 % 한계 % 문턱 % (bin/nxee set 에 그대로 넘김)\n" + "".join("%s|%s|%d %d %d\n" % ((c, l) + v) for c, l, v in SHARPS))
    write(os.path.join(ROOT, "scripts", "gui_base_sharp.NX500"),
          head + "back|gui_base\n" + "".join("button|%s|base.sh sharp %s\n" % (label, sid) for sid, label, _ in SHARPS) + "button|선명화 순정으로|base.sh sharp off\n")
    write(os.path.join(ROOT, "scripts", "gui_base_tone.NX500"),
          head + "back|gui_base\n" + "".join("button|%s|base.sh tone %s\n" % (label, tid) for tid, label, _ in TONES) + "button|톤 끄기|base.sh tone off\n")


if __name__ == "__main__":
    main()
