# Firmware Design Notes

The reasoning behind the firmware, kept here so the source comments can stay
short.

> Work in progress: this page currently covers the `show-controller/` sketch.
> Notes for `led-strip-driver/` are still to come.

## Show controller (`show-controller/`)

### One video at a time

The first validated stomp wins. Every mat input is then ignored until that
mat's video finishes, so a clip is never in danger of being cut off or
re-triggered mid-play.

### Signal chain

```
dry N.O. contact --> long wire run --> H11L1M optoisolator board --> ESP32 input
```

Each mat is a dry, normally-open contact switch on a long wire run, isolated by
an H11L1M. The optocoupler output is open-collector with an **external** pull-up
to 3.3 V, so idle (unpressed) = HIGH and stomped = LOW: the input is
**active-low**. See the optocoupler schematic for the reasoning behind its
implementation.

The isolation stage already provides that pull-up, so the input uses a plain
`INPUT`. Set `MAT_ENABLE_INTERNAL_PULLUP` to `true` only as a failsafe if you
suspect the external pull-up. The internal ~45 kΩ in parallel is harmless but
shifts the idle threshold slightly.

Index order defines the mat numbering used everywhere else: `MAT_INPUT_PINS[i]`
is answered by `MEDIA_TRIGGER_PINS[i]`, `LIGHT_TRIGGER_PINS[i]` and
`VIDEO_LENGTH_MS[i]` (same index).

### Debounce timing: three independent knobs

The three timing knobs are intentionally **not** collapsed into one value, because
each one rejects a different failure mode. The defaults are sane starting points.
Tune them on the real mat with `SERIAL_LOG_EVENTS` on: increase them if you see
double triggers, decrease them if stomps are missed.

| Knob              | Meaning                                                                                                                                                                                                                                                                |
| ----------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `MAT_DEBOUNCE_MS` | The input must stay continuously active for this long before we **believe** the press began. Rejects fast edge chatter from the contact/optocoupler. Sets when `pressed()` flips true.                                                                                 |
| `MAT_MIN_ON_MS`   | The press must remain active at least this long (measured from the first edge) before it **counts** as one event. Rejects short spikes that survive debounce. This is also the event latency, so keep it small for snappy triggering. **Must be ≥ `MAT_DEBOUNCE_MS`.** |
| `MAT_REARM_MS`    | After release, the input must read inactive continuously for this long before the **next** press can register. This is the cooldown that stops a single bouncy release from re-triggering, and it also gates boot-while-pressed.                                       |

### Boot safety

`MatInput` starts in `WAIT_FOR_RELEASE`, so a mat already held down at power-on
never produces a spurious event. The detector arms only after a confirmed clean
release.

### Fail-closed detection

A mat "fails closed" when its contact welds shut, the mat is physically stuck
down, or the long wire run shorts. The optocoupler output is then held LOW
(active) indefinitely. No real stomp lasts anywhere near this long, so if a mat's
input stays **continuously** active for `MAT_STUCK_MS`, the mat is flagged
**faulted**:

- the detector stops emitting stomp events for that mat;
- `pressed()` and `eventFired()` go quiet and `faulted()` reads true;
- the sketch forces all of that mat's outputs (media and light) back to idle and
  logs the fault.

The mat recovers on its own once its line reads inactive (HIGH) continuously for
`MAT_FAULT_RECOVER_MS`. It then re-arms through the normal boot-safe
`WAIT_FOR_RELEASE` path.

`MAT_STUCK_MS` must be comfortably longer than the longest legitimate stomp.

### Output triggers

Each validated stomp fires the output banks simultaneously, one output per mat
in each bank: media (BrightSign) and light strip (QuinLED). Every bank behaves
identically. The line idles HIGH and is pulsed LOW for `OUTPUT_PULSE_MS`,
because the downstream devices trigger on a LOW input.

Within every bank, index `i` is driven by `MAT_INPUT_PINS[i]`, so mat 1 drives
`{MEDIA[0], LIGHT[0]}`, and so on.

**Wiring:** each ESP32 GPIO goes to the downstream device's GPIO input, plus a
**common ground** to every device.

**Audio (removed):** an audio bank was added at first to test a polyphonic audio
module (SparkFun + Robertsonics WAV Trigger). It was later removed because the
BrightSign can handle audio. GPIO25/26/27 are left reserved for it. To
bring audio back, re-add `AUDIO_TRIGGER_PINS[] = {25, 26, 27}` plus its
`static_assert`, and add a `BANK_AUDIO` entry to the sketch's `OUTPUT_BANK_PINS`
table.

### Retrigger lockout

Each mat plays an animation video of a different length. On the **first**
validated stomp, that mat's clip is triggered and **every** mat input is then
ignored until the clip has finished. That way a video always plays
start-to-finish, with no danger of it being cut off or re-triggered. The lockout
is global (it covers all mats) and is measured from the moment of the trigger:

```
lockout = VIDEO_LENGTH_MS[i] + RETRIGGER_HEADROOM_MS
```

The headroom absorbs player start-up latency and transitions, and adds a short
beat before the exhibit re-arms. Set `VIDEO_LENGTH_MS[]` to the real clip
durations.

A stomp during the lockout is discarded, not queued. The sketch still consumes
each mat's event every pass, so nothing can fire the instant the lockout ends.

**This is not the same mechanism as `MAT_REARM_MS`.** `MAT_REARM_MS` is a
low-level debounce cooldown: the minimum continuous off-time before **one** mat's
detector re-arms. `RETRIGGER_HEADROOM_MS` is the high-level pad added on top of
the video length for the **global** lockout.

### Watchdog

The hardware task watchdog (TWDT) watches the main loop task. `loop()` is fully
non-blocking, so it feeds the watchdog every pass, in well under a millisecond.
If anything ever wedges the main task past `WDT_TIMEOUT_MS` (a hung peripheral
call, a stray infinite loop), the watchdog panics and resets the board. The
exhibit recovers on its own instead of hanging until someone power-cycles it.

### `MatInput` in brief

`MatInput` owns nothing but its debounce state machine. It answers one question,
"did a clean, validated stomp just happen?", with no dependency on Serial, the
outputs, or any other module. Create one per mat and give each its own GPIO:

```cpp
MatInput mat;
void setup() { mat.begin(MAT_INPUT_PINS[0]); }
void loop() {
  mat.update();                 // call as often as possible; never blocks
  if (mat.eventFired()) { ... } // fires exactly once per validated stomp
}
```
