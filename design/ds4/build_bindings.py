"""Puts the traced DualShock 4 (ds4_frag.svg, photo coordinates) into Bindings.dc.html:
replaces the controller diagram block and the chip data in the script."""
import sys
import os

frag_path, board = sys.argv[1], sys.argv[2]
frag = open(frag_path).read()
src = open(board, encoding='utf-8').read()

W, H = 1436, 600
S = 0.655
CX = 748.5
X = lambda x: 718 + (x - CX) * S
Y = lambda y: 2 + (y - 296) * S
mx = lambda x: 2 * CX - x
r = lambda v: round(v, 1)

L_END, R_END = 234, 1202
leaders = []   # (x1, y1, x2, y2, highlight)
left = []      # (label, keys, chip_y)
right = []

def lead(side, label, keys, ax, ay, cy, hi=False):
    x2 = L_END if side == 'L' else R_END
    leaders.append((r(X(ax)), r(Y(ay)), x2, cy, hi))
    (left if side == 'L' else right).append((label, keys, cy))

lead('L', 'L2', 'Mouse 2', 300, 302, 20)
lead('L', 'L1', 'Q', 262, 330, 70)
lead('L', 'D-pad', 'Arrows · Wheel', 201, 566, 179)
lead('L', 'Left stick', 'W A S D', 396, 764, 320)
lead('L', 'L3', 'Shift', 434, 856, 400)
lead('R', 'R2', 'Mouse 1', mx(300), 302, 20)
lead('R', 'R1', 'F', mx(262), 330, 70)
lead('R', 'Triangle', 'E', 1238, 460, 116)
lead('R', 'Circle', 'Ctrl', 1343, 566, 179)
lead('R', 'Square', 'R', 1120, 599, 246)
lead('R', 'Cross', 'Space', 1238, 672, 306, True)
lead('R', 'Right stick', 'Mouse', 1101, 764, 370)
lead('R', 'R3', 'Mouse 3', 1063, 856, 430)
ps = (r(X(CX)), r(Y(799)), 435)

g = []
g.append('<div style="position: relative; width: %dpx; height: %dpx; margin: 0 auto; flex-shrink: 0">' % (W, H))
g.append('  <svg width="%d" height="%d" viewBox="0 0 %d %d" role="img" aria-label="DualShock 4 with each button\'s keyboard or mouse binding" style="position: absolute; left: 0; top: 0">' % (W, H, W, H))
g.append('    <g transform="translate(%s %s) scale(%s)">' % (r(718 - CX * S), r(2 - 296 * S), S))
g.append(frag)
g.append('    </g>')
lines = [l for l in leaders] + [(ps[0], ps[1], ps[0], ps[2], False)]
g.append('    <g fill="none" stroke-linecap="round">')
for (x1, y1, x2, y2, hi) in lines:
    g.append('      <path d="M%s %s L%s %s" stroke="#0D1117" stroke-width="5" stroke-opacity="0.85"></path>' % (x1, y1, x2, y2))
    g.append('      <path d="M%s %s L%s %s" stroke="%s" stroke-width="%s"></path>' % (x1, y1, x2, y2, '#5CC8F5' if hi else '#7E8B98', 2 if hi else 1.6))
g.append('    </g>')
g.append('    <g stroke="#0D1117" stroke-width="2">')
for (x1, y1, x2, y2, hi) in lines:
    g.append('      <circle cx="%s" cy="%s" r="4.5" fill="%s"></circle>' % (x1, y1, '#5CC8F5' if hi else '#C9D2DB'))
g.append('    </g>')
g.append('  </svg>')
g.append('''  <sc-for list="{{leftChips}}" as="c" hint-placeholder-count="5">
    <div style="position: absolute; left: 0; top: {{c.top}}px; width: 228px; height: 40px; display: flex; align-items: center; justify-content: flex-end; gap: 10px">
      <span style="font-size: 16px; font-weight: 600; color: #9AA7B4">{{c.label}}</span>
      <span style="font: 600 17px 'JetBrains Mono', monospace; padding: 6px 12px; background: #1F2630; border: 1px solid #3A4656; border-bottom-width: 3px; border-radius: 9px; white-space: nowrap">{{c.keys}}</span>
    </div>
  </sc-for>
  <sc-for list="{{rightChips}}" as="c" hint-placeholder-count="8">
    <div style="position: absolute; left: 1208px; top: {{c.top}}px; width: 228px; height: 40px; display: flex; align-items: center; gap: 10px">
      <span style="font-size: 16px; font-weight: 600; color: {{c.labelColor}}">{{c.label}}</span>
      <span style="font: 600 17px 'JetBrains Mono', monospace; padding: 6px 12px; background: {{c.capFill}}; border: 1px solid {{c.capLine}}; border-bottom-width: 3px; border-radius: 9px; white-space: nowrap">{{c.keys}}</span>
    </div>
  </sc-for>''')

def onpad(cx, top, width, html):
    g.append('  <div style="position: absolute; left: %spx; top: %spx; width: %spx; display: flex; flex-direction: column; align-items: center; gap: 5px">%s</div>'
             % (r(cx - width / 2), top, width, html))

share_x, opt_x = X(463), X(mx(463))
onpad(share_x, 35, 60, '<span style="font: 600 13px \'JetBrains Mono\', monospace; padding: 3px 7px; background: #161B22; border: 1px dashed #4A5768; border-radius: 6px; color: #8C98A6">none</span>')
onpad(opt_x, 35, 64, '<span style="font: 600 13px \'JetBrains Mono\', monospace; padding: 3px 7px; background: #1F2630; border: 1px solid #3A4656; border-bottom-width: 2px; border-radius: 6px">Enter</span>')
t0, t1 = X(519), X(mx(519))
third = (t1 - t0) / 3
onpad(t0 + third / 2, 98, 96, '<span style="font-size: 13px; font-weight: 600; color: #9AA7B4">Select</span><span style="font: 600 14px \'JetBrains Mono\', monospace; padding: 4px 6px; background: #1F2630; border: 1px solid #3A4656; border-bottom-width: 2px; border-radius: 7px">Backspace</span>')
onpad(t1 - third / 2, 98, 96, '<span style="font-size: 13px; font-weight: 600; color: #9AA7B4">Start</span><span style="font: 600 14px \'JetBrains Mono\', monospace; padding: 4px 8px; background: #1F2630; border: 1px solid #3A4656; border-bottom-width: 2px; border-radius: 7px">Tab</span>')
g.append('  <div style="position: absolute; left: %spx; top: %spx; width: 160px; height: 40px; display: flex; align-items: center; justify-content: center; gap: 10px">' % (r(ps[0] - 80), ps[2]))
g.append('    <span style="font-size: 16px; font-weight: 600; color: #9AA7B4">PS</span>')
g.append('    <span style="font: 600 17px \'JetBrains Mono\', monospace; padding: 6px 12px; background: #1F2630; border: 1px solid #3A4656; border-bottom-width: 3px; border-radius: 9px">Home</span>')
g.append('  </div>')
g.append('</div>')
block = '\n'.join('    ' + line if line else line for line in '\n'.join(g).split('\n'))

start = src.index('    <div style="position: relative; width: 1240px')
end = src.index('    <section aria-label="Selected button"')
src = src[:start] + block.lstrip() .join(['    ', '']) + '\n\n' + src[end:]

js_left = ',\n      '.join("['%s', '%s', %d]" % l for l in left)
js_right = ',\n      '.join("['%s', '%s', %d]" % l for l in right)
s0 = src.index('    const left = [')
s1 = src.index('    const tint = ')
src = src[:s0] + '    const left = [\n      %s\n    ];\n    const right = [\n      %s\n    ];\n' % (js_left, js_right) + src[s1:]

tmp = board + '.tmp'
open(tmp, 'w', encoding='utf-8', newline='\n').write(src)
os.replace(tmp, board)
print('ok', len(src))
