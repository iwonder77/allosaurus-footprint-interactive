# Hardware Design Notes

The engineering behind the hardware: requirements, design decisions, and the
calculations that size each part. For what connects to what, read the
schematics; this document covers what they can't show.

## Stomp pad optoisolation board (`stomp-pad-optoisolation-board/`)

Revision vJune 2026: a 40 × 45 mm, two-layer, 1.6 mm board with three identical
channels, one per mat. JLCPCB fabricated the board and placed the SMD parts; the
through-hole parts (optocouplers and connectors) were hand-soldered.

<p align="center">
  <img src="../assets/optoisolation-board-top.png" alt="Top render of the optoisolation board" height="300">
  <img src="../assets/optoisolation-board-bottom.png" alt="Bottom render showing the split ground pours and the isolation slot" height="300">
  <img src="../assets/optoisolation-board-photo.jpg" alt="A board as delivered by JLCPCB, before the through-hole parts were soldered" height="300">
</p>

Top and bottom renders, and a board as delivered by JLCPCB with its SMD parts
placed, before the through-hole parts were hand-soldered.

The schematic (click it for the PDF):

[![Optoisolation board schematic](../assets/optoisolation-board-schematic.svg)](../assets/optoisolation-board-schematic.pdf)

### Design Requirements

The input board needed to:

- Convert a passive N.O. mat closure into a reliable 3.3 V logic trigger.
- Provide **galvanic isolation** between the 24 V field wiring and the 3.3 V
  logic, so ground offsets and transients on the mat side cannot reach the MCU.
- Resist false triggers from noise coupled onto the long mat cabling.
- Give maintenance staff a **visible per-channel indicator** to confirm at a
  glance that a mat is being pressed and its sense path is driven.
- Be manufacturable at JLCPCB (fab + assembly) with clean, auditable part
  placement and silkscreen labels.
- Run for years with essentially zero maintenance.

These led to a **24 V current loop driving an optocoupler per channel**: the
current loop resists noise, adds a bit of "wetting" current to the mat's
contacts, and the optocoupler provides isolation plus a clean Schmitt-trigger
output edge for the show controller.

### Input: a 24 V current loop

**Current loop, not voltage sense.** Pushing real current (about 10 mA) through
the H11L1M input LED is a low-impedance path; noise must overcome actual current
to look like a valid change. Far harder to corrupt than a voltage on a
high-impedance node over 10 ft.

**Wetting current (bonus).** Meaningful current through the dry mat contacts
keeps a **wetting current** flowing, which helps those contacts resist any oxide
film that makes aging switches flaky. This sets a _floor_ on the sense-branch
current independent of the opto's switching threshold.

**Loop current.** With a mat closed, the two 1 kΩ resistors (R1, R2) set the
current through the IR LED and the indicator. With typical forward voltages, 1.2
V for the H11L1M at 10 mA and 3.2 V for the LTST-C150TGKT indicator at 20 mA:

$$
I_F = \frac{V_{24} - V_{F(\mathrm{IR})} - V_{F(\mathrm{ind})}}{R_1 + R_2}
= \frac{24\,\mathrm{V} - 1.2\,\mathrm{V} - 3.2\,\mathrm{V}}{2\,\mathrm{k\Omega}}
= 9.8\,\mathrm{mA}
$$

Across the datasheet extremes (both LEDs at maximum forward voltage with the ±5%
resistors high, or the indicator at its 2.8 V minimum with the resistors low),
it stays between about 9.0 and 10.5 mA at a nominal 24 V. Even the low end is
over 5× the H11L1M's 1.6 mA maximum turn-on threshold (onsemi recommends a 10%
guard band for LED ageing); the high end is about a third of the H11L1M's 30 mA
absolute maximum and half the indicator's 20 mA rating. Each resistor dissipates
about 0.1 W while a mat is held, 40% of its 250 mW rating.

**Indicator in series.** The indicator LED shares the IR LED's current, so it
lights only when the sense LED is actually driven: direct confirmation for
maintenance staff. The cost is that an open-failed indicator also breaks the
sense path; see
[ERRATA-1](stomp-pad-optoisolation-board/ERRATA.md#errata-1-indicator-led-in-series-with-the-sense-led).

### Output: a Schmitt-trigger optocoupler

**Why the H11L1M.** Its integrated Schmitt trigger gives clean, bounce-free
edges with guaranteed on/off hysteresis, and its open-collector output is pulled
up to the ESP32's own 3.3 V rail, so HIGH can never exceed the MCU's input rail.
The output is **active-low on a press**: pressed → IR LED on → output transistor
on → `Vo` LOW.

**Logic levels.** Checked against the controller's input thresholds (ESP32
thresholds are ratios of VDD):

| Parameter                             | Value                                   | Source                                   |
| ------------------------------------- | --------------------------------------- | ---------------------------------------- |
| ESP32 `V_IH(min)` = 0.75 × VDD        | 2.48 V                                  | [ESP32 datasheet][esp32] v5.3, Table 5-3 |
| ESP32 `V_IL(max)` = 0.25 × VDD        | 0.83 V                                  | [ESP32 datasheet][esp32] v5.3, Table 5-3 |
| H11L1M `V_OL(max)`                    | 0.4 V (R_L = 270 Ω at 5 V, about 16 mA) | [H11L1M datasheet][h11l1m]               |
| H11L1M output-off current `I_OH(max)` | 100 µA (at `V_CC` = `V_O` = 15 V)       | [H11L1M datasheet][h11l1m]               |
| H11L1M operating `V_CC`               | 3–15 V                                  | [H11L1M datasheet][h11l1m]               |

With the **2.2 kΩ pull-up** (R3), the worst-case HIGH level is:

$$
V_{\mathrm{HIGH}} \ge 3.3\,\mathrm{V} - I_{OH(\max)} R_3
= 3.3\,\mathrm{V} - (100\,\mu\mathrm{A})(2.2\,\mathrm{k\Omega})
= 3.08\,\mathrm{V}
$$

That is 0.6 V above `V_IH(min)`, and conservative: `I_OH` is specified at 15 V,
so at 3.3 V the real droop is smaller. When pressed, the output sinks at most
3.3 V / 2.2 kΩ = 1.5 mA, a tenth of the current `V_OL` is specified at, so LOW
stays under 0.4 V, about 0.4 V below `V_IL(max)`. The binding constraint is the
HIGH side — the output-off current droops it — so the pull-up is kept small-ish.

**Glitch filter.** The 0.1 µF capacitor on `Vo` (C1) and the pull-up set the
output's time constant:

$$
\tau = R_3 C_1 = (2.2\,\mathrm{k\Omega})(0.1\,\mu\mathrm{F}) = 220\,\mu\mathrm{s}
$$

On a press the output transistor discharges C1 almost at once; on release C1
recharges through R3. That makes it a **glitch filter, not a debouncer**. Mat
bounce runs for milliseconds, so firmware debounce is still mandatory (and the
firmware does far more than that - see the
[Firmware Design Notes](../firmware/README.md)).

### Reverse-polarity protection

D2 (an MCC 1N4148W-TP, rated 100 V and 150 mA) spans R2 and both LEDs, cathode
toward +24 V. In normal use it is reverse-biased (by about 14 V while a mat is
pressed) and carries no current. If the 24 V supply is wired backwards and a mat
is pressed, D2 conducts and holds the reverse voltage across both LEDs to one
diode drop, under 1 V, well inside the H11L1M's 6 V and the indicator's 5 V
reverse-voltage ratings.

The weak point is R1. With the supply reversed and a mat held, R1 alone limits
the current to about 23 mA (taking D2's forward drop as 0.9 V; its datasheet
maximum is 0.855 V at 10 mA and 1.0 V at 50 mA), so it dissipates:

$$
P_{R_1} = \frac{(24\,\mathrm{V} - V_{F(D_2)})^2}{R_1}
\approx \frac{(23.1\,\mathrm{V})^2}{1\,\mathrm{k\Omega}}
\approx 0.53\,\mathrm{W}
$$

That is over twice R1's 250 mW rating, so the board survives a brief miswire but
not a sustained one. A series Schottky on the 24 V input would give the whole
board full reverse immunity; see
[ERRATA-3](stomp-pad-optoisolation-board/ERRATA.md#errata-3-r1-overheats-under-a-sustained-reverse-polarity-miswire).

### Layout

**Isolation strategy.** `GND1` (24 V) and `GND2` (3.3 V) are separate nets that
**never** connect on the board - the only crossing is the opto's light barrier.
The barrier is a straight line down the centre of the board, with all three
optocouplers oriented identically across it. Both of these features show in the
bottom render above:

- **Split pours.** `GND1` and `GND2` are separate bottom-layer copper pours with
  a 2.0 mm gap between them. Measured on the KiCad board, that gap is the
  closest approach between 24 V-side and 3.3 V-side copper; on the top layer the
  closest is 5.2 mm, between an optocoupler's pin 1 and pin 6 pads.
- **Isolation slot.** A 1.0 mm routed slot runs down the middle of that gap for
  about 31.5 mm, under all three optocouplers and centred between their input
  and output pins. Along its length, a surface leakage path (dust, moisture)
  can't cross straight over; it has to go around the slot's ends, which
  lengthens the creepage distance.

This is functional isolation for a 24 V field circuit (noise, ground offsets,
transients), not mains-safety isolation.

**Routing.** `+24V` is routed at 0.5 mm (net class `Input_24V`) and everything
else at 0.3 mm, with 0.3 mm clearance; the 10 vias are 0.9 mm with 0.4 mm holes.
DRC reports no errors. Its 6 silkscreen warnings are the optocouplers' outlines
crossing the slot, which is harmless: silkscreen can't print over a cutout.

### Manufacturing

The files JLCPCB built from are in [`manufacturing/`](manufacturing/): Gerber
and drill files, the BOM with JLCPCB part numbers, and the placement (CPL) file.
Regenerating them from the committed board with the same KiCad version (10.0.4)
reproduces every Gerber layer shape for shape, both drill files exactly, and all
21 SMD placements, so the committed design is the one that was built.

The BOM lists the parts actually placed. D2, D4 and D6 were first ordered as
C2128, a 1N4148WS in a SOD-323 package too small for the board's SOD-123 pads;
the mismatch was caught after ordering, JLCPCB populated C77978 instead, and the
BOM was corrected to match.

| Ref                    | Part as built                                   | Key ratings                               |
| ---------------------- | ----------------------------------------------- | ----------------------------------------- |
| U1–U3                  | onsemi [H11L1M][h11l1m], hand-soldered          | 1.6 mA max turn-on, 30 mA max LED current |
| D1, D3, D5             | Lite-On [LTST-C150TGKT][c364563], emerald green | `V_F` 2.8–3.6 V at 20 mA, 20 mA max       |
| D2, D4, D6             | MCC [1N4148W-TP][c77978], SOD-123               | 100 V, 150 mA                             |
| R1, R2, R4, R5, R7, R8 | UNI-ROYAL [1206W4J0102T5E][c1469], 1 kΩ ±5%     | 250 mW                                    |
| R3, R6, R9             | UNI-ROYAL [0805W8F2201T5E][c17520], 2.2 kΩ ±1%  | 125 mW                                    |
| C1–C6                  | Samsung [CL10B104KA8NNNC][c1590], 100 nF X7R    | 25 V                                      |

The headers and the 24 V terminal were hand-soldered along with the
optocouplers.

### Errata

**vJune 2026 is functional as deployed.** Known issues and the changes planned
for the next board spin are tracked in
[`ERRATA.md`](stomp-pad-optoisolation-board/ERRATA.md).

## System wiring (`system/`)

The system schematic, [`system.kicad_sch`](system/system.kicad_sch) (revision
vDec 2026), draws each module as a black box showing only the pins that get
wired. This section covers what the drawing can't: module revisions, interface
levels, grounding, power and the media path. Click the drawing for the PDF:

[![System wiring schematic](../assets/system-schematic.svg)](../assets/system-schematic.pdf)

### Light controllers

The light controllers are QuinLED Dig-Uno **v3** boards, and the revision
matters: pin names follow QuinLED's [v3 pinout guide][quinled-v3], and later
revisions map the terminals to different GPIOs. A replacement must be a v3, or
the firmware's pins must be checked against the new board's pinout.

Each Dig-Uno's ESP32 reads its trigger on GPIO32 with the internal pull-up
enabled. Both ends are ESP32s on 3.3 V, so the thresholds above apply, and the
show controller's 200 ms pulse comfortably exceeds the strip driver's 30 ms
minimum on-time (`MAT_MIN_ON_MS`).

> **Maintenance note:** each strip's backup data input (BI) is left floating.
> QuinLED's [wiring guide][quinled-wiring] recommends tying it to GND at the
> start of a WS2815 strip so the first LED generates the backup signal; consider
> it whenever a strip is re-terminated.

### BrightSign triggers

The XD5's GPIO port is a 12-pin pluggable terminal block; the trigger plug uses
positions 1–5. BrightSign's [Series 5 interfaces][brightsign-gpio] page names
the inputs on pins 3–5 BUTTON 0–2; pin 2 is a 3.3 V output and stays
unconnected.

The inputs have 1 kΩ pull-ups to 3.3 V and switch at 0.8 V (low) and 2 V (high).
Each trigger is a 200 ms LOW pulse; the ESP32 sinks 3.3 V / 1 kΩ = 3.3 mA, and
it is specified to sink 28 mA at 0.495 V, so LOW sits far below 0.8 V. Idle, the
ESP32 drives 3.3 V, the same as the pull-up. BrightSign documents these inputs
for contact closures to ground rather than logic drivers, but the levels are
compatible and the deployed exhibit confirms it.

### Grounds

`GND1` belongs to the 24 V adapter and never leaves the opto board's field side
and the mats. `GND2` is the shared logic ground for the ESP32, the opto board's
logic side, all three Dig-Unos and the BrightSign's GPIO port; the triggers only
work with a shared ground. Every trigger cable carries its own ground wire, and
they all land on a dedicated `GND2` screw terminal block. Through those wires
the logic-side supplies' negatives are tied together, which is expected.

### Power

| Supply                                  | Rating               | Feeds                                               |
| --------------------------------------- | -------------------- | --------------------------------------------------- |
| Mean Well [HDR-15-5][hdr-15] (DIN rail) | 5 V, 2.4 A, 12 W     | ESP32-DevKitC 5V pin                                |
| Mean Well [LRS-75-12][lrs-75] (×3)      | 12 V, 6 A, 72 W each | One Dig-Uno and its 152-pixel WS2815 strip          |
| Generic 24 V, 1 A wall adapter          | 24 V, 1 A            | Opto board 24 V input (the mat loops)               |
| Bundled adapters                        | —                    | BrightSign XD5, directional speaker, HDBaseT sender |

Both Mean Well models take 85–264 VAC. The mat loops draw about 10 mA per
pressed mat, so at most about 31 mA from the 24 V adapter. The DevKitC's onboard
regulator also supplies the opto board's logic side, which draws under 20 mA
(three H11L1M at their 5 mA maximum supply current, plus 1.5 mA per pull-up
while pressed).

### Video and audio

Neither path touches the ESP32. The BrightSign's HDMI output runs through a kramer TP-580T
HDBaseT transmitter and a Cat cable to the Epson projector's built-in HDBaseT input,
which covers the long run to the projector. Its 3.5 mm audio output feeds a
directional speaker with a built-in amplifier.

## Exports

The schematic PDFs and SVGs and the board renders in [`assets/`](../assets/) are
generated with `kicad-cli`, which ships with KiCad. Re-run these from the repo
root after any design change:

```sh
KICAD=/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli  # macOS install path
OPTO=hardware/stomp-pad-optoisolation-board/stomp-pad-optoisolation-board
SYS=hardware/system/system

# Schematics: PDF to download, SVG to show in the READMEs.
# SVG export writes <project>.svg into a folder, hence the renames.
$KICAD sch export pdf -o assets/optoisolation-board-schematic.pdf $OPTO.kicad_sch
$KICAD sch export pdf -o assets/system-schematic.pdf $SYS.kicad_sch
$KICAD sch export svg -o assets $OPTO.kicad_sch
mv assets/stomp-pad-optoisolation-board.svg assets/optoisolation-board-schematic.svg
$KICAD sch export svg -o assets $SYS.kicad_sch
mv assets/system.svg assets/system-schematic.svg

# Board renders: top, bottom and an angled view
$KICAD pcb render --quality high --side top --width 1600 --height 1800 \
  -o assets/optoisolation-board-top.png $OPTO.kicad_pcb
$KICAD pcb render --quality high --side bottom --width 1600 --height 1800 \
  -o assets/optoisolation-board-bottom.png $OPTO.kicad_pcb
$KICAD pcb render --quality high --side top --rotate "-35,0,-25" --perspective \
  --zoom 0.7 --width 1600 --height 1200 \
  -o assets/optoisolation-board-3d-model.png $OPTO.kicad_pcb
```

Two settings decide how the renders look:

- **Board colour** comes from the board's stackup: Board Setup → Board Stackup →
  Physical Stackup, where both solder mask layers are set to Blue to match the
  real board.
- **Through-hole models** (the optocouplers, headers and 24 V terminal) only
  appear if Through-hole Models is switched on in the Appearance panel of
  KiCad's 3D viewer. `kicad-cli` reads the same setting, saved as
  `show_footprints_normal` in KiCad's `3d_viewer.json`.

[h11l1m]: https://www.onsemi.com/pdf/datasheet/h11l3m-d.pdf
[esp32]: https://www.espressif.com/sites/default/files/documentation/esp32_datasheet_en.pdf
[brightsign-gpio]: https://docs.brightsign.biz/hardware/series-5-interfaces
[quinled-v3]: https://quinled.info/quinled-dig-uno-pinout-guide-v3/
[quinled-wiring]: https://quinled.info/quinled-dig-uno-wiring-guide/
[hdr-15]: https://www.meanwell.com/Upload/PDF/HDR-15/HDR-15-SPEC.PDF
[lrs-75]: https://www.meanwell.com/Upload/PDF/LRS-75/LRS-75-SPEC.PDF
[c364563]: https://www.lcsc.com/product-detail/C364563.html
[c77978]: https://www.lcsc.com/product-detail/C77978.html
[c1469]: https://www.lcsc.com/product-detail/C1469.html
[c17520]: https://www.lcsc.com/product-detail/C17520.html
[c1590]: https://www.lcsc.com/product-detail/C1590.html
