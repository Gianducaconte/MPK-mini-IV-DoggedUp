# The clock mod: analog clock in and out on the MPK mini IV

Stock, the MPK mini IV has USB, a 5-pin DIN MIDI out and a sustain input: nothing a modular can talk to. This mod adds
two 3.5 mm jacks, **CLOCK IN** and **CLOCK OUT**, wired to a small header inside the keyboard. DoggedUp drives them:
the clock in jack leads the tempo, and the clock out jack sends pulses to the rest of the rig. The menu settings are in
[MANUAL.md](MANUAL.md#12-clock-and-sync).

No firmware other than DoggedUp uses these jacks. Without the mod, DoggedUp works the same, minus the two jacks.

> **Read this first.** Opening the keyboard voids its warranty. The header connects straight to the main chip, which
> runs at 3.3 V, so a mistake can damage the keyboard. The circuit below protects the chip from Eurorack levels; never
> wire a jack straight to the header. Unplug USB before you open the case, and work on an antistatic mat. You do this
> at your own risk. The pin facts here were measured on one unit (the author's) in December 2026.

## 1. The TE1 header

Next to the main chip (U2, an Artery AT32F402/405) sits a 2 × 5 pin, 1.27 mm (0.05") header marked **TE1**. It is the
chip's SWD debug port, in the standard Arm 10-pin Cortex layout. Two of its pins can be used as general inputs and
outputs.

| TE1 pin | Signal | On the board | DoggedUp |
|---|---|---|---|
| 1 | 3.3 V (VTref) | | supply for the protection diodes only |
| 2 | PA13 (SWDIO) | through R31 to U2 pin 46; pull-up **R27** to 3.3 V | **CLOCK OUT** |
| 3, 5, 9 | GND | | ground for both jacks |
| 4 | PA14 (SWCLK) | through R33 to U2 pin 49; pull-up **R28** to 3.3 V | **CLOCK IN** |
| 6, 7, 8 | not connected | | |
| 10 | NRST (reset) | through R35 to U2 pin 7 | do not use |

Pin 1 is marked with a triangle on the board; "2" and "10" are printed at the ends of the even row. The header has no
key, so mark pin 1 on your cable.

R27 and R28 pull both signals up to 3.3 V on the header side. That matters for the clock **input**: its circuit has to
hold the pin low against R28 when nothing is plugged in (section 3).

The roles are set in the firmware (`firmware/src/board.c`: pin 2 drives, pin 4 listens, rising edges). If you wire them
the other way round, swap PA13 and PA14 there.

## 2. Clock out (TE1 pin 2)

The pin drives 0 V / 3.3 V. A 1 kΩ resistor sets the output impedance, and a dual Schottky diode keeps a voltage
plugged in by mistake away from the chip.

| Part | Between | And |
|---|---|---|
| R1, 1 kΩ (1.2 kΩ on the author's unit) | TE1-2 | jack tip |
| D1a (half of a BAT54S) | TE1-2: anode | TE1-1, 3.3 V: cathode |
| D1b (other half) | GND: anode | TE1-2: cathode |
| jack sleeve | GND (TE1-3) | |

```
 TE1-1  3.3 V ─────────────┐
                           ▲  D1a (cathode up, to 3.3 V)
 TE1-2  PA13 ──────────────●─────[ R1 1 kΩ ]─────── tip     CLOCK OUT
                           ▲  D1b (cathode up, to the signal)
 TE1-3  GND  ──────────────┴─────────────────────── sleeve
```

**What comes out:** 3.3 V pulses, 5 ms long, at 1, 2, 4 or 24 pulses per quarter note (menu **Clock out rate**,
default 4). They run all the time from the current tempo, including while the looper is stopped. Most Eurorack clock
and trigger inputs switch at 1-2.5 V. A few want 3 V or more through a 1 kΩ source; for those, add a buffer to 5 V on
the jack board.

## 3. Clock in (TE1 pin 4)

The input sees R28's pull-up on the keyboard. Measure R28 first: USB unplugged, meter on ohms across R28, leads swapped
once. Then build A or B.

| R28 measures | Build |
|---|---|
| about 10 kΩ or less | **A**: remove R28, then the circuit below |
| about 22 kΩ | A, or B with 2.2 kΩ / 4.7 kΩ (B loads the source with about 6 kΩ) |
| about 47 kΩ or more | **B**: keep R28 and add a pull-down on the header side |

Removing R28 doesn't change how the keyboard works with Akai's firmware or the updater; both run over USB. Keep the part
in case you want it back.

### A: R28 removed

| Part | Between | And |
|---|---|---|
| R2, 100 kΩ | jack tip | GND |
| R3, 10 kΩ | jack tip | TE1-4 |
| D2a (half of a BAT54S) | TE1-4: anode | TE1-1, 3.3 V: cathode |
| D2b (other half) | GND: anode | TE1-4: cathode |
| jack sleeve | GND | |

```
                                      TE1-1  3.3 V ──┐
                                                     ▲  D2a
 CLOCK IN   tip ──────●──────[ R3 10 kΩ ]────────────●──────── TE1-4  PA14
                      │                              ▲  D2b
                  [ R2 100 kΩ ]                      │
                      │                              │
            sleeve ───┴──────────────────────────────┴──────── TE1-3  GND
```

With nothing plugged in, R2 holds the pin low. A pulse above about 1.8 V reads as high. R3 limits the current into the
diodes: a 12 V pulse pushes less than 1 mA into the 3.3 V supply.

### B: R28 kept

Same parts, different places and values. The pull-down **Rpd** goes from TE1-4 to GND (header side, after the series
resistor), and has to beat R28 at rest (about R28 / 4). The series resistor **Rs** stays small enough that a pulse
still wins (about R28 / 10). The diodes stay on TE1-4.

| R28 | Rs | Rpd | Level at rest | 3.3 V pulse | 5 V pulse | Load on the source |
|---|---|---|---|---|---|---|
| 100 kΩ | 10 kΩ | 22 kΩ | 0.60 V (low) | 2.28 V (high) | 3.3 V (clamped) | about 28 kΩ |
| 47 kΩ | 4.7 kΩ | 10 kΩ | 0.58 V | 2.19 V | 3.2 V | about 13 kΩ |
| 22 kΩ | 2.2 kΩ | 4.7 kΩ | 0.58 V | 2.07 V | 3.0 V | about 6 kΩ |

Levels computed for a source with 1 kΩ output impedance (typical in Eurorack), against the chip's input limits at
3.3 V: low below 1.02 V, high above 1.82 V (Artery AT32F402/405 datasheet).

**What it reads:** rising edges at least 1 ms apart, at 1, 2, 4 or 24 pulses per quarter note (menu **Clock in rate**,
default 4). Between pulses DoggedUp fills in its own 24 PPQN grid, so the arp, echoes and gate stay smooth even at
1 PPQN. A clock on the jack wins over USB MIDI clock. Two seconds without a pulse and the internal tempo takes over
again.

## 4. Parts

| Ref | Part | Notes |
|---|---|---|
| R1 | 1 kΩ | ¼ W or 0805 |
| R2, R3 | A: 100 kΩ and 10 kΩ. B: from the table | |
| D1, D2 | 2 × BAT54S, or 4 × BAT41 | per signal: one diode from the signal to 3.3 V (band on the 3.3 V side) and one from GND to the signal (band on the signal side) |
| J1, J2 | 3.5 mm mono jacks, for example Thonkiconn PJ398SM | about 6 mm panel hole |
| Cable | 2 × 5, 1.27 mm IDC ribbon, socket to socket, plus a 2 × 5 1.27 mm header on the jack board | stripe on pin 1 at both ends |
| | A small piece of perfboard for the jack board | |

A 3V3 zener (for example BZX79-C3V3) from the input to GND, band on the signal side, can stand in for the input's diode
pair. It sends no current into the keyboard's 3.3 V supply, but it starts to conduct a little below 3.3 V. The diode pair
clamps more cleanly.

## 5. Building it

1. Unplug USB and open the case.
2. Find TE1 next to the main chip and note which end has the pin-1 triangle.
3. Measure R28 (section 3). If you build A, remove R28.
4. Build the jack board: R1 and D1 for the output, R2, R3 and D2 for the input, the 2 × 5 header for the ribbon.
5. Drill two holes in a spot clear of the board and the keybed (the author's jacks sit on the back), and mount the
   jacks.
6. Plug the ribbon into TE1, stripe on pin 1. Only pins 1, 2, 3 and 4 are used.
7. Close the case.

## 6. Testing

1. Flash DoggedUp ([FLASHING.md](FLASHING.md)). In the menu, **Clock out jack** and **Clock in jack** are on by default.
2. **Clock out:** plug the clock out jack into a modular clock input, a scope or an LED tester. At 120 BPM and 4 PPQN
   you get 8 short pulses a second.
3. **Clock in:** send a clock from the modular (or a square LFO) into the clock in jack and set **Clock in rate** to
   match. The tempo on the home screen changes to **synced** and follows the clock. Stop the clock: after two seconds
   the internal tempo comes back.

The bring-up build that first found these pins on the author's unit, by blinking one pin and listening on the other, is
described in [BRINGUP.md](BRINGUP.md). Its source is in `firmware/extras/` (not part of the normal build).

## 7. Notes

- The ribbon unplugs, so a debug probe can use the same header. DoggedUp turns PA13 into an output at start-up, which
  ends SWD until the next reset; connect a probe under reset (pin 10).
- Pitch and gate CV need a DAC, which this header can't give. Use a MIDI-to-CV module on the DIN MIDI out: give each
  voice its own track and channel.
- The same idea on the MPK mini mk3 is part of [OPENMPK3](https://github.com/Gianducaconte/OPENMPK3). The mk3 has no
  pull-ups on its TE1 pins, so its input needed only the plain 100 kΩ circuit.
