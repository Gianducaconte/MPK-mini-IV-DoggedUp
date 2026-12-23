# MPK mini IV DoggedUp

**Pimped-up firmware for the Akai MPK mini IV.** It turns the little keyboard into a live performance machine for a
modular rig: 16 tracks on 16 MIDI channels, a looper with patterns, chord pads in 103 styles, generative parts that
keep evolving, MIDI effects on the mod wheel, and an **analog clock in and out** added through the keyboard's internal
debug header.

![The DoggedUp control layout](docs/img/layout.png)

| | | |
|---|---|---|
| ![Home screen](docs/img/screens/home-playing.png) | ![Bloom on the mod wheel](docs/img/screens/fx-bloom.gif) | ![The mod wheel as a pick](docs/img/screens/fx-strum-pick.gif) |
| ![Pattern view, tracks of their own length](docs/img/screens/pattern-view-own-bars.png) | ![Edit page](docs/img/screens/edit-page.png) | ![Generator page](docs/img/screens/generator.png) |

## What it does

**Play.** Keys on a normal keyboard or locked to the scale. 16 chord pads (8 pads × 2 banks) that always fit the key:
35 scales, 103 styles from pop to jazz to cinematic, six voicings, and a second bank of richer chords. Pads glow by the
chord's job: home, away, tension.

**Loop.** 16 patterns of 16 tracks, each track on its own MIDI channel. Record and overdub, undo and redo, clear a
track or reset the pattern. Patterns switch on the bar. Give a track its own length and it repeats inside the pattern:
a 2-bar bass under a 16-bar chord line.

**Generate.** One tap on (+) writes a new part on the current track (chords and melody, a mono line or poly), on a
Euclidean, straight or syncopated rhythm. Mutate varies it; Evolve keeps varying it every few loops while you play.

**Shape.** Octaver, shadow harmony, pitch drift, scale shift, a spiral echo, strum, trance gate, ratchet, stutter and
half or double speed, each drawn as a small moving picture on the screen. The mod wheel can play any one of them on the
track you are on, become a guitar pick over the chord held on the pads, or **bloom** each note into a flower of
octaves, fifths and sparkles.

**Edit.** One page changes every track at once: pitch, velocity, length, swing, grid, loose, thin and nudge, with
one UNDO to take it all back.

**Keep.** The 16 patterns live in the keyboard and save themselves; SHIFT + OCT + saves a version you can always
reload mid-set. Whole sets go to your computer and back over USB.

## Made for modular

- **Clock in jack.** A clock from your modular (1, 2, 4 or 24 PPQN) leads the tempo: loops, arp, echoes and gates all
  follow it.
- **Clock out jack.** 3.3 V pulses at 1, 2, 4 or 24 PPQN drive your sequencers and dividers, from DoggedUp's tempo,
  from the computer's MIDI clock or from the clock in jack.
- **Clock converter.** An analog clock in can go out again as MIDI clock over USB and DIN.
- **16 voices.** Each track has its own MIDI channel on USB and on the 5-pin DIN out. Point them at a MIDI-to-CV module
  and one keyboard plays bass, chords, lead and drums on separate voices.

The two clock jacks need a small mod: two 3.5 mm jacks wired to the TE1 header next to the main chip, with a few
resistors and diodes to protect it. How to build it: [docs/CLOCK-MOD.md](docs/CLOCK-MOD.md). Everything else works on
an unmodified keyboard.

## Documentation

| | |
|---|---|
| [Manual](docs/MANUAL.md) | Every control, page and setting |
| [Installing and updating](docs/FLASHING.md) | Build, flash, back up, go back to Akai's firmware |
| [The clock mod](docs/CLOCK-MOD.md) | The TE1 header, the circuit, building and testing it |
| [How it's built](docs/ARCHITECTURE.md) | Code layout, flash map, storage, tests, contributing |
| [Tools](tools/README.md) | The flasher, backup and pattern-set tools in detail |
| [Changelog](CHANGELOG.md) | What changed in each build |

## Getting started

You need the keyboard, this repository and Python 3.11 with `pip3 install hidapi mido python-rtmidi`. Download
`doggedup-0.17-app.bin` from the [latest release](https://github.com/Gianducaconte/MPK-mini-IV-DoggedUp/releases/latest)
(or build it yourself with the Arm GCC toolchain: `cd firmware && make`).

```bash
python3 tools/get_stock_firmware.py      # once: Akai's stock image, read from Akai's public installer
python3 tools/mpk_backup.py              # with Akai's firmware running: back up your programs
mkdir -p firmware/build                  # DoggedUp + Akai's bootloader = the image the keyboard takes
python3 tools/mkimage.py ~/Downloads/doggedup-0.17-app.bin firmware/build/doggedup_full.bin --version 00.17
```

Unplug the keyboard, hold **SHIFT + UNDO** and plug it back in, then:

```bash
python3 tools/mpk_flash.py flash firmware/build/doggedup_full.bin --write
```

The full steps, updating without losing your patterns, and the way back to Akai's firmware are in
[docs/FLASHING.md](docs/FLASHING.md). Akai's bootloader is never written, so you can always go back.

## Status

**Build 0.17, the latest release: playable, used on one keyboard.** Every release is tried on the author's MPK mini IV
first. The source here is build 0.18, tested on the computer but not yet on a keyboard. The controls may still change
between builds. Coming later: quantize (SHIFT + RECORD) and printing the effects into the notes (SHIFT + FREEZE key).
DoggedUp uses about 109 KiB of the 120 KiB of flash set aside for the app.

## Credits

- The IV's pin map, display start-up sequence and update protocol come from
  [open-mpk4](https://github.com/giusmarci/open-mpk4) by giusmarci (MIT), which this project uses as a hardware
  reference. The Bloom effect follows open-mpk4's.
- The music engine (scales, styles, arp, looper, effects, generator) is shared with
  [OPENMPK3](https://github.com/Gianducaconte/OPENMPK3), the same author's firmware for the MPK mini mk3.
- [TinyUSB](https://github.com/hathach/tinyusb) (MIT), ArteryTek AT32F402/405 headers (BSD 3-Clause), Arm CMSIS
  (Apache 2.0). Versions in [firmware/lib/README.md](firmware/lib/README.md).
- Screen type: [Barlow](https://github.com/jpt/barlow) by The Barlow Project Authors (SIL Open Font License 1.1),
  rendered into `firmware/src/fonts.c`; the licence is in [firmware/src/OFL-Barlow.txt](firmware/src/OFL-Barlow.txt).

## Disclaimer

Not affiliated with or endorsed by Akai Professional or inMusic Brands. "Akai Professional" and "MPK mini" are their
trademarks, used here only to name the hardware this firmware runs on. No Akai firmware is included in this repository.
Installing third-party firmware, and opening the keyboard for the clock mod, is at your own risk.

## License

MIT, see [LICENSE](LICENSE). Third-party code in `firmware/lib/` and the Barlow fonts keep their own licences.
