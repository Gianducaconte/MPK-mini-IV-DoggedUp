# MPK mini IV DoggedUp

Open firmware for the Akai MPK mini IV, from the makers of OPENMPK3 (the mk3 firmware): keys locked to a scale,
chord pads, a looper, MIDI effects and generative ideas, plus an analog clock in/out mod.

**Status: early work, playable.** Build 0.17: keys and 16 chord pads in a key and scale or style, 16 tracks each on its
own MIDI channel, arp, note repeat, MIDI effects (one of them on the mod wheel, which can also strum the chord held on
the pads like a pick, or bloom it), a looper with generate / mutate / evolve per track and an edit page over all its
tracks, the clock in/out jacks of the TE1 mod, and 16 patterns saved in flash, kept as sets on the computer over USB.
The screen is orange with smooth type and shows each effect as a small moving picture.
The control mapping may still change.

## Layout
- `firmware/core/`: the hardware-free music engine, shared with OPENMPK3 (scales, styles, arp, looper, effects,
  generate). `cd firmware && make test` runs its unit tests on your computer, and the storage tests on a simulated
  flash with thousands of power cuts.
- `firmware/src/`: the IV's hardware layer (`board.c`, `inputs.c`, `flash.c`), the instrument (`app.c`), the screen
  (`ui.c`, with the Barlow fonts in `fonts.c`), the storage (`store.c`, `project.c`) and the backup of the set over USB
  (`backup.c`). `make shots` draws every screen on your computer into `firmware/build/shots/`. `firmware/extras/` keeps the
  controls test and the TE1 pin finder from the bring-up.
- `firmware/lib/`: TinyUSB and Artery's AT32F402/405 register headers (versions and licenses in `firmware/lib/README.md`).
- `tools/`: get Akai's stock image, build a flashable image, flash it, back up the stock programs and your DoggedUp
  patterns as sets (every firmware update erases them). See `tools/README.md`.
- `docs/BRINGUP.md`: the first bring-up build, which found the TE1 clock jack pins.

## Credits
- The IV's pin map, display start-up sequence and update protocol are documented in
  [open-mpk4](https://github.com/giusmarci/open-mpk4) by giusmarci (MIT), which this project uses as a hardware reference.
  The Bloom effect follows open-mpk4's.
- TinyUSB (MIT), ArteryTek AT32F402/405 headers (BSD 3-Clause), Arm CMSIS (Apache 2.0).
- Screen type: Barlow by The Barlow Project Authors (SIL Open Font License 1.1), rendered into `firmware/src/fonts.c`.

## Disclaimer
Not affiliated with or endorsed by Akai Professional or inMusic Brands. "Akai Professional" and "MPK mini" are their
trademarks, used here only to name the hardware this firmware runs on. No Akai firmware is included in this
repository. Use at your own risk.

## License
MIT, see `LICENSE`.
