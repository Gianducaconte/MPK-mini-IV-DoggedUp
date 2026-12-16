# MPK mini IV DoggedUp

Open firmware for the Akai MPK mini IV, from the makers of OPENMPK3 (the mk3 firmware): keys locked to a scale,
chord pads, a looper, MIDI effects and generative ideas, plus an analog clock in/out mod.

**Status: early work.** Build 0.04 is a controls test: every key, pad, knob, wheel, button and LED works and plays
plain MIDI over USB and DIN. The instrument itself (scales, chord pads, looper, generator, clock) comes next.

## Layout
- `firmware/core/`: the hardware-free music engine, shared with OPENMPK3 (scales, styles, arp, looper, effects,
  generate). `cd firmware && make test` runs its unit tests on your computer.
- `firmware/src/`: the IV's hardware layer (`board.c`, `inputs.c`) and, for now, the controls test (`testpage.c`).
- `firmware/lib/`: TinyUSB and Artery's AT32F402/405 register headers (versions and licenses in `firmware/lib/README.md`).
- `tools/`: get Akai's stock image, build a flashable image, flash it, back up the stock programs. See `tools/README.md`.
- `docs/BRINGUP.md`: the first bring-up build, which found the TE1 clock jack pins.

## Credits
- The IV's pin map, display start-up sequence and update protocol are documented in
  [open-mpk4](https://github.com/giusmarci/open-mpk4) by giusmarci (MIT), which this project uses as a hardware reference.
- TinyUSB (MIT), ArteryTek AT32F402/405 headers (BSD 3-Clause), Arm CMSIS (Apache 2.0).

## Disclaimer
Not affiliated with or endorsed by Akai Professional or inMusic Brands. "Akai Professional" and "MPK mini" are their
trademarks, used here only to name the hardware this firmware runs on. No Akai firmware is included in this
repository. Use at your own risk.

## License
MIT, see `LICENSE`.
