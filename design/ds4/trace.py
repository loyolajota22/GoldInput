import sys, numpy as np, cv2
from PIL import Image
d = sys.argv[1]; src = sys.argv[2]
c = np.load(d + '/contour.npy').astype(np.float64)
cx = 748.5
# smooth along the closed contour
def smooth(p, s):
    k = int(s * 4) | 1
    ker = cv2.getGaussianKernel(k, s)[:, 0]
    pad = np.concatenate([p[-k:], p, p[:k]])
    out = np.stack([np.convolve(pad[:, i], ker, 'same') for i in range(2)], 1)
    return out[k:-k]
c = smooth(c, 3.0)
# start at the top crossing of x = cx, walk to the bottom crossing; keep the left half
i_top = min(range(len(c)), key=lambda i: abs(c[i, 0] - cx) + (0 if c[i, 1] < 700 else 1e6))
c = np.roll(c, -i_top, axis=0)
i_bot = min(range(len(c)), key=lambda i: abs(c[i, 0] - cx) + (0 if c[i, 1] > 700 else 1e6))
a, b = c[:i_bot + 1], c[i_bot:]
half = a if a[:, 0].mean() < cx else b[::-1]
if half[0, 1] > half[-1, 1]: half = half[::-1]          # top -> bottom
half = half[half[:, 0] <= cx + 0.5]
half[0, 0] = cx; half[-1, 0] = cx
simp = cv2.approxPolyDP(half.astype(np.float32).reshape(-1, 1, 2), 2.2, False)[:, 0, :].astype(np.float64)
right = simp[::-1].copy(); right[:, 0] = 2 * cx - right[:, 0]
poly = np.concatenate([simp, right[1:-1]])            # left half top->bottom, then right bottom->top
n = len(poly)
print('points', n)
def bez(poly):
    n = len(poly); segs = []
    for i in range(n):
        p0, p1, p2, p3 = poly[i - 1], poly[i], poly[(i + 1) % n], poly[(i + 2) % n]
        segs.append((p1, p1 + (p2 - p0) / 6, p2 - (p3 - p1) / 6, p2))
    return segs
segs = bez(poly)
f = lambda v: '%.1f' % v
path = 'M%s %s ' % (f(poly[0, 0]), f(poly[0, 1])) + ' '.join(
    'C%s %s %s %s %s %s' % (f(s[1][0]), f(s[1][1]), f(s[2][0]), f(s[2][1]), f(s[3][0]), f(s[3][1])) for s in segs) + ' Z'
open(d + '/outline.txt', 'w').write(path)
print('path chars', len(path))
# rasterize and compare with the photo's silhouette
pts = []
for s in segs:
    for t in np.linspace(0, 1, 12, endpoint=False):
        u = 1 - t
        pts.append(u**3 * s[0] + 3 * u * u * t * s[1] + 3 * u * t * t * s[2] + t**3 * s[3])
pts = np.array(pts).round().astype(np.int32)
im = np.array(Image.open(src).convert('RGB'))
g = cv2.cvtColor(im, cv2.COLOR_RGB2GRAY)
m = (g < 200).astype(np.uint8)
m = cv2.morphologyEx(m, cv2.MORPH_CLOSE, np.ones((9, 9), np.uint8))
v = np.zeros_like(m); cv2.fillPoly(v, [pts], 1)
inter = (m & v).sum(); union = (m | v).sum()
print('IoU vs photo %.4f' % (inter / union))
dbg = im.copy(); cv2.polylines(dbg, [pts], True, (0, 200, 255), 3)
Image.fromarray(dbg).resize((750, 750)).save(d + '/outline_check.png')
