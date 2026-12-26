# compare two tags: python t46cmp.py base after
import sys, glob, os
from PIL import Image
a, b = sys.argv[1], sys.argv[2]; bad = 0
for f in sorted(glob.glob('o/t46/%s_*.raw' % a)):
    g = f.replace('/%s_' % a, '/%s_' % b, 1).replace('\\%s_' % a, '\\%s_' % b, 1)
    if not os.path.exists(g): print('MISSING', g); bad += 1; continue
    x, y = open(f, 'rb').read(), open(g, 'rb').read()
    d = [i // 3 for i in range(0, len(x), 3) if x[i:i+3] != y[i:i+3]]
    if d:
        bad += 1
        xs = [p % 480 for p in d]; ys = [p // 480 for p in d]
        print('DIFF %-40s %6d px  box x%d..%d y%d..%d' % (os.path.basename(f)[len(a)+1:], len(d), min(xs), max(xs), min(ys), max(ys)))
        im = Image.new('RGB', (960, 272)); im.paste(Image.frombytes('RGB', (480, 272), x), (0, 0)); im.paste(Image.frombytes('RGB', (480, 272), y), (480, 0))
        im.save('o/t46/diff_%s' % os.path.basename(f).replace('.raw', '.png'))
print('compared, differing shots:', bad)
