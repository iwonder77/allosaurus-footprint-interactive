# Stomp Pad Optoisolation Board: Errata

Known issues and planned changes for each revision of this board. The design
reasoning and calculations behind them are in the
[hardware README](../README.md).

## Revisions

| Revision   | Status   | Notes                                                                                                                    |
| ---------- | -------- | ------------------------------------------------------------------------------------------------------------------------ |
| vJune 2026 | Deployed | First fabricated revision. Fully functional as built; the errata below are improvements for the next spin, not blockers. |

## vJune 2026

| ID                                                                            | Issue                                                   | Status            |
| ----------------------------------------------------------------------------- | ------------------------------------------------------- | ----------------- |
| [ERRATA-1](#errata-1-indicator-led-in-series-with-the-sense-led)              | Indicator LED in series with the sense LED              | Open, fix planned |
| [ERRATA-2](#errata-2-no-transient-protection-at-the-mat-inputs)               | No transient protection at the mat inputs               | Open, recommended |
| [ERRATA-3](#errata-3-r1-overheats-under-a-sustained-reverse-polarity-miswire) | R1 overheats under a sustained reverse-polarity miswire | Open, fix planned |

### ERRATA-1: Indicator LED in series with the sense LED

**Issue.** Each channel's indicator LED (D1, D3, D5) shares one loop current
with its optocoupler's IR LED.

**Impact.** If an indicator fails open, its channel stops sensing that mat even
though the optocoupler is fine. The two LED currents also can't be sized
independently.

**Workaround.** Replace the failed indicator (Lite-On LTST-C150TGKT, 1206).

**Fix.** Give the indicator its own parallel branch with its own resistor. Then
recompute the IR LED current, which no longer has the indicator's forward drop
in series with it.

### ERRATA-2: No transient protection at the mat inputs

**Issue.** The mat inputs have no dedicated clamp for ESD or other transients.

**Impact.** Public foot traffic over ~10 ft of exposed mat cable, 24/7 for
years, is a steady source of ESD. A hit lands on this board's input resistors
and LEDs. The optocoupler still isolates the ESP32, so the risk is to this
board's front end, not to the controller.

**Fix.** A unidirectional TVS at each mat connector, clamping to `GND1`, with a
standoff voltage at or just above the 24 V supply. Recommended, not required.

### ERRATA-3: R1 overheats under a sustained reverse-polarity miswire

**Issue.** If the 24 V supply is wired backwards and a mat is held, D2 protects
both LEDs, but R1 then limits the current on its own and dissipates about 0.53
W, over twice its 250 mW rating. The same applies to R4 and R7 on the other
channels.

**Impact.** A brief miswire is survivable; a sustained one can burn R1.

**Workaround.** Check the 24 V polarity at J2 before connecting the mats.

**Fix.** A series Schottky diode on the 24 V input blocks reverse current for
the whole board. Recompute the loop current with its forward drop.
