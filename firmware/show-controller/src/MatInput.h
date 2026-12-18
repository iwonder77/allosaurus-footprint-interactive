#pragma once
/**
 * MatInput.h
 *
 * Non-blocking, debounced press detector for one active-low opto input (idle
 * HIGH, stomped LOW). One instance per mat.
 * - Boot-safe: a mat already held down at power-on never fires.
 * - Fail-closed: a line stuck active for MAT_STUCK_MS is flagged faulted and
 *   goes quiet until it clears.
 *
 * Timing knobs live in Config.h; the reasoning is in firmware/README.md.
 */

#include <Arduino.h>

class MatInput {
public:
  MatInput() = default;
  // Owns a GPIO: a copy would be a second object driving the same pin's state
  MatInput(const MatInput &) = delete;
  MatInput &operator=(const MatInput &) = delete;

  /**
   * @brief Bind this detector to a GPIO and reset its state machine.
   * Call once in setup(). Polarity and pull-up come from Config.h, shared by
   * every mat since they are identical hardware.
   *
   * @param pin GPIO wired to this mat's optocoupler output
   */
  void begin(uint8_t pin);

  /**
   * @brief Advance the state machine. Non-blocking (uses millis()); call it
   * every loop().
   */
  void update();

  /**
   * @brief Report a validated stomp exactly once.
   * Reading the event clears it, so poll this every loop().
   *
   * @return true if a stomp was validated since the last call
   */
  bool eventFired();

  /**
   * @brief Debounced level: true while a stomp is held (after the debounce
   * window).
   */
  bool pressed() const { return pressed_; }

  /**
   * @brief True while the line is stuck active (failed closed). No events fire
   * while faulted; it clears on its own once the line recovers.
   */
  bool faulted() const { return state_ == State::FAULTED; }

  /**
   * @brief Instantaneous, polarity-adjusted raw read with no debounce. Handy
   * for a startup self-test or diagnostics before the state machine has armed.
   */
  bool rawActive() const;

private:
  enum class State : uint8_t {
    WAIT_FOR_RELEASE, // boot-safe entry + cooldown; needs a clean release
    ARMED,            // idle, ready to detect a press
    PRESS_DEBOUNCE,   // active edge seen; validating it is stable
    PRESS_CONFIRM,    // debounced-pressed; waiting to reach minimum on-time
    HELD,             // event fired; waiting for release
    FAULTED           // line stuck active past MAT_STUCK_MS; awaiting recovery
  };

  uint8_t pin_ = 0;
  State state_ = State::WAIT_FOR_RELEASE;
  bool pressed_ = false;
  bool event_ = false;
  uint32_t t_mark_ms_ = 0;       // time of the last significant transition
  uint32_t active_since_ms_ = 0; // time the line last went active
};
