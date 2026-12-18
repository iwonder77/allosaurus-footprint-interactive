/**
 * Interactive: Allosaurus Footprint Interactive
 * File: led-strip-driver.ino
 *
 * Description:
 * LED strip driver, one board per mat. Holds a warm amber idle glow and, when
 * the show controller signals this mat's stomp, wipes the strip red, holds,
 * then fades back to idle.
 *
 * Author: Isai Sanchez
 * Date: 7-22-2026
 * Board: QuinLED Dig-Uno (ESP32)
 * Notes:
 *   - Input: GPIO32, driven by this mat's show-controller light trigger.
 *   - Strip: WS2815, 152 pixels.
 *   - Animation, timing and per-board builds: firmware/README.md
 *
 * (c) Thanksgiving Point Exhibits Electronics Team — 2026
 */

#include <FastLED.h>

#include "src/Config.h"

/*
 * MatTrigger — non-blocking, debounced press detector for one active-low input.
 * Fires eventFired() exactly once per validated stomp. begin() starts in
 * WAIT_FOR_RELEASE so a mat held at power-on never produces a spurious trigger.
 * Same state machine as show-controller's MatInput, minus fault detection.
 */
class MatTrigger {
public:
  void begin(uint8_t pin) {
    pin_ = pin;
    pinMode(pin_, config::MAT_USE_INTERNAL_PULLUP ? INPUT_PULLUP : INPUT);
    state_ = State::WAIT_FOR_RELEASE;
    event_ = false;
    t_mark_ms_ = millis();
  }

  // Advance the state machine. Non-blocking; call every loop.
  void update() {
    const uint32_t now_ms = millis();
    const bool active = rawActive();

    switch (state_) {
    case State::WAIT_FOR_RELEASE:
      // Boot-safe entry + cooldown: needs a continuous release.
      if (active) {
        t_mark_ms_ = now_ms;
      } else if (now_ms - t_mark_ms_ >= config::MAT_REARM_MS) {
        state_ = State::ARMED;
      }
      break;

    case State::ARMED:
      if (active) { // first active edge
        t_mark_ms_ = now_ms;
        state_ = State::PRESS_DEBOUNCE;
      }
      break;

    case State::PRESS_DEBOUNCE:
      if (!active) {
        state_ = State::ARMED; // dropped during debounce -> chatter
      } else if (now_ms - t_mark_ms_ >= config::MAT_DEBOUNCE_MS) {
        state_ = State::PRESS_CONFIRM;
      }
      break;

    case State::PRESS_CONFIRM: // min-on measured from the first edge
      if (!active) {
        t_mark_ms_ = now_ms;
        state_ = State::WAIT_FOR_RELEASE; // released too soon -> too short
      } else if (now_ms - t_mark_ms_ >= config::MAT_MIN_ON_MS) {
        event_ = true; // VALIDATED STOMP — latch the event
        state_ = State::HELD;
      }
      break;

    case State::HELD:
      if (!active) {
        t_mark_ms_ = now_ms; // begin cooldown
        state_ = State::WAIT_FOR_RELEASE;
      }
      break;
    }
  }

  // True exactly once per validated stomp; reading it clears the latch.
  bool eventFired() {
    if (event_) {
      event_ = false;
      return true;
    }
    return false;
  }

private:
  bool rawActive() const {
    const int level = digitalRead(pin_);
    return config::MAT_ACTIVE_LOW ? (level == LOW) : (level == HIGH);
  }

  enum class State : uint8_t {
    WAIT_FOR_RELEASE,
    ARMED,
    PRESS_DEBOUNCE,
    PRESS_CONFIRM,
    HELD
  };

  uint8_t pin_ = 0;
  State state_ = State::WAIT_FOR_RELEASE;
  bool event_ = false;
  uint32_t t_mark_ms_ = 0;
};

// ----- RUNTIME STATE -----
CRGB leds[config::NUM_LEDS];
MatTrigger mat;

enum class Mode : uint8_t { IDLE, SNAKE, SNAKE_HOLD, FADE_TO_IDLE };
Mode mode = Mode::IDLE;

float snake_head_px = 0.0f; // leading-pixel position, fractional
uint32_t last_frame_ms = 0; // last rendered frame timestamp
uint32_t hold_start_ms = 0; // full-red dwell start timestamp
uint32_t fade_start_ms = 0; // fade-to-idle start timestamp

// Paint the whole strip with the amber idle glow.
void renderIdle() {
  fill_solid(leds, config::NUM_LEDS, config::IDLE_COLOR);
  FastLED.show();
}

// Begin the red snake wipe from the first pixel.
void startSnake(uint32_t now_ms) {
  mode = Mode::SNAKE;
  snake_head_px = 0.0f;
  last_frame_ms = now_ms;
}

// Advance and draw one snake frame: pixels at/behind the head are red, pixels
// ahead of it keep the amber idle glow. Transitions to SNAKE_HOLD at the end.
void updateSnake(uint32_t now_ms) {
  const uint32_t dt_ms = now_ms - last_frame_ms;
  if (dt_ms < config::FRAME_INTERVAL_MS)
    return;
  last_frame_ms = now_ms;

  snake_head_px += config::SNAKE_SPEED_PPS * (dt_ms / 1000.0f);

  int head = (int)snake_head_px;
  bool reached_end = false;
  if (head >= config::NUM_LEDS - 1) {
    head = config::NUM_LEDS - 1;
    reached_end = true;
  }

  for (int i = 0; i < config::NUM_LEDS; ++i) {
    leds[i] = (i <= head) ? config::SNAKE_COLOR : config::IDLE_COLOR;
  }
  FastLED.show();

  if (reached_end) {
    mode = Mode::SNAKE_HOLD;
    hold_start_ms = now_ms;
  }
}

// Cross-fade the whole strip from full red back to the amber idle glow over
// FADE_TO_IDLE_MS, then settle into IDLE. The strip is uniform here, so one
// blended color fills every pixel.
void updateFade(uint32_t now_ms) {
  const uint32_t dt_ms = now_ms - last_frame_ms;
  if (dt_ms < config::FRAME_INTERVAL_MS)
    return;
  last_frame_ms = now_ms;

  const uint32_t elapsed_ms = now_ms - fade_start_ms;
  if (elapsed_ms >= config::FADE_TO_IDLE_MS) {
    mode = Mode::IDLE;
    renderIdle();
    return;
  }

  // 0 -> full red, 255 -> full idle color.
  const uint8_t amount =
      (uint8_t)(elapsed_ms * 255UL / config::FADE_TO_IDLE_MS);
  fill_solid(leds, config::NUM_LEDS,
             blend(config::SNAKE_COLOR, config::IDLE_COLOR, amount));
  FastLED.show();
}

void setup() {
  FastLED.addLeds<LED_TYPE, config::LED_DATA_PIN, config::COLOR_ORDER>(
      leds, config::NUM_LEDS);
  FastLED.setBrightness(config::BRIGHTNESS);

  mat.begin(config::MAT_INPUT_PIN);

  renderIdle();
}

void loop() {
  const uint32_t now_ms = millis();

  mat.update();
  const bool stomped = mat.eventFired();

  switch (mode) {
  case Mode::IDLE:
    if (stomped)
      startSnake(now_ms); // stomps during animation are ignored
    break;

  case Mode::SNAKE:
    updateSnake(now_ms);
    break;

  case Mode::SNAKE_HOLD:
    // Full-red hold: `stomped` is still consumed above but deliberately
    // ignored here, so no input can retrigger until the timer elapses.
    if (now_ms - hold_start_ms >= config::FULL_RED_HOLD_MS) {
      mode = Mode::FADE_TO_IDLE;
      fade_start_ms = now_ms;
      last_frame_ms = now_ms;
    }
    break;

  case Mode::FADE_TO_IDLE:
    // Smooth return to idle; stomps remain ignored until the fade completes.
    updateFade(now_ms);
    break;
  }
}
