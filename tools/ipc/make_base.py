# -*- coding: utf-8 -*-
# 기반 톤 프로필 만들기: sd/nx500ex/base/tone/<id>.txt (색 처리 로더의 gamma.txt 내용) 와 메뉴 scripts/gui_base*.NX500, base/tones.txt.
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
    head = "# 자동 생성 (tools/ipc/make_base.py)\n"
    write(os.path.join(ROOT, "scripts", "gui_base.NX500"),
          head + "back|gui_ini\npage|톤 >|gui_base_tone\nbutton|톤과 색 끄기|base.sh off\nbutton|지금 설정 보기|base.sh show\n")
    write(os.path.join(ROOT, "scripts", "gui_base_tone.NX500"),
          head + "back|gui_base\n" + "".join("button|%s|base.sh tone %s\n" % (label, tid) for tid, label, _ in TONES) + "button|톤 끄기|base.sh tone off\n")


if __name__ == "__main__":
    main()
