"""Builds the DualShock 4 vector (photo coordinates, 1500x1500 reference) from the traced outline
and the measured feature positions; writes ds4_frag.svg and preview.html."""
import sys

d = sys.argv[1]
outline = open(d + '/outline.txt').read().strip()
CX = 748.5


def mx(x):
    return round(2 * CX - x, 1)


LW, RW = (305, 566), (1192, 566)   # wells (left measured, right mirrored)
LS, RS = (526, 764), (971, 764)    # sticks
P = []
a = P.append

a('<defs>')
a('<clipPath id="ds4Body"><path d="%s"></path></clipPath>' % outline)
a('<linearGradient id="ds4BodyG" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#343B46"></stop>'
  '<stop offset="0.45" stop-color="#252B33"></stop><stop offset="1" stop-color="#171B20"></stop></linearGradient>')
a('<radialGradient id="ds4BodyHi" cx="0.5" cy="0.18" r="0.62"><stop offset="0" stop-color="#FFFFFF" stop-opacity="0.09"></stop>'
  '<stop offset="1" stop-color="#FFFFFF" stop-opacity="0"></stop></radialGradient>')
a('<linearGradient id="ds4Edge" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#58616F"></stop>'
  '<stop offset="0.5" stop-color="#2E343D"></stop><stop offset="1" stop-color="#1A1E23"></stop></linearGradient>')
a('<linearGradient id="ds4Cap" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#2D333B"></stop>'
  '<stop offset="1" stop-color="#1E2228"></stop></linearGradient>')
a('<linearGradient id="ds4Bumper" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#4A5260"></stop>'
  '<stop offset="1" stop-color="#262B33"></stop></linearGradient>')
a('<radialGradient id="ds4Well" cx="0.5" cy="0.42" r="0.6"><stop offset="0" stop-color="#0B0D10"></stop>'
  '<stop offset="1" stop-color="#060708"></stop></radialGradient>')
a('<linearGradient id="ds4WellRim" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#1A1E24"></stop>'
  '<stop offset="1" stop-color="#4A525F"></stop></linearGradient>')
a('<radialGradient id="ds4Btn" cx="0.42" cy="0.32" r="0.75"><stop offset="0" stop-color="#363D47"></stop>'
  '<stop offset="0.6" stop-color="#1F242B"></stop><stop offset="1" stop-color="#121519"></stop></radialGradient>')
a('<linearGradient id="ds4Dpad" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#3A414C"></stop>'
  '<stop offset="1" stop-color="#1D2127"></stop></linearGradient>')
a('<linearGradient id="ds4Collar" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#4A525E"></stop>'
  '<stop offset="1" stop-color="#262B32"></stop></linearGradient>')
a('<radialGradient id="ds4StickCap" cx="0.45" cy="0.38" r="0.7"><stop offset="0" stop-color="#3A414B"></stop>'
  '<stop offset="1" stop-color="#1B1F25"></stop></radialGradient>')
a('<linearGradient id="ds4Dish" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#16191E"></stop>'
  '<stop offset="1" stop-color="#2F353E"></stop></linearGradient>')
a('<linearGradient id="ds4Bezel" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#5A6371"></stop>'
  '<stop offset="1" stop-color="#2B3038"></stop></linearGradient>')
a('<linearGradient id="ds4Pad" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#1D2127"></stop>'
  '<stop offset="1" stop-color="#121418"></stop></linearGradient>')
a('<pattern id="ds4Dots" width="11" height="11" patternUnits="userSpaceOnUse">'
  '<circle cx="5.5" cy="5.5" r="1.3" fill="#2C323A"></circle></pattern>')
a('<filter id="ds4Shadow" x="-10%" y="-10%" width="120%" height="130%">'
  '<feDropShadow dx="0" dy="22" stdDeviation="24" flood-color="#000000" flood-opacity="0.6"></feDropShadow></filter>')
a('</defs>')

# body, highlight, bumpers, grip caps (clipped to the body), edge
a('<path d="%s" fill="url(#ds4BodyG)" filter="url(#ds4Shadow)"></path>' % outline)
a('<g clip-path="url(#ds4Body)">')
a('<rect x="0" y="280" width="1500" height="960" fill="url(#ds4BodyHi)"></rect>')
for f in ((lambda x: x), mx):
    a('<path d="M%s 352 C%s 316 %s 300 %s 300 C%s 300 %s 314 %s 352 Z" fill="url(#ds4Bumper)"></path>'
      % (f(212), f(224), f(262), f(320), f(380), f(418), f(434)))
a('<path d="M218 350 C300 341 360 341 430 350 M%s 350 C%s 341 %s 341 %s 350" fill="none" stroke="#14171B" stroke-width="4"></path>'
  % (mx(218), mx(300), mx(360), mx(430)))
for f in ((lambda x: x), mx):
    a('<path d="M%s 1040 C%s 1094 %s 1114 %s 1060 L%s 1240 L%s 1240 Z" fill="url(#ds4Cap)"></path>'
      % (f(40), f(120), f(250), f(356), f(356), f(10)))
a('<path d="M40 1040 C120 1094 250 1114 356 1060 M%s 1040 C%s 1094 %s 1114 %s 1060" fill="none" stroke="#3E4551" stroke-width="3"></path>'
  % (mx(40), mx(120), mx(250), mx(356)))
a('</g>')
a('<path d="%s" fill="none" stroke="url(#ds4Edge)" stroke-width="4"></path>' % outline)

# wells
for (x, y) in (LW, RW):
    a('<circle cx="%s" cy="%s" r="167" fill="url(#ds4Well)"></circle>' % (x, y))
    a('<circle cx="%s" cy="%s" r="168" fill="none" stroke="url(#ds4WellRim)" stroke-width="6"></circle>' % (x, y))
    a('<circle cx="%s" cy="%s" r="160" fill="none" stroke="#000000" stroke-opacity="0.45" stroke-width="10"></circle>' % (x, y))

# d-pad: four arms with pointed inner ends, and the little arrows around it
x0, y0 = LW
arm = 'M-28 -92 Q-28 -104 -16 -104 L16 -104 Q28 -104 28 -92 L28 -46 L0 -20 L-28 -46 Z'
for rot in (0, 90, 180, 270):
    a('<path d="%s" transform="translate(%s %s) rotate(%s)" fill="url(#ds4Dpad)" stroke="#434A56" stroke-width="2.5" stroke-linejoin="round"></path>'
      % (arm, x0, y0, rot))
    a('<path d="M0 -142 L9 -129 L-9 -129 Z" transform="translate(%s %s) rotate(%s)" fill="#3E4550"></path>' % (x0, y0, rot))

# face buttons, in-game colours
xw, yw = RW
tri, cir, crs, sq = (xw, yw - 106), (xw + 105, yw), (xw, yw + 106), (xw - 105, yw)
a('<circle cx="%s" cy="%s" r="58" fill="none" stroke="#5CC8F5" stroke-width="5"></circle>' % crs)
for (x, y) in (tri, cir, crs, sq):
    a('<circle cx="%s" cy="%s" r="46" fill="url(#ds4Btn)" stroke="#3A414B" stroke-width="3"></circle>' % (x, y))
x, y = tri
a('<path d="M%s %s L%s %s L%s %s Z" fill="none" stroke="#39C9A6" stroke-width="5.5" stroke-linejoin="round"></path>'
  % (x, y - 21, x + 20, y + 14, x - 20, y + 14))
x, y = cir
a('<circle cx="%s" cy="%s" r="18" fill="none" stroke="#F0656A" stroke-width="5.5"></circle>' % (x, y))
x, y = crs
a('<path d="M%s %s L%s %s M%s %s L%s %s" stroke="#7EA3F0" stroke-width="5.5" stroke-linecap="round"></path>'
  % (x - 16, y - 16, x + 16, y + 16, x + 16, y - 16, x - 16, y + 16))
x, y = sq
a('<rect x="%s" y="%s" width="32" height="32" fill="none" stroke="#E58BCF" stroke-width="5.5"></rect>' % (x - 16, y - 16))

# share / options
for x in (447, round(mx(447) - 32, 1)):
    a('<rect x="%s" y="388" width="32" height="62" rx="16" fill="url(#ds4Btn)" stroke="#434A56" stroke-width="2.5"></rect>' % x)

# touchpad: sloped top face, dotted surface, rim, thirds
a('<path d="M516 346 L%s 346 L%s 404 L516 404 Z" fill="url(#ds4Bezel)"></path>' % (mx(516), mx(516)))
pad = ('M519 402 L%s 402 L%s 566 C%s 591 %s 607 %s 607 L559 607 C535 607 519 591 519 566 Z'
       % (mx(519), mx(519), mx(519), mx(535), mx(559)))
a('<path d="%s" fill="url(#ds4Pad)"></path>' % pad)
a('<path d="%s" fill="url(#ds4Dots)"></path>' % pad)
a('<path d="%s" fill="none" stroke="#454D59" stroke-width="3"></path>' % pad)
a('<path d="M672 414 V596 M%s 414 V596" stroke="#2F3640" stroke-width="2.5" stroke-dasharray="7 9"></path>' % mx(672))

# speaker grille
for (yy, n) in ((650, 6), (664, 7), (678, 6)):
    for i in range(n):
        a('<circle cx="%s" cy="%s" r="4.5" fill="#08090B"></circle>' % (round(CX + (i - (n - 1) / 2) * 15, 1), yy))

# sticks: base, collar, gap, cap, rim, concave dish
for (x, y) in (LS, RS):
    a('<circle cx="%s" cy="%s" r="130" fill="#13161A"></circle>' % (x, y))
    a('<circle cx="%s" cy="%s" r="124" fill="url(#ds4Collar)"></circle>' % (x, y))
    a('<circle cx="%s" cy="%s" r="95" fill="#08090B"></circle>' % (x, y))
    a('<circle cx="%s" cy="%s" r="84" fill="url(#ds4StickCap)"></circle>' % (x, y))
    a('<circle cx="%s" cy="%s" r="80" fill="none" stroke="#4A525D" stroke-width="2.5"></circle>' % (x, y))
    a('<circle cx="%s" cy="%s" r="55" fill="url(#ds4Dish)" stroke="#111418" stroke-width="3"></circle>' % (x, y))

# PS button and the EXT port
a('<circle cx="%s" cy="768" r="31" fill="#0A0C0F"></circle>' % CX)
a('<circle cx="%s" cy="768" r="24" fill="url(#ds4Btn)" stroke="#434A56" stroke-width="2.5"></circle>' % CX)
a('<text x="%s" y="775" text-anchor="middle" fill="#C9D2DB" font-family="Inter, sans-serif" font-size="19" font-weight="700">PS</text>' % CX)
a('<rect x="%s" y="852" width="60" height="10" rx="5" fill="#0A0C0F"></rect>' % (CX - 30))

frag = '\n'.join(P)
open(d + '/ds4_frag.svg', 'w').write(frag)
open(d + '/preview.html', 'w').write(
    '<!doctype html><html><body style="margin:0;background:#0D1117">'
    '<svg width="1500" height="1500" viewBox="0 0 1500 1500">' + frag + '</svg></body></html>')
print('fragment chars', len(frag))
