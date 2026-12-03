"""Draws the edges of the vector's shapes over the reference photo to check placement."""
import sys
import numpy as np
import cv2
from PIL import Image

src, out = sys.argv[1], sys.argv[2]
im = np.array(Image.open(src).convert('RGB'))
CX = 748.5
mx = lambda x: 2 * CX - x
col = (0, 230, 255)
thin = 2

def circ(c, r):
    cv2.circle(im, (int(round(c[0])), int(round(c[1]))), int(r), col, thin, cv2.LINE_AA)

for w in ((305, 566), (1192, 566)):
    circ(w, 167)
xw, yw = 1192, 566
for b in ((xw, yw - 106), (xw + 105, yw), (xw, yw + 106), (xw - 105, yw)):
    circ(b, 46)
for s in ((526, 764), (971, 764)):
    for r in (130, 124, 95, 84, 55):
        circ(s, r)
circ((CX, 768), 24)
# d-pad arms
arm = np.array([[-28, -104], [28, -104], [28, -46], [0, -20], [-28, -46]], float)
for rot in (0, 90, 180, 270):
    t = np.radians(rot)
    R = np.array([[np.cos(t), -np.sin(t)], [np.sin(t), np.cos(t)]])
    p = (arm @ R.T + np.array([305, 566])).round().astype(np.int32)
    cv2.polylines(im, [p], True, col, thin, cv2.LINE_AA)
# share / options
for x in (447, mx(447) - 32):
    cv2.rectangle(im, (int(x), 388), (int(x + 32), 450), col, thin, cv2.LINE_AA)
# touchpad top face and surface
cv2.rectangle(im, (516, 346), (int(mx(516)), 404), (255, 120, 0), thin, cv2.LINE_AA)
cv2.rectangle(im, (519, 402), (int(mx(519)), 607), col, thin, cv2.LINE_AA)
# grip cap boundary and bumpers (sampled beziers)
def bez(p0, p1, p2, p3, n=40):
    t = np.linspace(0, 1, n)[:, None]
    u = 1 - t
    return (u**3 * p0 + 3 * u * u * t * p1 + 3 * u * t * t * p2 + t**3 * p3).round().astype(np.int32)
for f in ((lambda x: x), mx):
    pts = bez(np.array([f(40), 1040]), np.array([f(120), 1094]), np.array([f(250), 1114]), np.array([f(356), 1060]))
    cv2.polylines(im, [pts], False, (255, 120, 0), thin, cv2.LINE_AA)
    a = bez(np.array([f(212), 352]), np.array([f(224), 316]), np.array([f(262), 300]), np.array([f(320), 300]))
    b = bez(np.array([f(320), 300]), np.array([f(380), 300]), np.array([f(418), 314]), np.array([f(434), 352]))
    cv2.polylines(im, [np.concatenate([a, b])], False, (255, 120, 0), thin, cv2.LINE_AA)
# grille
for (yy, n) in ((650, 6), (664, 7), (678, 6)):
    for i in range(n):
        circ((CX + (i - (n - 1) / 2) * 15, yy), 4)
Image.fromarray(im).save(out + '/overlay_full.png')
Image.fromarray(im[280:1220, 20:1480]).resize((1095, 705)).save(out + '/overlay.png')
print('ok')
