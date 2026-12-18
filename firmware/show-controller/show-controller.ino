/**
 * Interactive: Allosaurus Footprint Interactive
 * File: show-controller.ino
 *
 * Description:
 * Show controller. Reads three stomp mats (industrial safety mats) through
 * H11L1M optoisolators and, on a validated stomp, pulses that mat's media
 * (BrightSign) and light (QuinLED) trigger lines LOW together.
 *
 * Author: Isai Sanchez
 * Date: 7-31-2026
 * Board: ESP32-DevKitC
 * Notes:
 *   - First stomp wins: every mat is ignored until that mat's video ends.
 *   - Signal chain, timing and fault handling: firmware/README.md
 *
 * (c) Thanksgiving Point Exhibits Electronics Team — 2026
 */

#include "esp_task_wdt.h"

#include "src/Config.h"
#include "src/Debug.h"
#include "src/MatInput.h"

// One detector per mat. Index i drives index i of every output bank below.
static MatInput mats[config::MAT_COUNT];

// Output banks fired together on each stomp; index i in every bank is mat i.
// (The audio bank was removed; firmware/README.md explains how to restore it.)
enum OutputBankId : uint8_t { BANK_MEDIA, BANK_LIGHT, BANK_COUNT };

static const uint8_t *const OUTPUT_BANK_PINS[BANK_COUNT] = {
    config::MEDIA_TRIGGER_PINS,
    config::LIGHT_TRIGGER_PINS,
};

// Per (bank, mat) pulse state: a line stays active until OUTPUT_PULSE_MS has
// passed since its pulse_start_ms.
static bool pulse_active[BANK_COUNT][config::MAT_COUNT] = {};
static uint32_t pulse_start_ms[BANK_COUNT][config::MAT_COUNT] = {};

// Last fault state seen per mat, so each fault/recovery is logged once.
static bool mat_faulted[config::MAT_COUNT] = {false};

// Global retrigger lockout: all mats ignored until lockout_until_ms.
// lockout_active gates the check so a millis() rollover can't look like an
// expired lockout.
static bool lockout_active = false;
static uint32_t lockout_until_ms = 0;

// Trigger line levels (every bank shares one polarity).
static inline uint8_t triggerIdleLevel() {
  return config::OUTPUT_TRIGGER_ACTIVE_LOW ? HIGH : LOW;
}
static inline uint8_t triggerActiveLevel() {
  return config::OUTPUT_TRIGGER_ACTIVE_LOW ? LOW : HIGH;
}

// Start mat i's pulse on every bank (media + light); serviceOutputs() ends it.
static void triggerMat(uint8_t i, uint32_t now_ms) {
  for (uint8_t b = 0; b < BANK_COUNT; ++b) {
    digitalWrite(OUTPUT_BANK_PINS[b][i], triggerActiveLevel());
    pulse_active[b][i] = true;
    pulse_start_ms[b][i] = now_ms;
  }
}

// End each pulse once OUTPUT_PULSE_MS has passed. Polled, not delayed, so mat
// scanning never stalls behind a pulse.
static void serviceOutputs(uint32_t now_ms) {
  for (uint8_t b = 0; b < BANK_COUNT; ++b) {
    for (uint8_t i = 0; i < config::MAT_COUNT; ++i) {
      if (pulse_active[b][i] &&
          (now_ms - pulse_start_ms[b][i]) >= config::OUTPUT_PULSE_MS) {
        digitalWrite(OUTPUT_BANK_PINS[b][i], triggerIdleLevel());
        pulse_active[b][i] = false;
      }
    }
  }
}

// Drop all of mat i's lines to idle and cancel its pulses, so a faulted mat
// can't leave a device triggered.
static void forceMatIdle(uint8_t i) {
  for (uint8_t b = 0; b < BANK_COUNT; ++b) {
    digitalWrite(OUTPUT_BANK_PINS[b][i], triggerIdleLevel());
    pulse_active[b][i] = false;
  }
}

// Subscribe the loop task to the task watchdog (core 3.x and 2.x APIs).
static void watchdogBegin() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  const esp_task_wdt_config_t wdt_config = {
      .timeout_ms = config::WDT_TIMEOUT_MS,
      .idle_core_mask = 0,   // don't watch the idle tasks, only ours
      .trigger_panic = true, // panic + reset on timeout
  };
  esp_task_wdt_deinit(); // the core may have already initialised the TWDT
  esp_task_wdt_init(&wdt_config);
#else
  esp_task_wdt_init(config::WDT_TIMEOUT_MS / 1000, true);
#endif
  esp_task_wdt_add(NULL); // NULL = the currently running (loop) task
}

void setup() {
  Serial.begin(config::SERIAL_BAUD);

  for (uint8_t i = 0; i < config::MAT_COUNT; ++i) {
    mats[i].begin(config::MAT_INPUT_PINS[i]);
  }

  for (uint8_t b = 0; b < BANK_COUNT; ++b) {
    for (uint8_t i = 0; i < config::MAT_COUNT; ++i) {
      pinMode(OUTPUT_BANK_PINS[b][i], OUTPUT);
      digitalWrite(OUTPUT_BANK_PINS[b][i], triggerIdleLevel());
    }
  }

  watchdogBegin();

  DEBUG_PRINTLN(F("Allosaurus Footprint Interactive - ready"));
}

void loop() {
  const uint32_t now_ms = millis();

  // Reaching here every pass proves loop() is still turning; a hang resets us.
  esp_task_wdt_reset();

  // The video (plus headroom) has finished: listen to the mats again.
  if (lockout_active && (int32_t)(now_ms - lockout_until_ms) >= 0) {
    lockout_active = false;
  }

  for (uint8_t i = 0; i < config::MAT_COUNT; ++i) {
    mats[i].update();

    // Faults are handled even during a lockout: log the edge and force the
    // mat's outputs idle.
    const bool faulted = mats[i].faulted();
    if (faulted != mat_faulted[i]) {
      mat_faulted[i] = faulted;
      if (faulted) {
        forceMatIdle(i);
        DEBUG_PRINTF("FAULT: Mat %u stuck active (input GPIO %u) - "
                     "check for a failed-closed mat/short\n",
                     i + 1, config::MAT_INPUT_PINS[i]);
      } else {
        DEBUG_PRINTF("RECOVERED: Mat %u back to normal (input GPIO %u)\n",
                     i + 1, config::MAT_INPUT_PINS[i]);
      }
    }

    // Always consume the event, so a stomp during a lockout is discarded
    // instead of firing the instant the lockout ends.
    const bool fired = mats[i].eventFired();
    if (fired && !lockout_active) {
      const uint32_t lockout_ms = config::lockoutMs(i);
      if (config::SERIAL_LOG_EVENTS) {
        DEBUG_PRINTF("Mat %u triggered (input GPIO %u -> media %u / light %u); "
                     "ignoring all mats for %lu ms\n",
                     i + 1, config::MAT_INPUT_PINS[i],
                     config::MEDIA_TRIGGER_PINS[i],
                     config::LIGHT_TRIGGER_PINS[i], (unsigned long)lockout_ms);
      }
      triggerMat(i, now_ms);
      lockout_active = true;
      lockout_until_ms = now_ms + lockout_ms;
    }
  }

  serviceOutputs(now_ms);
}
