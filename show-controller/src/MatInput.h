#pragma once

/*
 * MatInput.h — non-blocking, debounced press detector for one active-low opto
 * input (idle HIGH, stomped LOW). One instance per mat.
 *
 * - Boot-safe: a mat already held down at power-on never fires.
 * - Fail-closed: a line stuck active for MAT_STUCK_MS is flagged faulted and
 *   goes quiet until it clears.
 *
 * Timing knobs live in Config.h; the reasoning is in docs/firmware.md.
 */

#include <Arduino.h>
class MatInput {
public:
  // Bind this detector to a GPIO and reset its state machine. Call once in
  // setup(). Polarity and pull-up behaviour come from Config.h (shared across
  // all mats, which are identical hardware).
  void begin(uint8_t pin);

  // Advance the state machine. Non-blocking; uses millis(). Call every loop.
  void update();

  // True exactly once per validated stomp. Reading it clears the latch, so the
  // caller consumes each event exactly once (poll it every loop).
  bool eventFired();

  // Debounced level: true while a stomp is held (after the debounce window).
  bool pressed() const { return pressed_; }

  // True while the mat is flagged failed-closed (line stuck active). No stomp
  // events fire while faulted; clears automatically on recovery.
  bool faulted() const { return state_ == State::Faulted; }

  // Instantaneous, polarity-adjusted raw read. Handy for a startup self-test or
  // diagnostics before the state machine has armed.
  bool rawActive() const;

private:
  enum class State : uint8_t {
    WaitForRelease, // boot-safe entry + cooldown; needs a clean release
    Armed,          // idle, ready to detect a press
    PressDebounce,  // active edge seen; validating it is stable
    PressConfirm,   // debounced-pressed; waiting to reach minimum on-time
    Held,           // event fired; waiting for release
    Faulted         // line stuck active past MAT_STUCK_MS; awaiting recovery
  };

  uint8_t pin_ = 0;
  State state_ = State::WaitForRelease;
  bool pressed_ = false;
  bool event_ = false;
  uint32_t t_mark_ = 0;       // ms timestamp of the last significant transition
  uint32_t active_since_ = 0; // ms timestamp the line last went active
};
