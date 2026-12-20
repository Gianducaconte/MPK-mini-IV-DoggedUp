# Installing, updating and going back

DoggedUp is installed through Akai's own bootloader over USB, the same way Akai's updater works. Nothing is soldered and
the bootloader itself is never written, so you can always go back to Akai's firmware.

The image the keyboard accepts holds Akai's bootloader next to DoggedUp, and Akai's code can't be shared here. So each
[release](https://github.com/Gianducaconte/MPK-mini-IV-DoggedUp/releases) carries only DoggedUp's own part,
`doggedup-<version>-app.bin`, and `tools/mkimage.py` puts the full image together on your computer, with Akai's public
update that `tools/get_stock_firmware.py` fetches for you. Or build everything from source.

## What you need

- The MPK mini IV and a USB cable.
- This repository: `git clone https://github.com/Gianducaconte/MPK-mini-IV-DoggedUp.git`, or the source zip of a
  release. All commands below run from its top folder.
- Python 3.11 or later, with `pip3 install hidapi mido python-rtmidi`.
- Only to build from source: `make` and the Arm GCC toolchain (`arm-none-eabi-gcc`; built here with GNU Arm Embedded 10.3).
  On macOS: `brew install --cask gcc-arm-embedded`. On Debian or Ubuntu: `sudo apt install gcc-arm-none-eabi make`.
- On Linux, access to the keyboard's HID device (USB 09E8:005D) may need a udev rule.

## First install

**1. Get Akai's stock image (once).**

```bash
python3 tools/get_stock_firmware.py
```

It reads a few hundred KB out of Akai's public installer and writes `stock/MPKminiIV_v1.41_stock.bin`, checked against
the installer's checksums and a pinned SHA-256. If you already downloaded Akai's installer, pass it with
`--from-file FILE`. The `stock/` folder is never committed.

**2. Back up your Akai programs**, with Akai's firmware still running. Every flash erases programs 1-16 and the arp
patterns.

```bash
python3 tools/mpk_backup.py
```

They go to `backup/programs-YYYYMMDD-HHMMSS.syx`.

**3. Make the image**, from a release or from source. Either way you get `firmware/build/doggedup_full.bin`, a full
256 KiB image.

*From a release* (no compiler needed): download `doggedup-0.17-app.bin` from the
[releases page](https://github.com/Gianducaconte/MPK-mini-IV-DoggedUp/releases), then:

```bash
mkdir -p firmware/build
python3 tools/mkimage.py ~/Downloads/doggedup-0.17-app.bin firmware/build/doggedup_full.bin --version 00.17
```

*From source:*

```bash
cd firmware && make && cd ..
```

**4. Check the image (dry run).** Nothing is sent to the keyboard.

```bash
python3 tools/mpk_flash.py flash firmware/build/doggedup_full.bin
```

**5. Put the keyboard in update mode.** Unplug it, hold **SHIFT + UNDO**, plug it back in. The screen shows the update
mode. (From DoggedUp, `python3 tools/mpk_flash.py update-mode` does the same.)

**6. Flash it.**

```bash
python3 tools/mpk_flash.py flash firmware/build/doggedup_full.bin --write
```

It erases, writes all 16384 packets (about 50 seconds), reads the version back and starts DoggedUp. The keyboard shows
up on the computer as the MIDI port **MPK mini IV DoggedUp**. To check:

```bash
python3 tools/mpk_patterns.py list
```

It answers with the version, for example `DoggedUp 00.17, on pattern 1`.

## Updating to a newer build

Every flash erases the keyboard's patterns. So, with the old DoggedUp still running:

```bash
python3 tools/mpk_patterns.py backup
```

Then make and flash the new version (steps 3 to 6), and put the patterns back:

```bash
python3 tools/mpk_patterns.py restore backup/set-YYYYMMDD-HHMMSS.json --write
```

A set saved on an older build restores on a newer one: settings travel as numbered fields, and anything the new build
doesn't know is skipped. `restore` without `--write` only checks the file and shows what it would send. `--only 3,7`
restores only those patterns; `--no-global` and `--no-setup` keep the keyboard's menu settings or track setup.

## Going back to Akai's firmware

Put the keyboard in update mode (SHIFT + UNDO while plugging in), then:

```bash
python3 tools/mpk_flash.py flash stock --write
```

With Akai's firmware running again, restore your programs:

```bash
python3 tools/mpk_backup.py restore backup/programs-YYYYMMDD-HHMMSS.syx --write
```

Akai's own updater app also works.

## If something goes wrong

- **A flash stopped halfway.** Nothing is lost: an update never writes Akai's bootloader. Unplug, hold SHIFT + UNDO
  while plugging in, and run the same command again.
- **The keyboard doesn't start after a flash.** Same: update mode, then flash DoggedUp again or go back to stock.
- **`mpk_flash.py` refuses the image.** It checks that the image is 256 KiB, that its bootloader part matches Akai's file
  byte for byte, and its version, checksum, layout and vector table. A refusal means the image is wrong, not the
  keyboard. Rebuild it.

## What the tools check

The flasher is careful on purpose. It refuses an image that is not exactly 256 KiB, whose first 48 KiB (bootloader and
its copy) differ from Akai's file, or whose version, checksum, layout byte, trailer or vector table is wrong. It only
writes with `--write`, and only to a keyboard in update mode. `python3 tools/test_tools.py` runs all of this offline
against a model of Akai's bootloader. More detail on each tool: [tools/README.md](../tools/README.md).
