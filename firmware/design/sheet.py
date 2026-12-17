#!/usr/bin/env python3
"""Enlarge the frames design/shots.c wrote (160 x 80 PPM) to PNGs, pixel for pixel, and lay them out on one sheet;
   the films in frames/ become GIFs.
   python3 design/sheet.py FOLDER          (make -C firmware shots does both steps)"""
import glob, os, sys
from PIL import Image, ImageDraw

SCALE, PAD, COLS = 4, 24, 3
folder = sys.argv[1]
frames = sorted(glob.glob(os.path.join(folder, '*.ppm')))
big = []
for f in frames:
    im = Image.open(f).convert('RGB').resize((160 * SCALE, 80 * SCALE), Image.NEAREST)
    out = f[:-4] + '.png'
    im.save(out)
    big.append((os.path.basename(f)[:-4], im))
rows = (len(big) + COLS - 1) // COLS
W, H = 160 * SCALE, 80 * SCALE
sheet = Image.new('RGB', (COLS * (W + PAD) + PAD, rows * (H + PAD + 18) + PAD), (28, 24, 22))
d = ImageDraw.Draw(sheet)
for i, (name, im) in enumerate(big):
    x, y = PAD + (i % COLS) * (W + PAD), PAD + (i // COLS) * (H + PAD + 18)
    d.text((x, y), name, fill=(200, 190, 180))
    sheet.paste(im, (x, y + 16))
sheet.save(os.path.join(folder, 'sheet.png'))
print(f'{len(big)} screens -> {os.path.join(folder, "sheet.png")}')

# films: frames/NAME-000.ppm ... -> NAME.gif, 3x, 40 ms a frame (as the keyboard draws)
films = {}
for f in sorted(glob.glob(os.path.join(folder, 'frames', '*.ppm'))):
    films.setdefault(os.path.basename(f).rsplit('-', 1)[0], []).append(f)
for name, fs in films.items():
    ims = [Image.open(f).convert('RGB').resize((160 * 3, 80 * 3), Image.NEAREST) for f in fs]
    ims[0].save(os.path.join(folder, name + '.gif'), save_all=True, append_images=ims[1:], duration=40, loop=0)
if films: print(f'{len(films)} films -> {folder}/*.gif')
