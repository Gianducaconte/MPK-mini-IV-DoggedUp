# Tools

Python 3.11. `mpk_flash.py` needs `hidapi`; `mpk_flash.py update-mode`, `mpk_backup.py` and `mpk_patterns.py` need
`mido` and `python-rtmidi` (`pip3 install hidapi mido python-rtmidi`). The rest is the standard library.
Protocol and flash map: [open-mpk4](https://github.com/giusmarci/open-mpk4) `docs/hardware/update-protocol.md` (MIT).

## Safe order
1. `python3 tools/get_stock_firmware.py`: Akai's v1.41 image into `stock/` (once).
2. `python3 tools/mpk_backup.py` with the **stock** firmware running: programs 0-16 into `backup/`.
   Every flash erases programs 1-16 and the arp patterns.
3. With DoggedUp 0.15 or later running: `python3 tools/mpk_patterns.py backup`. Every flash erases your patterns too.
4. `python3 tools/mkimage.py`, then `python3 tools/mpk_flash.py flash firmware/build/doggedup_full.bin`: dry run.
5. Unplug the MPK, hold **SHIFT + UNDO**, plug it in: the screen shows the update mode ("Upgrade").
   From a running firmware, `python3 tools/mpk_flash.py update-mode` does the same.
6. `python3 tools/mpk_flash.py flash firmware/build/doggedup_full.bin --write`, then
   `python3 tools/mpk_patterns.py restore backup/set-YYYYMMDD-HHMMSS.json --write`.
7. Way back: update mode again, `python3 tools/mpk_flash.py flash stock --write`, then (stock running)
   `python3 tools/mpk_backup.py restore backup/programs-YYYYMMDD-HHMMSS.syx --write`.

If a flash stops halfway, nothing is lost: an update never writes Akai's bootloader. Unplug, hold SHIFT + UNDO while
plugging in, and run the same command again.

## get_stock_firmware.py
```
python3 tools/get_stock_firmware.py                    # range-reads a few hundred KB of Akai's public installer
python3 tools/get_stock_firmware.py --from-file FILE   # the installer .pkg, its Payload, a cpio or the .bin
```
Writes `stock/MPKminiIV_v1.41_stock.bin` (256 KiB). Checked against the installer's own sha1s and the pinned SHA-256
`d196bc38…`. Akai's file is never committed (`stock/` is in `.gitignore`).

## mkimage.py
```
python3 tools/mkimage.py                                   # firmware/build/doggedup.bin -> doggedup_full.bin
python3 tools/mkimage.py APP.bin OUT.bin --version 00.02   # BCD major.minor, shown by the bootloader
```
Full 256 KiB image: Akai's bootloader and staged copy (0x00000-0x0BFFF) byte for byte, the app at 0x0C000 (max
120 KiB), 0xFF up to the last page except the app-valid bytes 00 00 at 0x38FFE, Akai's last page with our version and
checksum. Refuses a bad vector table, an oversized app, a non-BCD version or an unverified stock file.

## mpk_flash.py
```
python3 tools/mpk_flash.py probe                    # bootloader (and its installed version) or app
python3 tools/mpk_flash.py update-mode              # SysEx F0 47 00 5D 74 00 00 F7 to the "MPK mini IV" port
python3 tools/mpk_flash.py flash IMAGE.bin          # dry run: checks the image, prints the plan, opens no device
python3 tools/mpk_flash.py flash IMAGE.bin --write
python3 tools/mpk_flash.py flash stock --write      # back to Akai's v1.41
```
Refuses any image that is not 256 KiB, whose 0x0000-0xBFFF differs from Akai's file, whose app-valid bytes are not
00 00, whose version bytes are 0xFF, or whose trailer, layout byte, checksum or vector table is wrong. `--write` needs
the unit in update mode, erases, sends all 16384 packets in Akai's order, reads the version back, then starts it.

## mpk_backup.py
```
python3 tools/mpk_backup.py                              # stock firmware: programs 0-16 -> backup/programs-*.syx + .json
python3 tools/mpk_backup.py restore FILE.syx             # dry run: checks the file, shows what would be sent
python3 tools/mpk_backup.py restore FILE.syx --write     # writes them back with SysEx 0x64 and reads each one back
```

## mpk_patterns.py
```
python3 tools/mpk_patterns.py backup                     # DoggedUp running: the set -> backup/set-*.json
python3 tools/mpk_patterns.py list [FILE]                # what a set file holds (no FILE: what the keyboard holds)
python3 tools/mpk_patterns.py restore FILE               # dry run: checks the file, shows what would be sent
python3 tools/mpk_patterns.py restore FILE --write       # the keyboard's set becomes the file's
       [--only 3,7]                                      # only these patterns; the others, the setup and the menu stay
       [--no-global] [--no-setup]                        # keep the keyboard's menu settings / its setup
```
The keyboard holds one set: 16 patterns (notes, key, scale or style, bars, tempo, MIDI effects; each with its saved
copy and, while it has unsaved changes, its working copy), the setup they share (track channels, generator, arp) and
the menu settings. A set file holds all of it, both copies, with a CRC on each; keep as many as you like. Settings are numbered fields, so a set restores on a later firmware: unknown fields are skipped,
missing ones keep their defaults. The keyboard checks everything before writing it, writes each pattern whole or not
at all, and ends a restore by itself if the computer goes quiet for 30 s. Messages: `firmware/src/backup.h`.

## test_tools.py
```
python3 tools/test_tools.py
```
Offline (no USB, MIDI or network): image layout, every refusal rule, every packet, and a model of Akai's bootloader
fed by the flasher, checking what ends up in flash. Uses `stock/` when it is there, a synthetic stand-in otherwise.

## test_patterns.py
```
python3 tools/test_patterns.py
```
Runs `mpk_patterns.py` against the keyboard's own storage and backup code built for the computer
(`firmware/test/sim_device.c`, `make -C firmware sim`): back up, wipe as a firmware update does, restore, and the set
comes back byte for byte; full and partial restores, damaged files, settings from a later firmware, out-of-order data,
a restore left hanging, and a keyboard on another protocol.
