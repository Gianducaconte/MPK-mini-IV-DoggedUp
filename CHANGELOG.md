# Changelog

Every released build was tried on the author's MPK mini IV first.

## 0.18 (not released, not yet tried on a keyboard)

- 8 KiB more flash for the app: 120 KiB instead of 112, taken from the saved data, which now holds about 74 KB of
  patterns instead of 82. Set backups from older builds restore as before.
- Fixed: with the memory mostly full, several power cuts during its cleanup could lock it, so that nothing could be
  saved or deleted until the next firmware update. New saves now wait until cleanup has its working room back.
- `tools/mpk_patterns.py restore` refuses a set too big for the keyboard before it sends anything.

## 0.17 (2026-12-17)

- **Bloom** on the mod wheel: an octave, a fifth, a ninth and sparkles grow over each note, after open-mpk4's Bloom.
- **Wheel off**: the last choice on the mod wheel list, so the wheel sends nothing.
- **Strum on the wheel is a pick**: pads fret six strings from the chord without sounding; moving the wheel across them
  plays each string, faster strokes louder.
- **The wheel acts on one track**: its note effects play only on the track it was moved on.
- **Bars per track** (SHIFT + K7): tracks of their own length repeat inside the pattern (polymeter). Notes past a
  shortened length stay stored.
- **Edit page** (SHIFT + EDIT key): pitch, velocity, length, swing, grid, loose, thin and nudge over every track. UNDO
  takes it back.
- Every effect picture redrawn and animated; Bloom is a flower.
- The pattern view shows only while SHIFT + PATTERN is held.
- − / + change track without a popup; home shows **notes** or **empty** for the current track.

## 0.16 (2026-12-17)

- The orange screen: one hue, smooth Barlow type, a home screen with key, scale, pattern, track, tempo and a loop bar
  that turns red while recording; a dot marks unsaved changes.
- Each MIDI effect shows a small picture of what it does. Saves, reloads, clears and undos show a card.
- The mod wheel can play one MIDI effect: SHIFT + wheel picks it.
- SHIFT + PATTERN key shows all 16 tracks.

## 0.15 (2026-12-17)

- One set of **16 patterns × 16 tracks** replaces projects. Each pattern has its own key, scale or style, bars, tempo
  and effects; channels, generator and arp are shared.
- Saved and working copies: SHIFT + OCT + saves, SHIFT + the current pattern's pad reloads, unsaved changes survive
  switches and power-off.
- SHIFT + LOOP resets the pattern, SHIFT + (+) duplicates it, SHIFT + PLUGIN copies and pastes a track.
- `tools/mpk_patterns.py` backs up and restores a whole set over USB.
- Pads light by chord function: tonic orange, subdominant yellow, dominant red.
- Changing track no longer resets the mod wheel.

## 0.14

Not released: projects of 16 patterns, replaced by 0.15.

## 0.13 (2026-12-17)

- Projects of 16 patterns saved in flash, in a power-cut-safe record store. Autosave when the loop stops or after a few untouched
  seconds; saves are written in the background while playing.
- LOOP clears the current track, SHIFT + LOOP the whole pattern.

## 0.12 (2026-12-16)

- **Clock jacks**: the clock in jack on TE1 pin 4 leads the tempo, the clock out jack on pin 2 sends pulses at 1, 2, 4
  or 24 PPQN. Both in the menu.

## 0.11 (2026-12-16)

- The looper over 16 tracks, each on its own MIDI channel: record, overdub, undo, redo, clear.
- Generate, mutate and evolve per track, with generator settings (voices, length, density, register, rhythm).
- Copy and paste a track, mutate all, metronome, stutter, loop speed, MIDI Start / Stop / Song Position.

## 0.10 (2026-12-16)

- The play layer: 35 scales and 103 styles, chord voicings, keys chromatic or in scale, 16 chord pads, arp, note
  repeat, MIDI effects, the menu.

## 0.01-0.04 (2026-12-16)

- Bring-up: the TE1 finder (0.01) that found the clock jack pins, USB MIDI at full speed (0.02), and the controls test
  (0.04).
