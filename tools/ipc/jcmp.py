# 두 JPEG 을 줄여서 통계 비교: 평균 RGB, 밝기 분위수, 차이. 사용: cmp.py a.jpg b.jpg [...]
import sys
import numpy as np
from PIL import Image
def load(p):
    im = Image.open(p); im.draft("RGB", (820, 546)); im = im.convert("RGB").resize((648, 432), Image.BILINEAR)
    return np.asarray(im, np.float32)
base = load(sys.argv[1])
def stat(a):
    Y = a @ np.array([0.299, 0.587, 0.114], np.float32)
    q = np.percentile(Y, [1, 10, 25, 50, 75, 90, 99])
    return "RGB %5.1f %5.1f %5.1f  Y分 %s" % (a[..., 0].mean(), a[..., 1].mean(), a[..., 2].mean(), " ".join("%3.0f" % v for v in q))
print("%-14s %s" % (sys.argv[1][-12:], stat(base)))
for p in sys.argv[2:]:
    a = load(p); d = a - base
    print("%-14s %s  차이 평균 %+5.2f 절대 %5.2f 최대 %3.0f" % (p[-12:], stat(a), d.mean(), np.abs(d).mean(), np.abs(d).max()))
