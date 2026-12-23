# How DoggedUp is built

For people who want to read, change or port the firmware. Using it is in [MANUAL.md](MANUAL.md), installing it in
[FLASHING.md](FLASHING.md).

## Repository

```
firmware/
  core/        the music engine, hardware-free, shared with OPENMPK3: theory (scales, chords, voicings), packs
               (the 103 styles), arp, looper, fx (the MIDI effects), gen (generate, mutate)
  src/         the MPK mini IV: start-up and clock, board (scanning, LEDs, screen DMA, DIN, TE1), inputs (velocity,
               knobs, wheels), midi, tempo, app (the instrument), ui (the screen), fonts, flash, store, project,
               settings, backup, USB
  test/        host tests: test_core, test_gen_opts, test_store, test_project, sim_device (the backup partner)
  design/      shots.c (every screen rendered on the computer), sheet.py (contact sheet and GIFs), mkfont.py (fonts),
               layout.py (docs/img/layout.png)
  extras/      the bring-up builds (TE1 finder, controls test); not compiled
  lib/         TinyUSB and Artery's AT32F402/405 headers (lib/README.md: versions and licences)
  ld/app.ld    linker script, with the flash map
tools/         stock image fetch, image builder, flasher, program backup, pattern sets, and their tests
docs/          manual, clock mod, flashing, this file
```

## The hardware

| Part | What | Where |
|---|---|---|
| MCU | Artery AT32F402/405, Cortex-M4F, 256 KiB flash, 96 KiB RAM, LQFP64 | U2 |
| Clock | 12 MHz crystal → PLL → 216 MHz system clock, 48 MHz for USB | `clock.c` |
| Screen | 160 × 80 colour LCD (ST7735S class), SPI2, sent by DMA | `board.c` |
| Keys, buttons | a scanned matrix, two contacts per key for velocity | `board.c`, `inputs.c` |
| Pads, knobs, wheels | ADC through a multiplexer; endless knobs; wheel calibration read from Akai's settings page | `board.c`, `inputs.c` |
| LEDs | a 5-byte shift chain on SPI1, RGB pads | `board.c` |
| MIDI | USB full speed (TinyUSB, class MIDI), DIN out on USART1 TX (PB6, 31,250 baud) | `midi.c`, `usb_*.c` |
| TE1 header | PA13 = clock out, PA14 = clock in (the [clock mod](CLOCK-MOD.md)) | `board.c` |

A 50 kHz timer tick (TMR3) scans the matrix, the encoder, the ADC and the LEDs, feeds the DIN queue and samples TE1.
`g_ms` and `g_ticks` follow the CPU cycle counter, so a flash erase that stalls the CPU doesn't slow the tempo.

The pin map, the display start-up sequence and Akai's update protocol come from
[open-mpk4](https://github.com/giusmarci/open-mpk4) by giusmarci (MIT). The TE1 pins were traced on the author's unit.

## Flash map

| Address | What |
|---|---|
| 0x00000-0x05FFF | Akai's bootloader. Never written |
| 0x06000-0x0BFFF | The bootloader's staged copy: Akai's bytes, copied into every image by `mkimage.py` |
| 0x0C000-0x29FFF | DoggedUp, at most 120 KiB (`ld/app.ld` refuses more) |
| 0x2A000-0x3EFFF | Saved data (`flash.h`), except the next line |
| 0x38800-0x38FFF | The app-valid sector: bytes 00 00 at 0x38FFE tell the bootloader to start the app |
| 0x3F000-0x3FFFF | Akai's settings page: the unit's serial and wheel calibration. Read only |

`flash.c` refuses any write or erase outside the saved-data area. Akai's bootloader erases 0x06000-0x3EFFF on every
update, which is why every flash erases the patterns.

The saved data is 41 sectors of 2 KiB; 4 are held back for cleaning up, which leaves 74 KiB for patterns. Up to build
0.17 the app ended at 0x27FFF and the saved data had 45 sectors (82 KiB).

Build 0.18 uses about 109 KiB of the 120 KiB and about 85 KiB of RAM (plus a 4 KiB stack).

## Main loop

`main.c` starts the clock, the board, the screen, the app and USB, then loops:

1. `usb_poll()`: TinyUSB, and USB MIDI in → `app_midi_in()` (clock, Start / Stop / Continue / Song Position) or the
   backup SysEx
2. `inputs_poll()`, then each input event → `app_event()`
3. `app_poll()`: clock-in pulses, `tempo_poll()` ticks at 24 PPQN, the looper, arp, note repeat, effects, metronome,
   clock outputs, storage steps, LEDs
4. `midi_flush()`
5. every 40 ms, when the last frame has gone out: `ui_draw()`, then the DMA sends the frame

## The music core (`firmware/core/`)

The same code as [OPENMPK3](https://github.com/Gianducaconte/OPENMPK3)'s core, kept identical by hand, and tested
on the computer by `make test`.

- **Looper.** Events are `{pos, note, vel, track, layer}` at 96 PPQN (a bar is 384), up to 2,500 per pattern. Undo
  hides events by layer instead of deleting them. Each track can have its own length (`tlen`); the playhead runs over
  the longest one (`looper_cycle`) and every track plays at `pos % its length`. All lengths are 192 × 2ⁿ, so each
  divides the cycle. Events past a shortened length stay stored and silent.
- **Effects** (`fx.c`), in order on each note: scale shift (loop notes) → pitch drift → harmony → octaver → bloom
  layers → strum (chord groups) → outputs → spiral echo and ratchet. The trance gate chops held notes on the 1/16 grid.
  The mod wheel can stand in for one note effect on one track (`wheel_track`, `wheel_fx`, `wheel_val`).
- **Generator** (`gen.c`): chords plus melody, mono or poly lines, on a Euclidean, straight or syncopated rhythm, with
  length, density and register; mutate changes a share of a track's notes.

## Storage

- **Record store** (`store.c`): records are appended in a ring of flash sectors and survive a power cut at any point.
  `test_store` runs tens of thousands of operations with random power cuts on a simulated flash.
- **Project layer** (`project.c`): the set of 16 patterns. Each pattern can have a *saved* and a *working* copy. Saves
  are written a few words at a time from the main loop, so playing goes on. Erasing (which stalls the CPU for
  milliseconds) only happens while stopped and untouched.
- **Settings** (`settings.c/.h`) are stored as numbered fields (type, length, value) in three groups: the device (menu),
  the setup the patterns share, and each pattern's own. **A field number is never reused.** A set from an older build
  therefore loads on a newer one: unknown fields are skipped, missing ones keep their defaults. `test_project` checks
  that every byte of the settings struct belongs to a field.

## Backup over USB (`backup.c`)

SysEx `F0 7D 44 55 <cmd> <seq> <data> F7`, one request and one answer at a time, so nothing runs ahead of a flash
write. The full message list is at the top of `backup.h`. `tools/mpk_patterns.py` is the computer's side, and
`tools/test_patterns.py` runs it against the firmware's own storage and backup code built for the computer
(`make -C firmware sim`).

## The screen (`ui.c`)

A 160 × 80 RGB565 frame buffer in one orange hue: a soft orange ground, dark orange ink and tones in between, with red
only while recording. Type is Barlow in four sizes, rendered into 4-bit anti-aliased glyphs by `design/mkfont.py`
(`make fonts`). Lines and arcs are drawn smooth. The same `ui.c` is compiled for the computer by `make shots`, which
renders every screen and animation into `firmware/build/shots/`; that is how the screens in these docs were made.

## Building and testing

```bash
cd firmware
make            # firmware/build/doggedup_full.bin (needs stock/, see FLASHING.md)
make test       # core, generator options, store and project tests on the computer
make sim        # the keyboard's storage + backup as a computer program, for tools/test_patterns.py
make shots      # every screen as PNG, plus GIFs and a contact sheet
make fonts      # regenerate src/fonts.c from the Barlow fonts installed on this computer
cd .. && python3 tools/test_tools.py && python3 tools/test_patterns.py
```

The host tests need a C compiler (`cc`) and Python 3 with Pillow for the shots.

## Contributing

Issues and pull requests are welcome. Please:

- run `make test`, `tools/test_tools.py` and `tools/test_patterns.py` before sending a change, and say whether you
  tried it on a keyboard;
- add a settings field under a new number, never reuse an old one;
- keep changes to `firmware/core/` in step with OPENMPK3;
- never commit Akai's firmware or anything taken from it (`stock/`, `backup/`, `sources/` are ignored for that reason).
