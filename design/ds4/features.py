import sys, numpy as np, cv2
from PIL import Image
im = np.array(Image.open(sys.argv[1]).convert('RGB')); g = cv2.cvtColor(im, cv2.COLOR_RGB2GRAY).astype(float)
g = cv2.GaussianBlur(g, (7, 7), 2)
print('grip columns: luminance by y (every 20 px, y 860..1200)')
for x in (90, 160, 240, 330, 400):
    col = [int(g[y, x - 6:x + 7].mean()) for y in range(860, 1201, 20)]
    print(' x=%d' % x, col)
def radial(cx, cy, rmax=150):
    out = []
    for r in range(0, rmax, 6):
        a = np.linspace(0, 2 * np.pi, 72, endpoint=False)
        xs = (cx + r * np.cos(a)).astype(int); ys = (cy + r * np.sin(a)).astype(int)
        out.append(int(np.median(g[ys, xs])))
    return out
print('left stick radial (r 0..144 step 6):', radial(526, 764))
print('left well radial (r 0..186):', radial(305, 566, 190))
print('PS button radial:', radial(751, 768, 48))
print('touchpad rows at x=760 (y 330..630 step 10):', [int(g[y, 755:766].mean()) for y in range(330, 631, 10)])
print('touchpad cols at y=480 (x 500..540 / 980..1020):', [int(g[475:486, x].mean()) for x in range(500, 541, 4)], [int(g[475:486, x].mean()) for x in range(980, 1021, 4)])
print('top edge rows at x=600 (y 330..360):', [int(g[y, 595:606].mean()) for y in range(330, 361, 3)])
