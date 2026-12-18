# Hardware Design Notes

The reasoning behind the hardware design, kept here so the README can stay
short.

## Stomp pad optoisolation board (`hardware/stomp-pad-optoisolation-board/`)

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

- onsemi **H11L1M** optocoupler - integrated **Schmitt-trigger, open-collector,
  logic-compatible** output
- **1N4148W** small-signal diode - reverse-polarity protection across the
  optocoupler input
- Visible indicator LED (green SMD) - per channel, on the input side
- Current-limiting resistors, pull-up resistors, decoupling/filter capacitors
  (see **Design Notes**)

The full BOM lives in `manufacturing/`.

### Full Schematic

![Full schematic](docs/full-schematic/stomp-pad-full.jpg)

### Main Hardware Architecture

The three channels are identical.

**Input side (referenced to `GND1`, the 24 V ground):**

```
+24V ── mat (N.O.) ── R_series ── [indicator LED] ── H11L1M IR LED ── GND1
                 └── D2 (1N4148W) across the LED string, reverse protection
```

While someone stands on the mat the contact closes and current flows, driving
the H11L1M input IR LED and lighting the visible indicator - so the indicator
doubles as direct confirmation the sense LED is driven.

> **Note:** rev 1 places the indicator LED _in series_ with the IR LED. This
> works but is being revised to a parallel branch - see **Hardware Revisions**
> and `ERRATA.md`.

**Output side (referenced to `GND2`, the 3.3 V ground):**

```
+3V3 ── R_pullup (2.2 kΩ) ──┬── Vo (H11L1M open-collector) ── ESP32 GPIO
                            └── C1 (0.1 µF) noise filter to GND2
+3V3 ── C2 (0.1 µF) decoupling, close to the H11L1M VCC pin ── GND2
```

The output is **active-low on a press**: pressed → IR LED on → output transistor
on → `Vo` LOW. Idle → `Vo` pulled HIGH by the 2.2 kΩ. The output-side `VCC`
shares the 3.3 V rail with the MCU so HIGH can never exceed the MCU input rail.

| Mat state        | IR LED | `Vo` node      | GPIO reads | Indicator LED |
| ---------------- | ------ | -------------- | ---------- | ------------- |
| Idle (open)      | off    | HIGH (~3.07 V) | HIGH       | off           |
| Pressed (closed) | on     | LOW (≤ 0.4 V)  | LOW        | lit           |

### Design Notes

#### Why a 24 V current loop instead of a bare GPIO

**Current loop, not voltage sense.** Pushing real current (target ~9–10 mA)
through the H11L1M input LED is a low-impedance path; noise must overcome actual
current to look like a valid change. Far harder to corrupt than a voltage on a
high-impedance node over 10 ft.

**Wetting current (bonus).** Meaningful current through the dry mat contacts
keeps a **wetting current** flowing, which helps those contacts resist any oxide
film that makes aging switches flaky. This sets a _floor_ on the sense-branch
current independent of the opto's switching threshold.

#### Optocoupler output logic and levels

The H11L1M's integrated Schmitt trigger gives clean, bounce-free edges. Verified
against the controller's input thresholds (ESP32 input thresholds are ratios of
VDD):

| Parameter                           | Value   | Source                               |
| ----------------------------------- | ------- | ------------------------------------ |
| `V_IH(min)` ≈ 0.75·VDD              | ~2.48 V | ESP32 datasheet                      |
| `V_IL(max)` ≈ 0.25·VDD              | ~0.83 V | ESP32 datasheet                      |
| H11L1M `V_OL`                       | ≤ 0.4 V | datasheet (sinks 16 mA at 0.4 V max) |
| H11L1M output-off leakage `I_OH`    | 100 µA  | datasheet                            |
| H11L1M `V_CC` range (min **3.0 V**) | 3–16 V  | datasheet                            |

With a **2.2 kΩ pull-up**: HIGH ≈ 3.3 − (~105 µA)(2.2 kΩ) ≈ **3.07 V** (~0.6 V
over `V_IH`); LOW ≤ **0.4 V** (~0.4 V under `V_IL`); pressed-state sink ≈ 1.3 mA
(far below 16 mA). The binding constraint is the HIGH side — the 100 µA leakage
droops it — so the pull-up is kept small-ish. `C1` = 0.1 µF with the 2.2 kΩ
gives RC ≈ **220 µs**: a **glitch filter, not a debouncer**. Mat bounce runs for
milliseconds, so firmware debounce is still mandatory (and the firmware does far
more than that - see below).

#### Reverse-polarity protection

The 1N4148W spans the forward LED string, reverse-biased in normal use,
conducting only on a reversed-polarity miswire. Confirm its orientation (cathode
toward +24 V in normal operation). A single series Schottky on the 24 V input is
the tidier belt-and-suspenders option if full reverse immunity is ever wanted.

### Hardware Revisions

Two changes are planned for the next board spin. **version June 2026 is
functional as-is** - these are improvements, not blockers. Full detail,
rationale, and selection guidance live in **[`ERRATA.md`](./ERRATA.md)** next to
the rev-1 schematic/PCB files.

- **ERRATA-1: Indicator LED should be parallel, not series.** Version June 2026
  shares one loop current between the IR LED and the indicator. Moving the
  indicator to its own parallel branch (each LED with its own resistor) lets
  each current be sized independently and stops an open-failed indicator from
  killing the sense path. **Recompute the opto current when you do**.
- **ERRATA-2: Add a TVS at each mat connector.** Given public foot traffic (ESD)
  over ~10 ft of exposed cable, 24/7 for years, a unidirectional TVS at each
  input protects the front-end. (It does _not_ protect the ESP32 - the opto
  already does that.) Recommended, not required.

### PCB & Manufacturing

**Isolation strategy (the whole point).** `GND1` (24 V) and `GND2` (3.3 V) are
separate nets that **never** connect on the board - the only crossing is the
opto's light barrier. Two separate bottom-layer copper pours with a ~3 mm gap,
the barrier line running through each optocoupler, all three optos oriented
identically.

**Mounting holes - verified safe.** The four corner holes carry **no copper**
and take plastic standoffs for a custom 3D-printed mount, so hardware can't
bridge `GND1` to `GND2`.

**Net classes**

| Class        | Track width | Nets                 |
| ------------ | ----------- | -------------------- |
| `Input_24V`  | 0.5 mm      | `+24V`, `GND1`       |
| `Output_3V3` | 0.3 mm      | `+3V3`, `GND2`, `Vo` |

Both share via 0.6 mm / hole 0.3 mm (0.15 mm annular) and 0.3 mm clearance.
