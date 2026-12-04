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
 *   - Animation, timing and per-board builds: docs/firmware.md
 *
 * (c) Thanksgiving Point Exhibits Electronics Team — 2026
 */

#include <FastLED.h>

#include "src/Config.h"

/*
 * MatTrigger — non-blocking, debounced press detector for one active-low input.
 * Fires eventFired() exactly once per validated stomp. begin() starts in
 * WaitForRelease so a mat held at power-on never produces a spurious trigger.
 * Same state machine as show-controller's MatInput, minus fault detection.
 */
class MatTrigger {
public:
  void begin(uint8_t pin) {
    pin_ = pin;
    pinMode(pin_, config::MAT_USE_INTERNAL_PULLUP ? INPUT_PULLUP : INPUT);
    state_ = WaitForRelease;
    event_ = false;
    t_mark_ = millis();
  }

  // Advance the state machine. Non-blocking; call every loop.
  void update() {
    const uint32_t now = millis();
    const bool active = rawActive();

    switch (state_) {
    case WaitForRelease: // boot-safe entry + cooldown; needs continuous release
      if (active) {
        t_mark_ = now;
      } else if (now - t_mark_ >= config::MAT_REARM_MS) {
        state_ = Armed;
      }
      break;

    case Armed:
      if (active) { // first active edge
        t_mark_ = now;
        state_ = PressDebounce;
      }
      break;

    case PressDebounce:
      if (!active) {
        state_ = Armed; // dropped during debounce -> chatter
      } else if (now - t_mark_ >= config::MAT_DEBOUNCE_MS) {
        state_ = PressConfirm;
      }
      break;

    case PressConfirm: // min-on measured from the first edge
      if (!active) {
        t_mark_ = now;
        state_ = WaitForRelease; // released too soon -> too short
      } else if (now - t_mark_ >= config::MAT_MIN_ON_MS) {
        event_ = true; // VALIDATED STOMP — latch the event
        state_ = Held;
      }
      break;

    case Held:
      if (!active) {
        t_mark_ = now; // begin cooldown
        state_ = WaitForRelease;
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

  enum State : uint8_t {
    WaitForRelease,
    Armed,
    PressDebounce,
    PressConfirm,
    Held
  };

  uint8_t pin_ = 0;
  State state_ = WaitForRelease;
  bool event_ = false;
  uint32_t t_mark_ = 0;
};

// ----- RUNTIME STATE -----
CRGB leds[config::NUM_LEDS];
MatTrigger mat;

enum Mode : uint8_t { IDLE, SNAKE, SNAKE_HOLD, FADE_TO_IDLE };
Mode mode = IDLE;

float snakeHead = 0.0f;   // leading-pixel position, fractional
uint32_t lastFrameMs = 0; // last rendered frame timestamp
uint32_t holdStart = 0;   // full-red dwell start timestamp
uint32_t fadeStart = 0;   // fade-to-idle start timestamp

// Paint the whole strip with the amber idle glow.
void renderIdle() {
  fill_solid(leds, config::NUM_LEDS, config::IDLE_COLOR);
  FastLED.show();
}

// Begin the red snake wipe from the first pixel.
void startSnake(uint32_t now) {
  mode = SNAKE;
  snakeHead = 0.0f;
  lastFrameMs = now;
}

// Advance and draw one snake frame: pixels at/behind the head are red, pixels
// ahead of it keep the amber idle glow. Transitions to SNAKE_HOLD at the end.
void updateSnake(uint32_t now) {
  const uint32_t dtMs = now - lastFrameMs;
  if (dtMs < config::FRAME_INTERVAL_MS)
    return;
  lastFrameMs = now;

  snakeHead += config::SNAKE_SPEED_PPS * (dtMs / 1000.0f);

  int head = (int)snakeHead;
  bool reachedEnd = false;
  if (head >= config::NUM_LEDS - 1) {
    head = config::NUM_LEDS - 1;
    reachedEnd = true;
  }

  for (int i = 0; i < config::NUM_LEDS; ++i) {
    leds[i] = (i <= head) ? config::SNAKE_COLOR : config::IDLE_COLOR;
  }
  FastLED.show();

  if (reachedEnd) {
    mode = SNAKE_HOLD;
    holdStart = now;
  }
}

// Cross-fade the whole strip from full red back to the amber idle glow over
// FADE_TO_IDLE_MS, then settle into IDLE. The strip is uniform here, so one
// blended color fills every pixel.
void updateFade(uint32_t now) {
  const uint32_t dtMs = now - lastFrameMs;
  if (dtMs < config::FRAME_INTERVAL_MS)
    return;
  lastFrameMs = now;

  const uint32_t elapsed = now - fadeStart;
  if (elapsed >= config::FADE_TO_IDLE_MS) {
    mode = IDLE;
    renderIdle();
    return;
  }

  // 0 -> full red, 255 -> full idle color.
  const uint8_t amount = (uint8_t)(elapsed * 255UL / config::FADE_TO_IDLE_MS);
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
  const uint32_t now = millis();

  mat.update();
  const bool stomped = mat.eventFired();

  switch (mode) {
  case IDLE:
    if (stomped)
      startSnake(now); // stomps during animation are ignored
    break;

  case SNAKE:
    updateSnake(now);
    break;

  case SNAKE_HOLD:
    // Full-red hold: `stomped` is still consumed above but deliberately
    // ignored here, so no input can retrigger until the timer elapses.
    if (now - holdStart >= config::FULL_RED_HOLD_MS) {
      mode = FADE_TO_IDLE;
      fadeStart = now;
      lastFrameMs = now;
    }
    break;

  case FADE_TO_IDLE:
    // Smooth return to idle; stomps remain ignored until the fade completes.
    updateFade(now);
    break;
  }
}
