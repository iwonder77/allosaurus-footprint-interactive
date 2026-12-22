# Allosaurus Footprint Stomp Pad Interactive

An ESP32 interactive exhibit controller and a custom optoisolated input board that turn three industrial safety mats into reliable triggers for synchronized video and LED animations, running unattended 24/7 in the Need for Speed exhibit at Thanksgiving Point's Museum of Ancient Life.

https://github.com/user-attachments/assets/610d36ec-160b-41cc-9dec-3e92202e9a65

![Angled render of the stomp pad optoisolation board](assets/optoisolation-board-3d-model.png)

## Overview

A visitor stomps on one of three Allosaurus footprints, sized from hatchling to adult. The animation for that growth stage's Allosaurus fades in on the projector, its sound plays from a directional speaker, and the LED strip on the matching bone case lights up.

I designed the optoisolation board and the system wiring, wrote the firmware for
the show controller and the LED drivers, and installed all of the exhibit's
electronics. A third party made the animations, and the shop team built the
cabinets, flooring and mounts.

## How it works

```mermaid
flowchart LR
  mats["3 × safety mats<br/>24 V current loops"] --> opto["Optoisolation board<br/>3 × H11L1M"]
  opto -- "isolated 3.3 V, active-low" --> esp["ESP32 show controller"]
  esp -- "200 ms pulse" --> bs["BrightSign XD5<br/>video and audio"]
  esp -- "200 ms pulse" --> led["3 × QuinLED Dig-Uno<br/>WS2815 strips"]
  bs -- "HDBaseT" --> proj["Epson projector"]
  bs -- "3.5 mm audio" --> spk["Directional speaker"]
```

The show controller validates each stomp, fires that mat's video and light
triggers together, and then ignores every mat until the clip ends.

## Important design decisions

- **Isolate the mats instead of wiring them straight to GPIO.** The mats sit up
  to ~10 ft from the controller in a public space, where a high-impedance input
  picks up noise and ESD. Each mat instead drives a ~10 mA, 24 V current loop
  through an H11L1M Schmitt-trigger optocoupler, which also keeps a wetting
  current on the mat's dry contacts. On the board, split ground pours and a
  routed slot keep the 24 V and logic sides apart.
- **Size parts against worst-case datasheet limits.** The loop current stays
  between 9.0 and 10.5 mA across tolerances, over 5× the optocoupler's turn-on
  threshold. The output's worst-case HIGH of 3.08 V clears the ESP32's 2.48 V
  input threshold.
- **Fail closed, then recover without help.** A mat that reads pressed for 10 s
  (a welded contact, a stuck mat or a shorted cable) is flagged as faulted, and
  its outputs are forced idle. It re-arms on its own once the line clears. A mat
  held down at power-on never fires.
- **One video at a time.** The first valid stomp wins, and every mat is then
  ignored for that clip's length plus 1s.
- **Debounce with three independent knobs.** A 10 ms stability window, a 30 ms
  minimum press and an 80 ms re-arm each reject a different failure (contact
  chatter, short spikes, bouncy releases), so each can be tuned on its own.
- **Never block, and recover from hangs.** `loop()` is fully non-blocking and
  feeds the ESP32's task watchdog; a stall longer than 5 s resets the board
  instead of freezing the exhibit.

## Hardware

The system schematic shows how every module in the exhibit is wired (click it for
the PDF):

[![System wiring schematic](assets/system-schematic.svg)](assets/system-schematic.pdf)

| Qty | Part                                                                                                                                                                          | Used for                        |
| --- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ------------------------------- |
| 3   | [ASOSafety SENTIR safety mats](https://asosafety.com/us/safety-contact-mats/)                                                                                                 | The Allosaurus footprints       |
| 1   | Optoisolation board (this repo)                                                                                                                                               | Isolating the mat loops         |
| 1   | Espressif ESP32-DevKitC                                                                                                                                                       | Main show controller            |
| 3   | QuinLED Dig-Uno **v3**                                                                                                                                                        | LED controllers, one per strip  |
| 3   | WS2815 12 V LED strips, 152 pixels                                                                                                                                            | Bone case lighting              |
| 1   | BrightSign XD5                                                                                                                                                                | Video and audio playback        |
| 1   | [Kramer TP-580T HDBaseT transmitter](https://www.bhphotovideo.com/c/product/983976-REG/kramer_tp_580t_hdbaset_twisted_pair.html) and an Epson projector with HDBaseT receiver | Video                           |
| 1   | Directional speaker with built-in amplifier                                                                                                                                   | Audio                           |
| 1   | Mean Well HDR-15-5                                                                                                                                                            | 5 V for the ESP32               |
| 3   | Mean Well LRS-75-12                                                                                                                                                           | 12 V, one per Dig-Uno and strip |
| 1   | 24 V, 1 A generic wall adapter                                                                                                                                                | The mat loops                   |

The optoisolation board (revision vJune 2026) is a 40 × 45 mm, two-layer board
with three identical channels. Manufacturing files were sent to JLCPCB to
fabricate and assemble the SMD parts; I hand-soldered the through-hole parts.

- [`hardware/README.md`](hardware/README.md): requirements, design choices,
  calculations, layout, as-built parts and the system wiring.
- [`ERRATA.md`](hardware/stomp-pad-optoisolation-board/ERRATA.md): known issues
  and changes planned for the next revision.
- [Optoisolation board schematic](assets/optoisolation-board-schematic.pdf) and
  fab files in [`hardware/manufacturing/`](hardware/manufacturing/).

## Firmware

Two sketches, both on ESP32s:

- [`show-controller/`](firmware/show-controller/) runs on an ESP32-DevKitC. It
  debounces the mats with a boot-safe, fail-closed state machine (`MatInput`),
  enforces the one-video lockout and pulses the triggers without blocking.
- [`led-strip-driver/`](firmware/led-strip-driver/) runs on each Dig-Uno. It
  holds an amber idle glow; on a trigger it runs a red wipe, holds full red and
  fades back, timed to that mat's clip. One sketch serves all three boards, and
  a single `BOARD_MAT` setting picks the mat.

Timing, the state machine and the animation cycle are covered in
[`firmware/README.md`](firmware/README.md).

| Mat       | Opto input | Video trigger → BrightSign | Light trigger → Dig-Uno GPIO32 |
| --------- | ---------- | -------------------------- | ------------------------------ |
| Hatchling | GPIO13     | GPIO21 → GPIO0 (pin 3)     | GPIO16                         |
| Juvenile  | GPIO14     | GPIO22 → GPIO1 (pin 4)     | GPIO17                         |
| Adult     | GPIO15     | GPIO23 → GPIO2 (pin 5)     | GPIO18                         |

Every trigger idles HIGH and pulses LOW for 200 ms. Each Dig-Uno drives its
strip from GPIO3 (the LED2 terminal).

## Building and flashing

Each sketch's `sketch.yaml` pins its toolchain (ESP32 core 3.3.11, plus FastLED
3.10.9 for the LED driver), so a build today matches what is deployed. With
[`arduino-cli`](https://arduino.github.io/arduino-cli/):

```sh
arduino-cli compile --upload -p <port> firmware/show-controller
arduino-cli compile --upload -p <port> firmware/led-strip-driver
```

Before flashing an LED driver, set `BOARD_MAT` to that board's mat (see
[per-board builds](firmware/README.md#per-board-builds)). If a clip's length
changes, update `VIDEO_LENGTH_MS` in the show controller and `CYCLE_LENGTHS_MS`
in the LED driver to match. Tag each deployment, e.g.
`git tag -a deploy/<date>-show-controller`.

## Maintenance

**What working looks like.** Each strip holds a warm amber glow. A stomp plays
that mat's clip and runs its strip's red wipe, hold and fade, and the mat's
green LED on the opto board lights while the mat is pressed. While a clip plays,
every mat is ignored for about 14, 18 or 23 s: that is by design, not a fault.
Every connection named below is on the
[system schematic](assets/system-schematic.pdf).

| Symptom                                           | Check                                                                                                                                        |
| ------------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------------- |
| One mat never triggers                            | That mat's green LED on the opto board. Dark when stomped: the mat, its cable or the 24 V supply. Lit: the wire from the board to the ESP32. |
| No mat triggers                                   | The 24 V adapter (every green LED stays dark) or the ESP32's 5 V supply.                                                                     |
| Video plays but the strip doesn't, or the reverse | That mat's trigger wire to the Dig-Uno or BrightSign, and its ground at the `GND2` terminal block.                                           |
| A strip is completely dark                        | That Dig-Uno's 12 V supply, then power-cycle the Dig-Uno.                                                                                    |
| A mat stops responding after being held           | Fault protection: a mat pressed for 10 s is ignored until released, then recovers within a second.                                           |

The show controller recovers from hangs on its own: its watchdog resets it
within 5 s. For more detail, connect a laptop to its USB port at 115200 baud. It
logs every stomp, plus a `FAULT:` line when a mat sticks and a `RECOVERED:` line
when it clears.

## Repository layout

```
assets/                          renders, schematic PDFs and SVGs, photos
firmware/
  show-controller/               ESP32-DevKitC show controller sketch
  led-strip-driver/              QuinLED Dig-Uno LED sketch
  README.md                      firmware design notes
hardware/
  stomp-pad-optoisolation-board/ KiCad project and ERRATA.md
  system/                        system wiring schematic
  manufacturing/                 JLCPCB Gerbers, BOM and CPL
  README.md                      hardware design notes
```

---

© 2026 Thanksgiving Point Exhibits Electronics Team
