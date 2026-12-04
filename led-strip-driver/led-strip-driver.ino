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

// Which mat's video this board's strip accompanies.
enum class Mat : uint8_t { HATCHLING, JUVENILE, ADULT };

// ===== SET PER INSTALLATION - see docs/firmware.md "Per-board builds" =====
constexpr Mat BOARD_MAT = Mat::ADULT;

// ===================== LED strip ==========================================
constexpr uint16_t NUM_LEDS = 152;
constexpr uint8_t LED_DATA_PIN = 3; // QuinLED Dig-Uno LED data output
#define LED_TYPE WS2815
#define COLOR_ORDER GRB
constexpr uint8_t BRIGHTNESS_PCT = 75; // master brightness, percent

// Idle glow and snake colors. IDLE_COLOR is a warm, slightly-amber white; tune
// the green/blue channels down for more amber, up for cooler white.
const CRGB IDLE_COLOR = CRGB(255, 120, 40);
const CRGB SNAKE_COLOR = CRGB::Red;

// ===================== Snake animation ====================================

// leading-pixel speed, pixels/sec (higher = faster)
constexpr float SNAKE_SPEED_PPS = 100.0f;
constexpr uint8_t TARGET_FPS = 120; // render cap

// ===================== Per-board cycle length (compile-time) =============
// One cycle = snake wipe + full-red hold + fade; the hold fills whatever the
// wipe and fade leave. Each cycle is its mat's clip minus 1 s, so the strip is
// back to idle before the video ends. Index-matched to Mat.
constexpr uint32_t VIDEO_LENGTHS_MS[] = {
    12000, // hatchling (13 s clip)
    16000, // juvenile (17 s clip)
    21000, // adult (22 s clip)
};
static_assert(sizeof(VIDEO_LENGTHS_MS) / sizeof(VIDEO_LENGTHS_MS[0]) ==
                  static_cast<size_t>(Mat::ADULT) + 1,
              "one cycle length per mat");

// This board's full animation cycle.
constexpr uint32_t TOTAL_CYCLE_MS =
    VIDEO_LENGTHS_MS[static_cast<size_t>(BOARD_MAT)];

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
  for (uint32_t cycle_ms : VIDEO_LENGTHS_MS) {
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

constexpr uint16_t FRAME_INTERVAL_MS = 1000 / TARGET_FPS;

// ===================== Mat trigger input ==================================
// GPIO32 is wired to this mat's light-trigger output on the show controller
// (GPIO16/17/18), which idles HIGH and pulses LOW for 200 ms per stomp.
#define MAT_INPUT_PIN 32
constexpr bool MAT_ACTIVE_LOW = true;
// Holds the line idle (HIGH) if the trigger wire comes loose
constexpr bool MAT_USE_INTERNAL_PULLUP = true;

// The show controller's three debounce knobs (docs/firmware.md), with a longer
// re-arm. MAT_MIN_ON_MS must be >= MAT_DEBOUNCE_MS.
constexpr uint16_t MAT_DEBOUNCE_MS = 10; // edge stability window
constexpr uint16_t MAT_MIN_ON_MS = 30;   // min dwell to count
constexpr uint16_t MAT_REARM_MS = 1000;  // min off-time before re-arming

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
    pinMode(pin_, MAT_USE_INTERNAL_PULLUP ? INPUT_PULLUP : INPUT);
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
      } else if (now - t_mark_ >= MAT_REARM_MS) {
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
      } else if (now - t_mark_ >= MAT_DEBOUNCE_MS) {
        state_ = PressConfirm;
      }
      break;

    case PressConfirm: // min-on measured from the first edge
      if (!active) {
        t_mark_ = now;
        state_ = WaitForRelease; // released too soon -> too short
      } else if (now - t_mark_ >= MAT_MIN_ON_MS) {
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
    return MAT_ACTIVE_LOW ? (level == LOW) : (level == HIGH);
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

// ===================== Runtime state ======================================
CRGB leds[NUM_LEDS];
MatTrigger mat;

enum Mode : uint8_t { IDLE, SNAKE, SNAKE_HOLD, FADE_TO_IDLE };
Mode mode = IDLE;

float snakeHead = 0.0f;   // leading-pixel position, fractional
uint32_t lastFrameMs = 0; // last rendered frame timestamp
uint32_t holdStart = 0;   // full-red dwell start timestamp
uint32_t fadeStart = 0;   // fade-to-idle start timestamp

// Paint the whole strip with the amber idle glow.
void renderIdle() {
  fill_solid(leds, NUM_LEDS, IDLE_COLOR);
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
  if (dtMs < FRAME_INTERVAL_MS)
    return;
  lastFrameMs = now;

  snakeHead += SNAKE_SPEED_PPS * (dtMs / 1000.0f);

  int head = (int)snakeHead;
  bool reachedEnd = false;
  if (head >= NUM_LEDS - 1) {
    head = NUM_LEDS - 1;
    reachedEnd = true;
  }

  for (int i = 0; i < NUM_LEDS; ++i) {
    leds[i] = (i <= head) ? SNAKE_COLOR : IDLE_COLOR;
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
  if (dtMs < FRAME_INTERVAL_MS)
    return;
  lastFrameMs = now;

  const uint32_t elapsed = now - fadeStart;
  if (elapsed >= FADE_TO_IDLE_MS) {
    mode = IDLE;
    renderIdle();
    return;
  }

  // 0 -> full red, 255 -> full idle color.
  const uint8_t amount = (uint8_t)(elapsed * 255UL / FADE_TO_IDLE_MS);
  fill_solid(leds, NUM_LEDS, blend(SNAKE_COLOR, IDLE_COLOR, amount));
  FastLED.show();
}

void setup() {
  FastLED.addLeds<LED_TYPE, LED_DATA_PIN, COLOR_ORDER>(leds, NUM_LEDS);
  FastLED.setBrightness((255 * BRIGHTNESS_PCT) / 100);

  mat.begin(MAT_INPUT_PIN);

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
    if (now - holdStart >= FULL_RED_HOLD_MS) {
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
