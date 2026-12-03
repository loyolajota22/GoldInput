import sys, numpy as np, cv2
from PIL import Image
src = sys.argv[1]; out = sys.argv[2]
im = np.array(Image.open(src).convert('RGB'))
g = cv2.cvtColor(im, cv2.COLOR_RGB2GRAY)
h, w = g.shape
print('size', w, h)
# silhouette: anything not near-white
mask = (g < 200).astype(np.uint8) * 255
mask = cv2.morphologyEx(mask, cv2.MORPH_CLOSE, np.ones((9, 9), np.uint8))
cnts, _ = cv2.findContours(mask, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
c = max(cnts, key=cv2.contourArea)
x, y, bw, bh = cv2.boundingRect(c)
print('bbox', x, y, bw, bh, 'area', cv2.contourArea(c))
# luminance profile inside: histogram of body
inside = np.zeros_like(g); cv2.drawContours(inside, [c], -1, 255, -1)
vals = g[inside > 0]
print('lum pct 5/25/50/75/95:', np.percentile(vals, [5, 25, 50, 75, 95]))
# very dark regions (wells) inside
dark = ((g < 18) & (inside > 0)).astype(np.uint8) * 255
dark = cv2.morphologyEx(dark, cv2.MORPH_OPEN, np.ones((5, 5), np.uint8))
dc, _ = cv2.findContours(dark, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)
for d in sorted(dc, key=cv2.contourArea, reverse=True)[:8]:
    (cx, cy), r = cv2.minEnclosingCircle(d)
    print('dark blob center %.0f,%.0f r %.0f area %.0f' % (cx, cy, r, cv2.contourArea(d)))
# circles (sticks, buttons)
blur = cv2.GaussianBlur(g, (9, 9), 2)
for (rmin, rmax, label) in ((95, 150, 'big'), (30, 60, 'mid'), (18, 34, 'small')):
    cs = cv2.HoughCircles(blur, cv2.HOUGH_GRADIENT, dp=1.2, minDist=60, param1=80, param2=35, minRadius=rmin, maxRadius=rmax)
    if cs is not None:
        print(label, [tuple(int(v) for v in cc) for cc in cs[0][:12]])
# save mask and contour points (every 4th) for the tracer
np.save(out + '/contour.npy', c[:, 0, :])
dbg = im.copy()
cv2.drawContours(dbg, [c], -1, (255, 0, 0), 3)
Image.fromarray(dbg).resize((750, 750)).save(out + '/silhouette.png')
