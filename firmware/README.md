# Firmware Design Notes

The reasoning behind both sketches, so the source comments can stay short. Pins
and values live in each sketch's `src/Config.h`.

## Show controller (`show-controller/`)

### Inputs

Each mat is a dry, normally open contact at the end of a long cable, isolated by
an H11L1M on the
[opto board](../hardware/README.md#output-a-schmitt-trigger-optocoupler). The
board's 2.2 kΩ pull-up idles each line HIGH, so a stomp reads LOW (active-low)
and the pin is a plain `INPUT`. `MAT_ENABLE_INTERNAL_PULLUP` adds the ESP32's
pull-up as a failsafe; it is harmless in parallel with the board's.

Index `i` is mat `i` everywhere: its input, its media and light outputs and its
video length.

### Debouncing: `MatInput`

One `MatInput` per mat. `update()` runs every loop without blocking, and
`eventFired()` returns true once per validated stomp. It knows nothing about
Serial or the outputs.

```mermaid
stateDiagram-v2
  [*] --> WAIT_FOR_RELEASE : begin()
  WAIT_FOR_RELEASE --> ARMED : released for 80 ms
  ARMED --> PRESS_DEBOUNCE : pressed
  PRESS_DEBOUNCE --> ARMED : released (chatter)
  PRESS_DEBOUNCE --> PRESS_CONFIRM : pressed for 10 ms
  PRESS_CONFIRM --> WAIT_FOR_RELEASE : released (too short)
  PRESS_CONFIRM --> HELD : pressed for 30 ms, event fires
  HELD --> WAIT_FOR_RELEASE : released
  WAIT_FOR_RELEASE --> FAULTED : pressed for 10 s
  HELD --> FAULTED : pressed for 10 s
  FAULTED --> WAIT_FOR_RELEASE : released for 500 ms
```

The three debounce timings each reject a different failure, so each can be tuned
on its own:

| Setting           | Value | Rejects                                                                                                                |
| ----------------- | ----- | ---------------------------------------------------------------------------------------------------------------------- |
| `MAT_DEBOUNCE_MS` | 10 ms | Contact chatter: the line must stay pressed this long before the press is believed.                                    |
| `MAT_MIN_ON_MS`   | 30 ms | Short spikes: a press must last this long from its first edge. It is also the trigger latency; keep it ≥ the debounce. |
| `MAT_REARM_MS`    | 80 ms | Bouncy releases: the line must stay released this long before the next press can count.                                |

Tune them on the real mat with the serial log open: raise them for double
triggers, lower them for missed stomps.

**Boot safety.** `MatInput` starts in `WAIT_FOR_RELEASE`, so a mat held down at
power-on never fires. It arms only after a clean release.

**Fail-closed.** A welded contact, a stuck mat or a shorted cable holds the line
LOW. After `MAT_STUCK_MS` (10 s) of continuous press, far longer than any stomp,
the mat is `FAULTED`: it fires nothing, and the sketch forces its outputs idle
and logs `FAULT:`. Once the line reads released for `MAT_FAULT_RECOVER_MS` (500
ms), the mat re-arms through `WAIT_FOR_RELEASE` and logs `RECOVERED:`.

### Outputs

A validated stomp pulses that mat's media (BrightSign) and light (Dig-Uno) lines
LOW together for `OUTPUT_PULSE_MS` (200 ms); both devices trigger on LOW. Pulses
are timed by polling, not `delay()`, so the mats are still read during one.

GPIO25–27 are reserved for an audio bank that was removed once the BrightSign
took over audio. To restore it, add `AUDIO_TRIGGER_PINS[] = {25, 26, 27}` and
its `static_assert` to `Config.h`, then add `BANK_AUDIO` to `OutputBankId` and
the pins to `OUTPUT_BANK_PINS` in the sketch.

### Retrigger lockout

The first validated stomp wins. Every mat is then ignored for that mat's clip
plus headroom, 14, 18 or 23 s:

```
lockout = VIDEO_LENGTH_MS[i] + RETRIGGER_HEADROOM_MS
```

The 1 s headroom covers the player's start-up and adds a beat before the exhibit
re-arms. Stomps during the lockout are discarded, not queued: each mat's event
is still read every pass, so nothing fires the instant the lockout ends. Faults
are still handled during a lockout. (`MAT_REARM_MS` is unrelated: it is one
mat's debounce cooldown.)

### Watchdog

`loop()` never blocks, so it feeds the task watchdog every pass. If it stalls
for `WDT_TIMEOUT_MS` (5 s), the watchdog resets the board and the exhibit
recovers on its own.

### Serial log

Logging goes through `Debug.h` at 115200 baud and ships enabled
(`DEBUG_LEVEL 1`), because the `FAULT:` and `RECOVERED:` lines are maintenance
tools. `SERIAL_LOG_EVENTS` adds one line per stomp; `DEBUG_LEVEL 0` compiles all
output out.

## LED strip driver (`led-strip-driver/`)

Each mat's Dig-Uno drives a 152-pixel WS2815 strip. It holds an amber idle glow.
On a trigger, a red "snake" wipes down the strip, the strip holds full red, then
it cross-fades back to amber. Triggers during the cycle are ignored.

### Trigger input

GPIO32 takes this mat's light trigger from the show controller (GPIO16, 17 or
18). `MatTrigger` debounces it with `MatInput`'s state machine, minus `FAULTED`
and with a 1000 ms re-arm; the 200 ms pulse easily clears its 30 ms minimum. The
internal pull-up holds the line idle if the trigger wire comes loose.

### Animation cycle

The hold fills whatever the wipe and fade leave, so each cycle has a fixed
length:

```
TOTAL_CYCLE_MS = SNAKE_WIPE_MS + FULL_RED_HOLD_MS + FADE_TO_IDLE_MS
SNAKE_WIPE_MS  = (NUM_LEDS - 1) / SNAKE_SPEED_PPS  = 151 px / 100 px/s = 1510 ms
```

| `BOARD_MAT`      | Clip | Cycle | Hold    |
| ---------------- | ---- | ----- | ------- |
| `Mat::HATCHLING` | 13 s | 12 s  | 9.49 s  |
| `Mat::JUVENILE`  | 17 s | 16 s  | 13.49 s |
| `Mat::ADULT`     | 22 s | 21 s  | 18.49 s |

Each cycle ends 1 s before its clip, and the show controller's lockout ends 1 s
after it, so the strip has been idle for 2 s when the mats re-arm.

### Per-board builds

One sketch serves all three boards: `BOARD_MAT` at the top of
`led-strip-driver/src/Config.h` picks the cycle. The committed value is
`Mat::ADULT`. To flash a board:

1. Set `BOARD_MAT` to `Mat::HATCHLING`, `Mat::JUVENILE` or `Mat::ADULT`.
2. Build and upload:
   `arduino-cli compile --upload -p <port> firmware/led-strip-driver`.
3. Tag it, one tag per board:
   `git tag -a deploy/<date>-led-hatchling -m "flashed to hatchling LED board"`.
   The tag marks the commit; its name records the mat.
4. Restore the committed value:
   `git checkout -- firmware/led-strip-driver/src/Config.h`.

Every build checks all three cycle lengths, so a cycle too short for the wipe
and fade fails to compile whichever board you build.
