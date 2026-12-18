# Hardware Design Notes

The reasoning behind the hardware design, kept here so the README can stay
short.

## Stomp pad optoisolation board (`hardware/stomp-pad-optoisolation-board/`)

Revision vJune 2026: a 40 × 45 mm, two-layer, 1.6 mm board with three identical
channels, one per mat.

### Hardware Design Requirements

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
current loop resists noise, adds a bit of "wetting" current, and the optocoupler
provides isolation plus a clean Schmitt-trigger output edge for the show
controller.

### Main Hardware Components

| Ref                    | Part                         | Package    | Role                                                                   |
| ---------------------- | ---------------------------- | ---------- | ---------------------------------------------------------------------- |
| U1–U3                  | onsemi [H11L1M][h11l1m]      | DIP-6, THT | Optocoupler with integrated **Schmitt-trigger, open-collector** output |
| D1, D3, D5             | Green indicator LED          | 1206       | Lights while its mat is pressed                                        |
| D2, D4, D6             | [1N4148W][1n4148w]           | SOD-123    | Reverse-polarity protection                                            |
| R1, R2, R4, R5, R7, R8 | 1 kΩ                         | 1206       | Loop current limit (two per channel)                                   |
| R3, R6, R9             | 2.2 kΩ                       | 0805       | Output pull-up                                                         |
| C1, C3, C5             | 0.1 µF                       | 0603       | Output glitch filter                                                   |
| C2, C4, C6             | 0.1 µF                       | 0603       | Optocoupler `VCC` decoupling                                           |
| J2                     | 2-pin terminal, 3.5 mm pitch | THT        | 24 V input (Phoenix Contact MC 1,5 footprint)                          |
| J1, J3, J4             | 2-pin header, 2.54 mm        | THT        | Mat connections                                                        |
| J5                     | 5-pin header, 2.54 mm        | THT        | Logic side: `VCC`, `Vo1`–`Vo3`, `GND2`                                 |

JLCPCB fabricated the board and placed the SMD parts; the through-hole (THT)
parts were hand-soldered.

### Full Schematic

The schematic is
[`stomp-pad-optoisolation-board.kicad_sch`](../hardware/stomp-pad-optoisolation-board/stomp-pad-optoisolation-board.kicad_sch)
(KiCad 10).

### Main Hardware Architecture

The three channels are identical:

| Channel   | Silkscreen | Mat connector | Parts                          | Output       | ESP32 input |
| --------- | ---------- | ------------- | ------------------------------ | ------------ | ----------- |
| Hatchling | Stomp 1    | J1            | R1, R2, U1, D1, D2, R3, C1, C2 | `Vo1` (J5.2) | GPIO13      |
| Juvenile  | Stomp 2    | J3            | R4, R5, U2, D3, D4, R6, C3, C4 | `Vo2` (J5.3) | GPIO14      |
| Adult     | Stomp 3    | J4            | R7, R8, U3, D5, D6, R9, C5, C6 | `Vo3` (J5.4) | GPIO15      |

| Connector  | Pins                                               |
| ---------- | -------------------------------------------------- |
| J2         | 1 = `+24V`, 2 = `GND1`                             |
| J1, J3, J4 | 1 = `+24V` out to the mat, 2 = return from the mat |
| J5         | 1 = `VCC` (3.3 V), 2–4 = `Vo1`–`Vo3`, 5 = `GND2`   |

**Input side (referenced to `GND1`, the 24 V ground), channel 1 shown:**

```
+24V ─ J1.1 ─ mat (N.O.) ─ J1.2 ─┬─ R2 ─ U1 IR LED ─ D1 indicator ─┬─ R1 ─ GND1
                                 └K───────── D2 1N4148W ──────────A┘
```

R1 and R2 are 1 kΩ each. The IR LED is U1 pins 1 (anode) and 2 (cathode). D2's
cathode (K) is at J1.2 and its anode (A) at the D1–R1 node, so it spans R2 and
both LEDs.

While someone stands on the mat the contact closes and current flows, driving
the H11L1M input IR LED and lighting the visible indicator - so the indicator
doubles as direct confirmation the sense LED is driven.

> **Note:** vJune 2026 places the indicator LED _in series_ with the IR LED.
> This works but is being revised to a parallel branch - see **Hardware
> Revisions**.

**Output side (referenced to `GND2`, the 3.3 V ground), channel 1 shown:**

```
+3V3 ─ R3 2.2 kΩ ─┬─ U1 pin 4 (Vo, open collector) ─ J5.2 (Vo1) ─ ESP32 GPIO13
                  └─ C1 0.1 µF ─ GND2
+3V3 ─ C2 0.1 µF ─ GND2      (decoupling, next to U1 pin 6, VCC)
```

The output is **active-low on a press**: pressed → IR LED on → output transistor
on → `Vo` LOW. Idle → `Vo` pulled HIGH by the 2.2 kΩ. The output-side `VCC`
shares the 3.3 V rail with the MCU so HIGH can never exceed the MCU input rail.

| Mat state        | IR LED | `Vo` node       | GPIO reads | Indicator LED |
| ---------------- | ------ | --------------- | ---------- | ------------- |
| Idle (open)      | off    | HIGH (≥ 3.08 V) | HIGH       | off           |
| Pressed (closed) | on     | LOW (≤ 0.4 V)   | LOW        | lit           |

### Design Notes

#### Why a 24 V current loop instead of a bare GPIO

**Current loop, not voltage sense.** Pushing real current (about 10 mA) through
the H11L1M input LED is a low-impedance path; noise must overcome actual current
to look like a valid change. Far harder to corrupt than a voltage on a
high-impedance node over 10 ft.

With a mat closed, the loop current is set by the two 1 kΩ resistors:

$$
I_F = \frac{V_{24} - V_{F(\mathrm{IR})} - V_{F(\mathrm{ind})}}{R_1 + R_2}
\approx \frac{24\,\mathrm{V} - 1.2\,\mathrm{V} - (2.0\ \text{to}\ 3.2)\,\mathrm{V}}{2\,\mathrm{k\Omega}}
\approx 9.8\ \text{to}\ 10.4\,\mathrm{mA}
$$

1.2 V is the H11L1M's typical forward voltage at 10 mA. The indicator's forward
voltage depends on the LED part; 2.0–3.2 V covers common green LEDs. That is
over 6× the H11L1M's 1.6 mA maximum turn-on threshold (onsemi recommends a 10%
guard band for LED ageing) and about a third of its 30 mA absolute maximum. Each
1 kΩ resistor dissipates about 0.1 W while a mat is held.

**Wetting current (bonus).** Meaningful current through the dry mat contacts
keeps a **wetting current** flowing, which helps those contacts resist any oxide
film that makes aging switches flaky. This sets a _floor_ on the sense-branch
current independent of the opto's switching threshold.

#### Optocoupler output logic and levels

The H11L1M's integrated Schmitt trigger gives clean, bounce-free edges. Verified
against the controller's input thresholds (ESP32 input thresholds are ratios of
VDD):

| Parameter                             | Value                                   | Source                                   |
| ------------------------------------- | --------------------------------------- | ---------------------------------------- |
| ESP32 `V_IH(min)` = 0.75 × VDD        | 2.48 V                                  | [ESP32 datasheet][esp32] v5.3, Table 5-3 |
| ESP32 `V_IL(max)` = 0.25 × VDD        | 0.83 V                                  | [ESP32 datasheet][esp32] v5.3, Table 5-3 |
| H11L1M `V_OL(max)`                    | 0.4 V (R_L = 270 Ω at 5 V, about 16 mA) | [H11L1M datasheet][h11l1m]               |
| H11L1M output-off current `I_OH(max)` | 100 µA (at `V_CC` = `V_O` = 15 V)       | [H11L1M datasheet][h11l1m]               |
| H11L1M operating `V_CC`               | 3–15 V                                  | [H11L1M datasheet][h11l1m]               |

With the **2.2 kΩ pull-up**, the worst-case HIGH level is:

$$
V_{\mathrm{HIGH}} \ge 3.3\,\mathrm{V} - I_{OH(\max)} R_3
= 3.3\,\mathrm{V} - (100\,\mu\mathrm{A})(2.2\,\mathrm{k\Omega})
= 3.08\,\mathrm{V}
$$

That is 0.6 V above `V_IH(min)`, and conservative: `I_OH` is specified at 15 V,
so at 3.3 V the real droop is smaller. When pressed, the output sinks at most
3.3 V / 2.2 kΩ = 1.5 mA, a tenth of the current `V_OL` is specified at, so LOW
stays under 0.4 V, about 0.4 V below `V_IL(max)`. The binding constraint is
the HIGH side — the output-off current droops it — so the pull-up is kept
small-ish.

`C1` with the pull-up sets the output's time constant:

$$
\tau = R_3 C_1 = (2.2\,\mathrm{k\Omega})(0.1\,\mu\mathrm{F}) = 220\,\mu\mathrm{s}
$$

On a press the output transistor discharges `C1` almost at once; on release `C1`
recharges through `R3`. That makes it a **glitch filter, not a debouncer**. Mat
bounce runs for milliseconds, so firmware debounce is still mandatory (and the
firmware does far more than that - see the
[Firmware Design Notes](firmware.md)).

#### Reverse-polarity protection

D2 (1N4148W) spans R2 and both LEDs, cathode toward +24 V (verified against the
KiCad netlist). In normal use it is reverse-biased by about 13–14 V and carries
no current. If the 24 V supply is wired backwards and a mat is pressed, D2
conducts and holds the reverse voltage across both LEDs to one diode drop, well
under the H11L1M's 6 V reverse-voltage rating.

The weak point is R1. With the supply reversed and a mat held, R1 alone limits
the current to about 23 mA (taking D2's forward drop as 0.8 V), so it
dissipates:

$$
P_{R_1} = \frac{(24\,\mathrm{V} - V_{F(D_2)})^2}{R_1}
\approx \frac{(23.2\,\mathrm{V})^2}{1\,\mathrm{k\Omega}}
\approx 0.54\,\mathrm{W}
$$

That is roughly twice the 0.25 W rating typical of 1206 resistors, so the board
survives a brief miswire but not a sustained one. A single series Schottky on
the 24 V input is the tidier belt-and-suspenders option if full reverse immunity
is ever wanted.

### Hardware Revisions

Two changes are planned for the next board spin. **vJune 2026 is functional
as-is** - these are improvements, not blockers.

- **ERRATA-1: Indicator LED should be parallel, not series.** vJune 2026 shares
  one loop current between the IR LED and the indicator. Moving the indicator to
  its own parallel branch (each LED with its own resistor) lets each current be
  sized independently and stops an open-failed indicator from killing the sense
  path. **Recompute the opto current when you do**.
- **ERRATA-2: Add a TVS at each mat connector.** Given public foot traffic (ESD)
  over ~10 ft of exposed cable, 24/7 for years, a unidirectional TVS at each
  input protects the front-end. (It does _not_ protect the ESP32 - the opto
  already does that.) Recommended, not required.

### PCB & Manufacturing

**Isolation strategy (the whole point).** `GND1` (24 V) and `GND2` (3.3 V) are
separate nets that **never** connect on the board - the only crossing is the
opto's light barrier. Two separate bottom-layer copper pours with a 2.0 mm gap,
the barrier line running through each optocoupler, all three optos oriented
identically. Measured on the KiCad board, that 2.0 mm pour gap is the closest
approach between 24 V-side and 3.3 V-side copper; on the top layer the closest
is 5.2 mm, between an optocoupler's pin 1 and pin 6 pads. This is functional
isolation for a 24 V field circuit (noise, ground offsets, transients), not
mains-safety isolation; the H11L1M itself is rated 4,170 V rms for 1 minute.

**Mounting holes - verified safe.** Three M2.5 holes; the fourth corner holds
the 24 V terminal J2. Each hole's plated ring connects to no net and sits 0.5 mm
clear of the pour around it (one in the `GND1` area, two in the `GND2` area).
They take plastic standoffs for a custom 3D-printed mount, so hardware can't
bridge `GND1` to `GND2`.

**Net classes**

| Class       | Track width | Nets           |
| ----------- | ----------- | -------------- |
| `Input_24V` | 0.5 mm      | `+24V`         |
| `Default`   | 0.3 mm      | all other nets |

Both share via 0.6 mm / hole 0.3 mm (0.15 mm annular) and 0.3 mm clearance.

**DRC:** no errors; 6 warnings for silkscreen close to the board edge.

[h11l1m]: https://www.onsemi.com/pdf/datasheet/h11l3m-d.pdf
[1n4148w]: https://www.vishay.com/docs/85748/1n4148w.pdf
[esp32]: https://www.espressif.com/sites/default/files/documentation/esp32_datasheet_en.pdf
