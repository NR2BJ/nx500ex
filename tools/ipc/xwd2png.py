# -*- coding: utf-8 -*-
# 카메라 화면 확인용: xwd 덤프 (BGRA 720x480) 를 라이브 뷰 (NV12) 위에 알파로 겹쳐 PNG 로. 인자: xwd [lv.nv12] out.png
import sys
import numpy as np
from PIL import Image

xwd = open(sys.argv[1], "rb").read()
out = sys.argv[-1]
W, H = 720, 480
hdr = int.from_bytes(xwd[0:4], "big")
ncol = int.from_bytes(xwd[76:80], "big")
off = hdr + ncol * 12
a = np.frombuffer(xwd[off:off + W * H * 4], np.uint8).reshape(H, W, 4).astype(np.float32)
osd = a[:, :, [2, 1, 0]]
alpha = a[:, :, 3:4] / 255.0
if len(sys.argv) > 3:
    lv = np.frombuffer(open(sys.argv[2], "rb").read(), np.uint8)
    Y = lv[:W * H].reshape(H, W).astype(np.float32)
    uv = lv[W * H:W * H * 3 // 2].reshape(H // 2, W // 2, 2).astype(np.float32) - 128
    U = uv[:, :, 0].repeat(2, 0).repeat(2, 1)
    V = uv[:, :, 1].repeat(2, 0).repeat(2, 1)
    bg = np.stack([Y + 1.402 * V, Y - 0.344 * U - 0.714 * V, Y + 1.772 * U], -1)
else:
    bg = np.full((H, W, 3), 90.0)
img = np.clip(osd * alpha + bg * (1 - alpha), 0, 255).astype(np.uint8)
Image.fromarray(img).save(out)
print("alpha: zero %.1f%% full %.1f%% partial %.1f%%" % ((alpha == 0).mean() * 100, (alpha == 1).mean() * 100, ((alpha > 0) & (alpha < 1)).mean() * 100))
