#pragma once
/**
 * Config.h
 *
 * Single source of truth for this board's variant, the strip, the animation
 * timing and the trigger input. The reasoning behind each value is in
 * firmware/README.md.
 */

#include <FastLED.h>

namespace config {

// Which mat's video this board's strip accompanies.
enum class Mat : uint8_t { HATCHLING, JUVENILE, ADULT };

// ===== SET PER INSTALLATION - see firmware/README.md "Per-board builds" =====
constexpr Mat BOARD_MAT = Mat::ADULT;

// ----- LED STRIP -----
constexpr uint16_t NUM_LEDS = 152;
constexpr uint8_t LED_DATA_PIN = 3; // QuinLED Dig-Uno LED data output
constexpr EOrder COLOR_ORDER = GRB;
// NOTE: a macro, not constexpr: FastLED takes the chipset as a class template.
#define LED_TYPE WS2815

constexpr uint8_t BRIGHTNESS_PCT = 75; // master brightness, percent
constexpr uint8_t BRIGHTNESS = (255 * BRIGHTNESS_PCT) / 100; // FastLED's 0-255

// Idle glow and snake colors. IDLE_COLOR is a warm, slightly-amber white; tune
// the green/blue channels down for more amber, up for cooler white.
const CRGB IDLE_COLOR = CRGB(255, 120, 40);
const CRGB SNAKE_COLOR = CRGB::Red;

// ----- SNAKE ANIMATION -----
// leading-pixel speed, pixels/sec (higher = faster)
constexpr float SNAKE_SPEED_PPS = 100.0f;
constexpr uint8_t TARGET_FPS = 120; // render cap
constexpr uint16_t FRAME_INTERVAL_MS = 1000 / TARGET_FPS;

// ----- PER-BOARD CYCLE LENGTH -----
// One cycle = snake wipe + full-red hold + fade; the hold fills whatever the
// wipe and fade leave. Each cycle is its mat's clip minus 1 s, so the strip is
// back to idle before the video ends. Index-matched to Mat.
constexpr uint32_t CYCLE_LENGTHS_MS[] = {
    12000, // hatchling (13 s clip)
    16000, // juvenile (17 s clip)
    21000, // adult (22 s clip)
};
static_assert(sizeof(CYCLE_LENGTHS_MS) / sizeof(CYCLE_LENGTHS_MS[0]) ==
                  static_cast<size_t>(Mat::ADULT) + 1,
              "one cycle length per mat");

// This board's full animation cycle.
constexpr uint32_t TOTAL_CYCLE_MS =
    CYCLE_LENGTHS_MS[static_cast<size_t>(BOARD_MAT)];

// Smooth cross-fade from full red back to the amber idle glow at the end of the
// cycle. This is carved out of TOTAL_CYCLE_MS, not added on top.
constexpr uint32_t FADE_TO_IDLE_MS = 1000;

// Nominal time for the head to travel the strip (head goes from pixel 0 to
// NUM_LEDS-1 at SNAKE_SPEED_PPS); the rest of the budget is the full-red hold.
constexpr uint32_t SNAKE_WIPE_MS =
    (uint32_t)((NUM_LEDS - 1) / SNAKE_SPEED_PPS * 1000.0f);

// Checks every mat's cycle, not only BOARD_MAT's, so any one build proves all
// three boards fit.
constexpr bool everyCycleFits() {
  for (uint32_t cycle_ms : CYCLE_LENGTHS_MS) {
    if (SNAKE_WIPE_MS + FADE_TO_IDLE_MS > cycle_ms) {
      return false;
    }
  }
  return true;
}
static_assert(everyCycleFits(),
              "a mat's cycle is shorter than the snake wipe + fade; raise its "
              "length or the snake speed");

constexpr uint32_t FULL_RED_HOLD_MS =
    TOTAL_CYCLE_MS - SNAKE_WIPE_MS - FADE_TO_IDLE_MS;

// ----- TRIGGER INPUT -----
// GPIO32 is wired to this mat's light-trigger output on the show controller
// (GPIO16/17/18), which idles HIGH and pulses LOW for 200 ms per stomp.
constexpr uint8_t MAT_INPUT_PIN = 32;
constexpr bool MAT_ACTIVE_LOW = true;
// Holds the line idle (HIGH) if the trigger wire comes loose
constexpr bool MAT_USE_INTERNAL_PULLUP = true;

// The show controller's three debounce knobs (firmware/README.md), with a
// longer re-arm. MAT_MIN_ON_MS must be >= MAT_DEBOUNCE_MS.
constexpr uint16_t MAT_DEBOUNCE_MS = 10; // edge stability window
constexpr uint16_t MAT_MIN_ON_MS = 30;   // min dwell to count
constexpr uint16_t MAT_REARM_MS = 1000;  // min off-time before re-arming

} // namespace config
