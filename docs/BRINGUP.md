# Bring-up build 0.01: TE1 finder

Finds which TE1 header pin feeds which rear jack, without opening the case.

## What it does
- Splash "DoggedUp / TE1 FINDER" for about a second, then the test runs on its own.
- Every 3 seconds it swaps pins. One pin blinks at 4 Hz (3.3 V), the other listens. The screen says which:
  **TE1 PIN 2 · PA13 BLINKS** (orange) or **TE1 PIN 4 · PA14 BLINKS** (blue).
- The button LED of the blinking pin blinks with it: **SHIFT** for pin 2, **LOOP** for pin 4.
- **ECHO m/t**: how many of the last t half-blinks the listening pin followed. With a patch cable from one jack to
  the other, the count is full (m = t) and turns green. Without one, it stays grey around half.
- Shows up on the computer as a MIDI device **MPK mini IV DoggedUp**. The keys, pads and knobs do nothing in this
  build.

## Test
1. **LED tester in the jack you measured as output.** It blinks brightly only while one of the two pins is named:
   that pin feeds the output jack. Write down which.
2. **LED tester in the other jack.** Dark or very faint in both phases (10 kΩ in series): that's the input jack.
   If it blinks brightly too, stop and check the wiring before going further.
3. **Patch cable from output to input.** ECHO should go full and green while the output pin blinks. Note what it
   shows while the other pin blinks too (it depends on R27/R28; either result is useful).

## Getting out of it
- `python3 tools/mpk_flash.py update-mode` (sends Akai's SysEx 0x74, the build answers it), or
- unplug, hold **SHIFT + UNDO**, plug in: Akai's bootloader starts in update mode before any firmware runs.
- Back to stock: `python3 tools/mpk_flash.py flash stock --write` from update mode.
