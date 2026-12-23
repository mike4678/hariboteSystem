import sys
from PIL import Image
import numpy as np
from numpy.lib.stride_tricks import as_strided

# args: image.png template.png [thresh]
img = np.asarray(Image.open(sys.argv[1]).convert('RGB')).astype(np.int16)
tpl = np.asarray(Image.open(sys.argv[2]).convert('RGB')).astype(np.int16)
th, tw = tpl.shape[0], tpl.shape[1]
H, W = img.shape[0], img.shape[1]
if H < th or W < tw:
    print(-1, -1, 9999)
    sys.exit(0)

mx = tpl.max(axis=2)
mn = tpl.min(axis=2)
mask = ((mx >= 220) | (mx <= 40)).astype(np.int16)
npx = max(1, int(mask.sum()))

best = (10 ** 9, -1, -1)
for y in range(0, H - th + 1):
    band = img[y:y + th]
    win = as_strided(band, shape=(W - tw + 1, th, tw, 3),
                     strides=(band.strides[1], band.strides[0], band.strides[1], band.strides[2]))
    d = np.abs(win - tpl[None, :, :, :]).sum(axis=3)
    score = (d * mask[None, :, :]).sum(axis=(1, 2))
    xs = int(score.argmin())
    if int(score[xs]) < best[0]:
        best = (int(score[xs]), xs, y)
print(best[1], best[2], round(best[0] / (npx * 3), 1))
