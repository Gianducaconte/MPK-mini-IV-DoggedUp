"""Draw the DoggedUp control layout (docs/img/layout.png): a plain schematic of the MPK mini IV's top panel with this
firmware's functions on it. Everything is drawn here from rectangles and circles; no product photo or render is used.

  python3 firmware/design/layout.py [OUT.png] [HOME_SCREEN.png]

HOME_SCREEN defaults to firmware/build/shots/01-home-playing.png (make shots); without it the screen stays blank.
Type: Barlow (SIL OFL 1.1), from the fonts installed on this computer (~/Library/Fonts). """
import os
import sys
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, '..', '..', 'docs', 'img', 'layout.png')
SCREEN = sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, '..', 'build', 'shots', '01-home-playing.png')
FONTS = os.path.expanduser('~/Library/Fonts')
F = lambda size, face='BarlowCondensed-SemiBold': ImageFont.truetype(os.path.join(FONTS, face + '.ttf'), size)

INK, RED, BLUE, GREY = (28, 22, 20), (200, 30, 30), (30, 85, 200), (130, 124, 120)
PANEL, EDGE, FACE, FACE_TXT = (250, 248, 246), (178, 172, 168), (44, 38, 38), (255, 255, 255)
ORANGE, DARK_ORANGE = (255, 172, 88), (70, 22, 0)

S, OX, OY = 1.2, 145 - 77 * 1.2, 300 - 96 * 1.2      # panel coordinates (measured on the unit, in px) -> canvas
W, H = 2400, 2230
im = Image.new('RGB', (W, H), (255, 255, 255))
d = ImageDraw.Draw(im)
P = lambda x, y: (OX + x * S, OY + y * S)
R = lambda x0, y0, x1, y1: [*P(x0, y0), *P(x1, y1)]


def text(x, y, s, size, fill=INK, face='BarlowCondensed-SemiBold', anchor='mm'):
    d.text(P(x, y), s, font=F(size, face), fill=fill, anchor=anchor)


def button(box, label, size=22, fill=FACE):
    d.rounded_rectangle(R(*box), radius=7, fill=fill, outline=(20, 16, 16), width=2)
    x0, y0, x1, y1 = box
    lines = label.split('\n')
    for i, ln in enumerate(lines):
        text((x0 + x1) / 2, (y0 + y1) / 2 + (i - (len(lines) - 1) / 2) * 17, ln, size, FACE_TXT)


# ---------------------------------------------------------------- title and legend
d.text((60, 48), 'MPK mini IV DoggedUp', font=F(84, 'Barlow-Bold'), fill=INK)
d.text((62, 150), 'Pimped-up firmware for the Akai MPK mini IV: a live performance machine for modular, with clock in and out',
       font=F(34, 'Barlow-Regular'), fill=GREY)
x = 62
for label, colour in [('Black = press or turn', INK), ('Red = with SHIFT', RED), ('Blue = while holding (+)', BLUE)]:
    d.text((x, 214), label, font=F(34, 'Barlow-SemiBold'), fill=colour)
    x += d.textlength(label, font=F(34, 'Barlow-SemiBold')) + 60
d.text((W - 60, 222), 'build 0.17', font=F(28, 'Barlow-Regular'), fill=GREY, anchor='ra')

# ---------------------------------------------------------------- body
d.rounded_rectangle(R(77, 96, 1835, 1068), radius=22, fill=PANEL, outline=EDGE, width=3)
for x0, y0, x1, y1 in [(428, 108, 428, 545), (1025, 108, 1025, 545), (1262, 108, 1262, 545)]:
    d.line(R(x0, y0, x1, y1), fill=(222, 216, 212), width=3)

# wheels and octave
for x0, label, sub, red in [(162, 'PITCH BEND', '', ''), (313, 'MOD WHEEL', 'CC 1 · an effect · off', 'SHIFT: pick its effect')]:
    d.rounded_rectangle(R(x0, 180, x0 + 63, 400), radius=10, fill=(205, 200, 196), outline=(120, 114, 110), width=2)
    for k in range(12):
        yy = 200 + k * 16
        d.line(R(x0 + 8, yy, x0 + 55, yy), fill=(150, 144, 140), width=2)
    text(x0 + 31, 122, label, 22)
    if sub: text(x0 + 31, 144, sub, 17, GREY)
    if red: text(x0 + 31, 164, red, 17, RED)
button((162, 455, 248, 510), 'OCT −')
button((290, 455, 376, 510), 'OCT +')
text(205, 528, 'TRACK SETUP', 19, RED)
text(334, 528, 'SAVE PATTERN', 19, RED)
text(269, 430, 'both: octaves reset, panic', 17, GREY)

# pads: 1-4 bottom row, 5-8 top row
cols = [(455, 575), (597, 715), (737, 857), (878, 998)]
for i, (x0, x1) in enumerate(cols):
    for row, (y0, y1) in enumerate([(137, 255), (278, 396)]):
        n = i + 5 if row == 0 else i + 1
        d.rounded_rectangle(R(x0, y0, x1, y1), radius=10, fill=(58, 52, 52), outline=ORANGE, width=3)
        text((x0 + x1) / 2, (y0 + y1) / 2 - 10, f'CHORD {n}', 24, FACE_TXT)
        text((x0 + x1) / 2, (y0 + y1) / 2 + 16, f'bank B: {n + 8}', 17, (200, 194, 190))
        text((x0 + x1) / 2, 117 if row == 0 else 414, f'PATTERN {n} / {n + 8}', 19, RED)
text(726, 436, 'SHIFT + the current pattern\'s pad: reload its saved copy', 17, RED)
for (x0, x1), main, red in zip([(476, 560), (580, 664), (684, 768), (788, 872), (892, 976)],
                               ['ARP', 'LATCH', 'NOTE\nREPEAT', 'TAP\nTEMPO', 'BANK\nA/B'],
                               ['ARP PAGE', 'FULL LEVEL', 'REPEAT RATE', 'METRONOME', '']):
    button((x0, 455, x1, 510), main, 20)
    if red: text((x0 + x1) / 2, 528, red, 19, RED)

# screen, encoder, track buttons
d.rounded_rectangle(R(1080, 148, 1208, 220), radius=6, fill=(20, 16, 16))
if os.path.exists(SCREEN):
    scr = Image.open(SCREEN).convert('RGB')
    w, h = int(114 * S), int(57 * S)
    im.paste(scr.resize((w, h), Image.LANCZOS), tuple(int(v) for v in P(1087, 155)))
else:
    d.rectangle(R(1087, 155, 1201, 212), fill=ORANGE)
d.ellipse(R(1098, 234, 1190, 326), fill=(70, 64, 64), outline=(20, 16, 16), width=3)
text(1144, 272, 'TURN: SCALE', 16, FACE_TXT)
text(1144, 290, 'PUSH: MENU', 16, FACE_TXT)
text(1144, 360, '‹  TRACK  ›', 22)
button((1050, 380, 1134, 433), '−', 30)
button((1154, 380, 1238, 433), '+', 30)
text(1196, 445, 'DUPLICATE', 17, RED)
button((1050, 455, 1134, 510), 'SHIFT', 20, (90, 30, 10))
button((1154, 455, 1238, 510), 'PLUGIN', 20)
text(1196, 528, 'COPY / PASTE TRACK', 18, RED)

# knobs
for i, xk in enumerate([1337, 1478, 1620, 1762]):
    for row, yk in enumerate([195, 357]):
        d.ellipse(R(xk - 40, yk - 40, xk + 40, yk + 40), fill=(70, 64, 64), outline=ORANGE, width=4)
        d.line(R(xk, yk - 34, xk, yk - 14), fill=FACE_TXT, width=4)
        text(xk, yk + 54 - 6 * row, f'K{i + 1 + 4 * row}', 22)

# transport
for (x0, x1), main, red in zip([(1298, 1384), (1402, 1488), (1506, 1592), (1610, 1696), (1714, 1800)],
                               ['UNDO', 'LOOP\nclear track', 'PLAY', 'RECORD', '(+)\ngenerate'],
                               ['REDO', 'RESET PATTERN', 'CONTINUE', '(quantize)', 'MUTATE TRACK']):
    button((x0, 455, x1, 510), main, 20, (150, 20, 20) if main == 'RECORD' else FACE)
    text((x0 + x1) / 2, 528, red, 18, RED)
text(1549, 438, 'RECORD: stopped = arm, playing = overdub', 16, GREY)
text(1757, 437, 'hold: generator page', 16, BLUE)

# keys and the SHIFT + key band
whites = 15
kw = (1745 - 162) / whites
d.rectangle(R(162, 600, 1745, 1050), fill=(252, 252, 252), outline=(150, 144, 140), width=2)
for k in range(1, whites):
    d.line(R(162 + k * kw, 600, 162 + k * kw, 1050), fill=(150, 144, 140), width=2)
for wi in [0, 1, 3, 4, 5, 7, 8, 10, 11, 12]:
    xc = 162 + (wi + 1) * kw
    d.rectangle(R(xc - 27, 600, xc + 27, 880), fill=(34, 30, 30))
band = ['1/4', '1/4T', '1/8', '1/8T', '1/16', '1/16T', '1/32', '1/32T', 'UP', 'DOWN', 'EXCL', 'INCL', 'ORDER', 'RAND',
        'CHORD', 'OCT 1', 'OCT 2', 'OCT 3', 'OCT 4', 'SWING', 'PATTERN\nVIEW (hold)', 'EDIT\nPAGE', 'MUTATE\nALL',
        'PRINT FX\n(later)', 'CLOCK\nSOURCE']
bx = [199, 260, 322, 383, 444, 513, 573, 633, 692, 751, 810, 869, 939, 1001, 1062, 1124, 1185, 1255, 1314, 1374, 1433,
      1492, 1551, 1610, 1697]
for x, label in zip(bx, band):
    lines = label.split('\n')
    for j, ln in enumerate(lines):
        text(x, 572 + j * 15 - (len(lines) - 1) * 7, ln, 15 if len(lines) > 1 else 16, RED)
text(456, 552, 'arp rate', 15, GREY)
text(850, 552, 'arp mode (press again: the other set)', 15, GREY)
text(1218, 552, 'arp octaves', 15, GREY)
d.rounded_rectangle(R(640, 940, 1270, 982), radius=8, fill=(255, 255, 255), outline=(210, 204, 200), width=2)
text(955, 961, 'KEYS: chromatic, white keys in scale, or every key in scale (menu)', 24, GREY)

# ---------------------------------------------------------------- knob table
y0 = 1530
d.text((60, y0), 'KNOBS', font=F(40, 'Barlow-Bold'), fill=INK)
d.text((220, y0 + 10), 'same places as on the panel', font=F(28, 'Barlow-Regular'), fill=GREY)
knobs = [('K1', 'Key', 'Pitch drift', 'Voices'), ('K2', 'Scale or style', 'Scale shift', 'Note length'),
         ('K3', 'Chord voicing', 'Echo', 'Density'), ('K4', 'Octaver', 'Strum', 'Register'),
         ('K5', 'Track MIDI channel', 'Trance gate', 'Rhythm'), ('K6', 'Shadow harmony', 'Ratchet', 'Mutate amount'),
         ('K7', 'Pattern bars', 'Track bars', 'Bars'), ('K8', 'Tempo', 'Loop speed', 'Evolve rate')]
bw, bh, gap = 555, 158, 20
for i, (k, a, b, c) in enumerate(knobs):
    x0 = 60 + (i % 4) * (bw + gap)
    yy = y0 + 70 + (i // 4) * (bh + gap)
    d.rounded_rectangle([x0, yy, x0 + bw, yy + bh], radius=12, outline=(210, 204, 200), width=3, fill=(255, 255, 255))
    d.text((x0 + 22, yy + 14), k, font=F(34, 'Barlow-Bold'), fill=INK)
    d.text((x0 + 90, yy + 16), a, font=F(32, 'Barlow-SemiBold'), fill=INK)
    d.text((x0 + 90, yy + 62), b, font=F(30, 'Barlow-Medium'), fill=RED)
    d.text((x0 + 90, yy + 104), c, font=F(30, 'Barlow-Medium'), fill=BLUE)
yy = y0 + 70 + 2 * (bh + gap) + 14
for line, colour in [('Tap (+) = generate a part on the current track. Hold (+): the knobs set its generator, pad 1 = evolve on / off, pad 2 = accent.', BLUE),
                     ('SHIFT + ARP: the knobs follow their printed arp labels (division, swing, mode, oct, latch, sync, gate, BPM).', INK),
                     ('SHIFT + EDIT key: the edit page, all 16 tracks: pitch, velocity, length, swing, grid, loose, thin, nudge.', INK),
                     ('Mod wheel: SHIFT + wheel picks CC 1, strum (a pick over the held chord), octaver, echo, ratchet, gate, drift,', RED),
                     ('shift, harmony, stutter, speed, bloom or off. Let go of SHIFT: the wheel plays that effect on the current track.', RED)]:
    d.text((60, yy), line, font=F(28, 'Barlow-Regular'), fill=colour)
    yy += 42

im.save(OUT, optimize=True)
print(OUT, im.size)
