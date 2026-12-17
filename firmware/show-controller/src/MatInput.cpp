#include "MatInput.h"
#include "Config.h"

void MatInput::begin(uint8_t pin) {
  pin_ = pin;
  pinMode(pin_, config::MAT_ENABLE_INTERNAL_PULLUP ? INPUT_PULLUP : INPUT);
  // Always start needing a clean release: this covers both the cooldown
  // contract and the "powered on while someone is standing on the mat" case.
  state_ = State::WAIT_FOR_RELEASE;
  pressed_ = false;
  event_ = false;
  t_mark_ms_ = millis();
  active_since_ms_ = t_mark_ms_;
}

bool MatInput::rawActive() const {
  const int level = digitalRead(pin_);
  return config::MAT_ACTIVE_LOW ? (level == LOW) : (level == HIGH);
}

void MatInput::update() {
  const uint32_t now_ms = millis();
  const bool active = rawActive();

  // Track continuous active time for fault detection, independent of the press
  // FSM: every inactive read moves the mark forward, so while the line is
  // active, (now_ms - active_since_ms_) is how long it has been held.
  if (!active) {
    active_since_ms_ = now_ms;
  }

  // Fault handling takes priority over the normal press logic.
  if (state_ == State::FAULTED) {
    // Recover only after the line reads inactive continuously for the recovery
    // window; any activity restarts that timer. On recovery, fall back through
    // the boot-safe path so a lingering press still can't count.
    if (active) {
      t_mark_ms_ = now_ms;
    } else if (now_ms - t_mark_ms_ >= config::MAT_FAULT_RECOVER_MS) {
      state_ = State::WAIT_FOR_RELEASE;
      t_mark_ms_ = now_ms;
    }
    return;
  }

  // Enter the fault state if the line has been active far longer than any real
  // stomp. Drop any in-flight press/event so a stuck mat goes fully quiet.
  if (active && (now_ms - active_since_ms_ >= config::MAT_STUCK_MS)) {
    pressed_ = false;
    event_ = false;
    t_mark_ms_ = now_ms;
    state_ = State::FAULTED;
    return;
  }

  switch (state_) {
  case State::WAIT_FOR_RELEASE:
    // Require CONTINUOUS inactivity for the re-arm window. Any blip of
    // activity restarts the timer, so a chattery release can't sneak through.
    if (active) {
      t_mark_ms_ = now_ms; // still/again active -> restart
    } else if (now_ms - t_mark_ms_ >= config::MAT_REARM_MS) {
      state_ = State::ARMED;
    }
    break;

  case State::ARMED:
    if (active) { // first active edge of a press
      t_mark_ms_ = now_ms;
      state_ = State::PRESS_DEBOUNCE;
    }
    break;

  case State::PRESS_DEBOUNCE:
    if (!active) {
      state_ = State::ARMED; // dropped during debounce -> chatter
    } else if (now_ms - t_mark_ms_ >= config::MAT_DEBOUNCE_MS) {
      pressed_ = true; // believed pressed (debounced level)
      state_ = State::PRESS_CONFIRM;
    }
    break;

  case State::PRESS_CONFIRM:
    // t_mark_ms_ is still the first-edge time, so min-on is measured from the
    // start of the press (hence MAT_MIN_ON_MS must be >= MAT_DEBOUNCE_MS).
    if (!active) {
      pressed_ = false; // released before min-on -> too short
      t_mark_ms_ = now_ms;
      state_ = State::WAIT_FOR_RELEASE;
    } else if (now_ms - t_mark_ms_ >= config::MAT_MIN_ON_MS) {
      event_ = true; // VALIDATED PRESS — latch the event
      state_ = State::HELD;
    }
    break;

  case State::HELD:
    if (!active) { // press finished
      pressed_ = false;
      t_mark_ms_ = now_ms; // begin cooldown
      state_ = State::WAIT_FOR_RELEASE;
    }
    break;

  case State::FAULTED:
    // Handled above (before the switch); listed so the switch stays exhaustive.
    break;
  }
}

bool MatInput::eventFired() {
  if (event_) {
    event_ = false;
    return true;
  }
  return false;
}
