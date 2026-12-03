# 여러 JPEG 을 나란히 붙인다. 사용: side.py out.png a.jpg b.jpg ...
import sys
from PIL import Image
ims = []
for p in sys.argv[2:]:
    im = Image.open(p); im.draft("RGB", (820, 546)); ims.append(im.convert("RGB").resize((480, 320)))
cols = 3 if len(ims) > 2 else len(ims)
rows = (len(ims) + cols - 1) // cols
out = Image.new("RGB", (480 * cols, 320 * rows))
for i, im in enumerate(ims): out.paste(im, (480 * (i % cols), 320 * (i // cols)))
out.save(sys.argv[1])
