# DoggedUp manual (build 0.18)

![DoggedUp control layout](img/layout.png)

**Black** = press or turn. **Red** = hold **SHIFT** first. **Blue** = while holding **(+)**, the button printed ⊕.

Contents: [1 The idea](#1-the-idea) · [2 Home screen](#2-the-home-screen) · [3 Sound](#3-sound-keys-pads-scales-and-styles) ·
[4 Tracks](#4-tracks) · [5 Looper](#5-looper) · [6 Patterns](#6-patterns) · [7 Generator](#7-generator) ·
[8 Arp and note repeat](#8-arp-and-note-repeat) · [9 MIDI effects](#9-midi-effects) · [10 Mod wheel](#10-the-mod-wheel) ·
[11 Edit page](#11-the-edit-page) · [12 Clock and sync](#12-clock-and-sync) · [13 Menu](#13-the-menu) ·
[14 Lights](#14-lights) · [15 Saving and updates](#15-saving-backups-and-updates)

---

## 1. The idea

- The **keys** play notes, on a normal keyboard or locked to a scale.
- The **16 pads** (8 pads × BANK A/B) play the chords of that scale or of a *style*, so pads and keys always agree.
- **16 tracks** each send on their own MIDI channel. Point them at 16 different voices: synths, a drum machine, a
  MIDI-to-CV module.
- The **looper** records every track. **(+)** writes a new part on a track for you, and can keep varying it.
- **16 patterns** hold the song's sections. They switch on the bar and stay in the keyboard's memory.
- **MIDI effects** change what you hear, not what was recorded. One of them can sit on the mod wheel.
- The **clock** runs from its own tempo, from your computer over USB, or from a clock jack fed by your modular. A clock
  out jack drives the modular in turn (see [CLOCK-MOD.md](CLOCK-MOD.md) for the jacks).

## 2. The home screen

![Home screen while playing](img/screens/home-playing.png)

| Where | What |
|---|---|
| Top left | The key (big letter) and the scale or style |
| Top right | **notes** or **empty**: whether the current track holds anything. A dot in the far corner means no computer is connected over USB |
| pattern | The pattern number. A dot after it = changes not saved yet. `>7` blinking = pattern 7 comes in at the loop end |
| track | The current track, 1-16 |
| tempo | BPM. It reads **synced** while an outside clock leads |
| Bottom | The loop, one block per bar, filling as it plays. It turns **red while recording** |

![Recording](img/screens/home-recording.png) ![Pattern queued, following a clock](img/screens/home-queued-clock.png)

Turning a knob shows its value for a moment. An effect knob shows a small moving picture of what the effect does.
Saves, reloads, clears and undos show a short card that goes away by itself.

## 3. Sound: keys, pads, scales and styles

| Control | Function |
|---|---|
| **K1** | Key (root note) |
| **K2**, or **turn the encoder** | Scale or style. One list: 35 scales first, then 103 styles. A style shows its number, top right |
| **K3** | Chord voicing: Smooth, +Bass, Open, Wide, High, Low |
| **OCT − / OCT +** | Key octave, −3 to +3 |
| **OCT − and OCT + together** | Octaves back to 0 and **panic**: All Notes Off on all 16 channels |
| **BANK A/B** | Pads 1-8 or 9-16 |
| **SHIFT + LATCH** | Full level: every note at velocity 127 (the LATCH light blinks) |
| **Pitch wheel** | Pitch bend on the current track's channel |
| **Pad pressure** | Channel aftertouch (when the arp is off) |
| **Sustain pedal** | CC 64 on the current track's channel |

![Choosing a style](img/screens/knob-style.png) ![A chord](img/screens/chord.png)

**Scales.** Pads 1-7 play the scale's chords I to VII. Pad 8 plays chord I higher up. The menu's **Chord type** picks
Triads, 7ths, 9ths, Add9, Sus2, Sus4, 6ths, 11ths, Power or 4ths.

**Styles.** A style gives the pads 8 chords that belong to a genre or mood, and sets the matching scale. The 103
styles come in families: Pop, Ballads, Soul and gospel, Lo-Fi, Jazz and Latin, Electronic, Rock, Cinematic and World.
They are the same styles as in [OPENMPK3](https://github.com/Gianducaconte/OPENMPK3), whose [manual](https://github.com/Gianducaconte/OPENMPK3/blob/main/docs/MANUAL.md) lists them all
by number. Choosing a scale or style also loads a voicing that suits it; K3 changes it afterwards.

**Bank B** plays colour versions of chords 1-8: the same roots with a 7th, 9th or 6th added, always taken from the
scale.

**Pad colours** follow the chord's job in the key: orange = home (tonic), yellow = moving away (subdominant), red =
wants to resolve (dominant). A held pad glows brighter.

**Keys** (menu **Keys**):

- **Chromatic** (default): a normal keyboard.
- **In scale**: every key plays the next note of the scale; the middle of the keyboard is the root.
- **White keys**: the white keys play the scale, the black keys add a third above.

**Velocity** (menu): Soft, Linear, Hard or Fixed. **Pad octave** (menu): moves the pads −3 to +3 octaves.

## 4. Tracks

A pattern has **16 tracks**. Track 1 plays on MIDI channel 1, track 2 on channel 2, and so on. Any track can use any
channel, share one with another track, or be **OFF** (silent).

| Control | Function |
|---|---|
| **− / +** | Previous / next track. The home screen shows the number |
| **K5** | MIDI channel of the current track: 1-16 or OFF |
| **SHIFT + OCT −** | **Track setup**: the channels of all 16 tracks on one page |

![Track setup](img/screens/setup.png)

**Track setup.** K1-K8 set the channels of tracks 1-8; press **BANK A/B** for tracks 9-16. The encoder also picks a
track and **− / +** change its channel. Push the encoder, or press any other button, to leave. The same page is at the
end of the menu.

Changing track while you hold notes is safe: they end on the channel they started on, a bent pitch wheel returns to
centre there, and a held sustain pedal moves to the new channel. The mod wheel is left alone, so a synth that uses
CC 1 for its filter keeps its setting.

## 5. Looper

| Control | Function |
|---|---|
| **PLAY** | Start / stop. Stopping sends All Notes Off on every channel the loop uses |
| **SHIFT + PLAY** | Continue from where it stopped |
| **RECORD** | Stopped: arm. The first note you play starts the loop and the recording. Playing: overdub on / off |
| **LOOP** | **Clear the current track** |
| **SHIFT + LOOP** | **Reset the pattern**: all 16 tracks cleared, and its key, scale, voicing, chord type, bars and effects back to defaults. Track channels and tempo stay |
| **UNDO** | Take back the last part |
| **SHIFT + UNDO** | Redo |
| **K7** | **Pattern bars**: 1/2, 1, 2, 4, 8 or 16 |
| **SHIFT + K7** | **Track bars**: the current track's own length (As pattern, 1/2 to 16 bars) |
| **K8** | Tempo, 40-300 BPM |
| **TAP TEMPO** | Tap the tempo |
| **SHIFT + TAP TEMPO** | Metronome on / off: a click on channel 10 while the loop plays or is armed |

**Recording.** You always record onto the current track. Change track with − / + while recording and the next notes
go onto the new track. The looper records your playing and the arp. The MIDI effects stay live on top (section 9).

**Undo.** A *part* is one recording pass on one track, a generated part, a paste, a clear or a reset. UNDO takes back
the last one, and SHIFT + UNDO brings it back. Right after a clear, a reset, a generate, a mutate, a paste or a reload,
UNDO restores exactly what was there before. The rest of the loop keeps playing all the while.

**Bars per track (polymeter).** By default every track is as long as the pattern. SHIFT + K7 gives the current track a
length of its own, and the loop then goes round over the longest track. A 2-bar bassline under a 16-bar chord track
plays 8 times per round. The pattern view (section 6) shows each track's repeats.

![Track with its own bars](img/screens/track-own-bars.png)

**Nothing is thrown away.** Shorten the pattern or a track and the notes past the new end go silent, but they stay
stored. Set the length back and they play again.

**Memory.** A pattern holds about 1,200 notes across its 16 tracks. When it is full the screen shows `LOOP FULL` and new
notes are played but not recorded. Clear or undo something to make room.

## 6. Patterns

The keyboard holds **16 patterns**. Each pattern has its own notes, key, scale or style, voicing, chord type, bars
(pattern and tracks), tempo, MIDI effects and evolving tracks. The track channels, the generator settings and the arp
are shared by all 16.

| Control | Function |
|---|---|
| **SHIFT + pad 1-8** (BANK B: 9-16) | Go to that pattern. While playing, it switches at the end of the pattern's loop |
| **SHIFT + the current pattern's pad** | **Reload** its saved copy |
| **SHIFT + OCT +** | **Save** the pattern |
| **SHIFT + (+)** | **Duplicate** the pattern into the next one and go there (P3 → P4) |
| **SHIFT + PLUGIN** | **Copy the track**. Go to another track (any pattern) and press it again to **paste** |
| **SHIFT + key 21** (PATTERN), held | **Pattern view**: all 16 tracks on the screen while you hold the key |
| **SHIFT + key 22** (EDIT) | **Edit page** for all tracks (section 11) |
| **SHIFT + key 23** (MUTATE) | **Mutate all**: every track of the pattern varies a little |

While SHIFT is held, the pads show the patterns: current = bright, stored = dim, queued = blinking.

![Pattern view](img/screens/pattern-view.png) ![Pattern view with tracks of their own length](img/screens/pattern-view-own-bars.png)

**Saved and working copies.** Each pattern has a *saved* copy, the one SHIFT + OCT + writes. Any change after that goes
into a *working* copy that saves itself: when the loop stops, when you switch pattern, and after a few untouched seconds.
So nothing is lost over a pattern switch or a power cut, and the dot next to the pattern number says that the working
copy differs from the saved one.

**Reload** throws the working copy away and plays the saved one again. That makes a live trick: mangle a pattern with
effects, mutations and overdubs, then call it back as it was. UNDO right after a reload brings the mangled version back.

Saving happens in the background in small steps, so the music never stops for it.

![Saved](img/screens/note-saved.png) ![Undo](img/screens/note-undo.png)

## 7. Generator

| Control | Function |
|---|---|
| **(+)** tap | **Generate**: a new part on the current track, written with that track's generator settings, as long as the track. Only that track changes |
| **SHIFT + (+)** | **Mutate** the current track: some of its notes change pitch, timing or velocity |
| **Hold (+)** | The generator page for the current track (below) |
| **Hold (+), pad 1** | **Evolve** on / off for the current track. The (+) light blinks while it is on |
| **Hold (+), pad 2** | **Accent** on / off: strong downbeats and ghost notes |

![Generator page](img/screens/generator.png)

While you hold (+), the knobs set the current track's generator:

| Knob | Setting | Range |
|---|---|---|
| K1 | Voices | Chords + melody, Mono, Poly |
| K2 | Note length | 0-100 % |
| K3 | Density | 0-100 % |
| K4 | Register | −2 to +2 octaves |
| K5 | Rhythm | Euclid, Straight, Syncopated |
| K6 | Mutate amount | 5-60 % |
| K7 | Bars | the pattern's bars |
| K8 | Evolve rate | every 1, 2, 4 or 8 loops |

The knob you turn darkens and shows its full value. Letting go of (+) after changing something does not generate.

**Evolve** makes a track change a little on its own: every 1, 2, 4 or 8 loops it mutates by part of its mutate
amount. It pauses while you record. Give a bass track a slow evolve and it wanders while you play over it.

**Going back.** UNDO right after Generate or Mutate puts the track back as it was; SHIFT + UNDO brings the new
version back.

## 8. Arp and note repeat

| Control | Function |
|---|---|
| **ARP** | Arp on / off. Keys and pads then feed the arp |
| **LATCH** | Arp latch |
| **SHIFT + ARP** | Arp page: the knobs follow their printed arp labels |
| **SHIFT + key 1-20** | Arp settings as printed above the keys |
| **NOTE REPEAT** | Held pads strike again at the repeat rate |
| **SHIFT + NOTE REPEAT** | Next repeat rate |

![Arp page](img/screens/arp.png)

**SHIFT + keys:**

| Keys | Setting |
|---|---|
| 1-8 | Rate: 1/4, 1/4T, 1/8, 1/8T, 1/16, 1/16T, 1/32, 1/32T |
| 9-14 | Mode: Up, Down, Up/Down (EXCL), Up/Down inclusive (INCL), Order, Random. Press the same key again for the second set: ScaleWalk, Converge, Bounce, Pinky, Thumb, Chord |
| 15 | Chord mode |
| 16-19 | Octaves 1-4 |
| 20 | Swing: each press steps through 50, 55, 57, 59, 61, 64 % |

**Arp page knobs:** K1 rate, K2 swing (50-75 %), K3 mode, K4 octaves, K5 latch, K6 sync (Free, or restart on every
bar), K7 gate (5-100 %), K8 tempo. Any other button leaves the page.

**Arp accent** is in the menu. The looper records what the arp plays.

## 9. MIDI effects

The effects shape everything you hear, live and from the loop. The looper still records your plain playing, so you
can change the effects on a recorded loop at any time. Effects are saved with the pattern.

| Knob | Effect | What it does | Range |
|---|---|---|---|
| **K4** | Octaver | Adds octave copies | Off, +1, −1, +2, −2, ±1 octave |
| **K6** | Shadow harmony | A second voice that follows you in the scale | Off, +3rd, +4th, +5th, +6th, −3rd, −4th, 3rd + 5th |
| **SHIFT + K1** | Pitch drift | Notes wander away from what you played, always in key | 0-7 scale steps |
| **SHIFT + K2** | Scale shift | Moves the loop up or down the scale while you play over it | −7 to +7 steps |
| **SHIFT + K3** | Spiral echo | Echoes on the dotted 1/8 that climb one scale step each time | 0-7 repeats |
| **SHIFT + K4** | Strum | Chords rolled like a guitar | 0-60 ms per note |
| **SHIFT + K5** | Trance gate | Chops held notes in a 16-step rhythm | Off, 1/8 pulse, 1/4 pulse, Offbeat, Gallop, Syncopated, Stutter, Half bar, Trance |
| **SHIFT + K6** | Ratchet | Every note fires extra 1/32 repeats | 0-4 |
| **SHIFT + K8** | Loop speed | Plays the loop at half or double time | Half, Normal, Double |

| | | | |
|---|---|---|---|
| ![Octaver](img/screens/fx-octaver.gif) | ![Echo](img/screens/fx-echo.gif) | ![Gate](img/screens/fx-gate.gif) | ![Ratchet](img/screens/fx-ratchet.gif) |
| ![Strum](img/screens/fx-strum-knob.gif) | ![Drift](img/screens/fx-drift.gif) | ![Stutter](img/screens/fx-stutter.gif) | ![Speed](img/screens/fx-speed.gif) |

## 10. The mod wheel

At power-on the mod wheel sends plain **CC 1** on the current track's channel. It can play one effect instead.

1. Hold **SHIFT** and move the mod wheel. A list rolls with it. From the bottom: **CC 1**, **Strum**, **Octaver**,
   **Echo**, **Ratchet**, **Gate**, **Drift**, **Shift**, **Harmony**, **Stutter**, **Speed**, **Bloom**, **Off**.
2. Let go of SHIFT. The wheel now plays only that effect, from its lowest setting at the bottom to its highest at the
   top. **Off** makes the wheel send nothing.

![Picking Bloom](img/screens/picker-bloom.png) ![Mod wheel as CC 1](img/screens/mod-wheel.png) ![Wheel off](img/screens/wheel-off.png)

**One track at a time.** Note effects on the wheel (octaver, echo, ratchet, gate, drift, shift, harmony, bloom) act only
on the track the wheel was last moved on. On that track the wheel's amount stands in for the pattern's knob setting.
Move the wheel on track 2 and track 1 keeps sounding as it was. The wheel's own amount is not saved.
**Stutter** and **Speed** move the loop's clock, so they act on the whole pattern.

**Stutter** repeats a slice of the loop: 1/4, 1/8, 1/16 or 1/32. Back to the bottom releases it and the loop carries on
where it would have been.

**Strum: the wheel is a pick.** Hold a pad: it sounds nothing and lays its chord out as six strings, low to high (the
chord's notes, then again an octave up). Move the wheel across the strings and each one plays as you cross it: upwards
from the low string, downwards from the high one. A faster stroke plays louder. Let go of the pad to mute the strings.

![The wheel as a pick](img/screens/fx-strum-pick.gif)

**Bloom** grows a flower of notes over each note you play (after the Bloom effect of
[open-mpk4](https://github.com/giusmarci/open-mpk4)):

1. an octave above
2. a fifth over that octave
3. a ninth
4. sparkles: now and then on a sixteenth, a soft note one or two octaves up

A layer is left out when it would clash a semitone with another note that is sounding.

![Bloom](img/screens/fx-bloom.gif)

## 11. The edit page

**SHIFT + key 22 (EDIT)** opens eight settings that act on every track of the pattern at once:

| Knob | Setting | Range |
|---|---|---|
| K1 | Pitch | −12 to +12 semitones (tracks on channel 10, drums, are left alone) |
| K2 | Velocity | 25-200 % |
| K3 | Length | 25-400 % |
| K4 | Swing | 50-75 %: the off-beat sixteenths move later |
| K5 | Grid | Off, 1/4, 1/8, 1/16, 1/32: notes move to the nearest line |
| K6 | Loose | 0-100 %: small random shifts in timing and velocity |
| K7 | Thin | 0-90 %: drops that share of the notes |
| K8 | Nudge | −16 to +16 sixty-fourths, earlier or later |

![Edit page](img/screens/edit-page.png)

The page always works from the notes as they were when it opened, so turning a knob back undoes its part. You hear
every change while the loop plays. Any button except SHIFT leaves the page and keeps the result (`Pattern edited`). UNDO
then takes the whole edit back in one step. Notes stored past a track's current end are kept as they were.

## 12. Clock and sync

DoggedUp is built to sit in a modular rig. It can lead the clock or follow it, and it passes the clock on in both
directions.

| Source | How it works |
|---|---|
| **Internal** | Its own tempo: K8, TAP TEMPO, or the tempo saved with the pattern |
| **USB MIDI clock** | With **Clock** on **Auto** (default), the tempo follows MIDI clock from the computer. While the loop plays, Start sends it back to bar 1 and Song Position Pointer moves it. Stop pauses it; the next Start resumes from bar 1, Continue from where it stopped |
| **Clock in jack** | Pulses on the clock in jack lead the tempo as soon as they arrive, and win over USB clock. Rate: 1, 2, 4 (default) or 24 pulses per quarter note. Two seconds without a pulse and the internal tempo takes over again |

The tempo on the home screen reads **synced** while an outside clock leads.

| Output | How it works |
|---|---|
| **Clock out jack** | 3.3 V pulses, 5 ms long, at 1, 2, 4 (default) or 24 per quarter note. It runs all the time from the current tempo, also while the looper is stopped and also when the tempo comes from USB or the clock in jack |
| **MIDI clock out** | MIDI clock (0xF8) on USB and the DIN socket while DoggedUp leads the tempo, or while it follows the clock in jack. Off by default |
| **DIN MIDI out** | Everything DoggedUp sends over USB also goes out of the 5-pin DIN socket. On by default |

**SHIFT + key 25 (SYNC)** switches **Clock** between Auto and Internal. The jacks and rates are in the menu.

**What that makes possible:**

- **Modular leads.** Patch the modular's clock into the clock in jack and set the rate to match. The loops, the arp,
  the echoes and the gate all follow it. Turn on **MIDI clock out** and DoggedUp passes the modular's clock to the
  computer and to anything on the DIN socket, as MIDI clock.
- **DoggedUp leads.** Patch the clock out jack into the modular's clock input, at the rate your sequencer or divider
  expects. Tap the tempo, and the modular follows.
- **The computer leads.** Send MIDI clock from the DAW over USB. The clock out jack then drives the modular at the
  DAW's tempo.
- **Voices.** Point tracks at the channels of a MIDI-to-CV module on the DIN socket, or of synths on USB. One keyboard
  then plays bass, chords, lead and drums on separate voices.

The clock jacks need a small hardware mod inside the keyboard: two jacks on the internal TE1 header. It is
described in [CLOCK-MOD.md](CLOCK-MOD.md). Without the mod, everything else works as described here.

## 13. The menu

**Push the encoder** to open the menu. Turn the encoder to choose a setting, press **− / +** to change it, and push the
encoder again to close.

![Menu](img/screens/menu.png)

| Setting | Values | Default |
|---|---|---|
| Keys | In scale, White keys, Chromatic | Chromatic |
| Chord type | Triads, 7ths, 9ths, Add9, Sus2, Sus4, 6ths, 11ths, Power, 4ths | Triads |
| Velocity | Soft, Linear, Hard, Fixed | Linear |
| Arp accent | Off, On | Off |
| Repeat rate | 1/4 … 1/32T | 1/16 |
| Clock | Auto (follow USB MIDI clock), Internal | Auto |
| MIDI clock out | Off, On | Off |
| Clock in jack | Off, On | On |
| Clock in rate | 4, 1, 2, 24 PPQN | 4 PPQN |
| Clock out jack | Off, On | On |
| Clock out rate | 4, 1, 2, 24 PPQN | 4 PPQN |
| DIN out | Off, On | On |
| Pad octave | −3 to +3 | 0 |
| Track setup | opens the track setup page | |

## 14. Lights

| Light | Meaning |
|---|---|
| Pads | Chords: orange, yellow or red by the chord's job, brighter while held. With SHIFT held: the patterns |
| TAP TEMPO | Blinks on every beat |
| PLAY | Pulses on the beat while the loop plays |
| RECORD | Pulses while recording, blinks fast while armed |
| LOOP | Lit when the current track holds notes, flashing at the start of each loop |
| UNDO | Lit when there is something to undo |
| (+) | Lit while held, blinks when the current track evolves |
| ARP, LATCH, NOTE REPEAT | On when the function is on. LATCH blinks with full level |
| OCT − / OCT + | Lit when the keys are shifted down or up |
| BANK A/B | Shows the bank |

## 15. Saving, backups and updates

- Patterns live in the keyboard's flash, about 74 KB in all. Empty patterns cost nothing.
- **Every firmware update erases them**, because Akai's updater wipes the whole application area. Back them up first:
  `python3 tools/mpk_patterns.py backup` saves the whole set (16 patterns, both copies, the setup and the menu
  settings) as a file on your computer, and `restore` puts it back. Sets from an older build restore on a newer one.
- How to install, update, back up and return to Akai's firmware: [FLASHING.md](FLASHING.md).

Still to come: **SHIFT + RECORD** (quantize) and **SHIFT + key 24** (FREEZE: print the effects into the notes) show
"coming later" for now.
