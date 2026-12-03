#pragma once
/**
 * Config.h
 *
 * Single source of truth for pins, polarity, and timing. Everything you might
 * tune on the bench lives here; the reasoning behind each value is in
 * docs/firmware.md.
 */

#include <Arduino.h>

// ===================== Mat triggers (optocoupler inputs) ==================
// Index i is mat i everywhere: input, media/light outputs, and video length.
constexpr uint8_t MAT_INPUT_PINS[] = {
    13, // hatchling
    14, // juvenile
    15  // adult
};
constexpr uint8_t MAT_COUNT =
    sizeof(MAT_INPUT_PINS) / sizeof(MAT_INPUT_PINS[0]);

// pressed = LOW because the external pull-up idles the line HIGH.
constexpr bool MAT_ACTIVE_LOW = true;

// The opto board has its own pull-up; the internal one is a failsafe only.
constexpr bool MAT_ENABLE_INTERNAL_PULLUP = false;

// Three independent knobs, each rejecting a different failure mode. Double
// triggers -> increase; missed stomps -> decrease.
constexpr uint16_t MAT_DEBOUNCE_MS = 10; // edge stability window
constexpr uint16_t MAT_MIN_ON_MS = 30;   // min dwell to count (>= debounce)
constexpr uint16_t MAT_REARM_MS = 80;    // min off-time before re-arming

// ===================== Fault detection (fail-closed) ======================
// No real stomp lasts MAT_STUCK_MS: a line held active that long is a welded
// contact, a stuck mat, or a shorted run. Keep it well above any real stomp.
constexpr uint32_t MAT_STUCK_MS = 10000;       // continuous-active -> fault
constexpr uint32_t MAT_FAULT_RECOVER_MS = 500; // continuous-clear -> recovered

// ===================== Downstream trigger outputs =========================
// Each stomp pulses that mat's media and light lines LOW together. Devices must
// take 3.3 V logic and share ground with the ESP32.
// NOTE: GPIO25/26/27 are reserved for the removed audio bank; do not reuse.
constexpr uint8_t MEDIA_TRIGGER_PINS[] = {
    21, // hatchling
    22, // juvenile
    23  // adult
}; // BrightSign media player
constexpr uint8_t LIGHT_TRIGGER_PINS[] = {
    16, // hatchling
    17, // juvenile
    18  // adult
}; // QuinLED controller

static_assert(sizeof(MEDIA_TRIGGER_PINS) / sizeof(MEDIA_TRIGGER_PINS[0]) ==
                  MAT_COUNT,
              "media bank needs exactly one output per mat");
static_assert(sizeof(LIGHT_TRIGGER_PINS) / sizeof(LIGHT_TRIGGER_PINS[0]) ==
                  MAT_COUNT,
              "light bank needs exactly one output per mat");

constexpr bool OUTPUT_TRIGGER_ACTIVE_LOW = true; // all banks fire on LOW
constexpr uint16_t OUTPUT_PULSE_MS = 200;        // LOW pulse width per trigger

// ===================== Retrigger lockout (per-mat video lengths) ==========
// After a stomp, ALL mats are ignored for VIDEO_LENGTH_MS[i] +
// RETRIGGER_HEADROOM_MS so the clip always plays to the end. Set these to the
// real clip durations. (Not the same as MAT_REARM_MS, a per-mat debounce.)
constexpr uint32_t VIDEO_LENGTH_MS[] = {
    13000, // hatchling footprint mat clip length
    17000, // juvenile footprint mat clip length
    22000, // adult footprint mat clip length
};
static_assert(sizeof(VIDEO_LENGTH_MS) / sizeof(VIDEO_LENGTH_MS[0]) == MAT_COUNT,
              "one video length per mat");

// Absorbs player start-up latency and adds a beat before the exhibit re-arms.
constexpr uint32_t RETRIGGER_HEADROOM_MS = 1000;

// ===================== Watchdog ===========================================
// Resets the board if loop() (normally well under 1 ms) stalls this long.
constexpr uint32_t WDT_TIMEOUT_MS = 5000;

// ===================== Serial =============================================
constexpr uint32_t SERIAL_BAUD = 115200;
constexpr bool SERIAL_LOG_EVENTS = true; // concise per-stomp log line
