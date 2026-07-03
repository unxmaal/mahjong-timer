// TimerCore -- the hardware-free brain of the mahjong game timer.
//
// All the countdown state-machine logic lives here with NO Arduino / FastLED /
// hardware dependencies, so it can be unit-tested on the host (see
// test/test_timer). Time is injected as a uint32_t millis value; the caller
// (main.cpp on the device, the tests off it) owns the clock.
//
// States:  IDLE  -> center starts a run
//          RUNNING -> counts down; center aborts back to IDLE
//          ALARM -> center silences and resets back to IDLE
//
// Millis arithmetic uses unsigned subtraction throughout, so it is correct
// across the ~49-day millis() rollover.

#pragma once

#include <cstdint>
#include <cstddef>
#include <cstdio>

class TimerCore {
 public:
  enum Mode { IDLE, RUNNING, ALARM };

  static const uint16_t MIN_MINUTES = 1;
  static const uint16_t MAX_MINUTES = 99;
  static const uint16_t FINAL_KLAXON_SECS = 10;  // per-second klaxon window

  explicit TimerCore(uint16_t minutes = 20) : setMinutes_(clamp(minutes)) {}

  Mode mode() const { return mode_; }
  uint16_t setMinutes() const { return setMinutes_; }
  bool buzzerOn() const { return mode_ == ALARM; }

  // Seconds to show on the display for the given clock reading.
  uint16_t secondsRemaining(uint32_t now) const {
    if (mode_ == RUNNING) {
      uint32_t elapsed = now - startMs_;
      if (elapsed >= totalMs_) return 0;
      // ceil to whole seconds so the full time shows at t=0 and the display
      // reaches 00:00 exactly when the alarm fires.
      return static_cast<uint16_t>((totalMs_ - elapsed + 999UL) / 1000UL);
    }
    if (mode_ == ALARM) return 0;
    return static_cast<uint16_t>(setMinutes_ * 60u);  // IDLE
  }

  // True during the final seconds of a run, when the display inverts and a
  // klaxon fires on each tick. False while idle, before the window, and once
  // the alarm is going (0 seconds left).
  bool inFinalCountdown(uint32_t now) const {
    if (mode_ != RUNNING) return false;
    uint16_t s = secondsRemaining(now);
    return s > 0 && s <= FINAL_KLAXON_SECS;
  }

  // Adjust the duration (idle only). Returns true if the value changed.
  bool incMinutes() {
    if (mode_ != IDLE || setMinutes_ >= MAX_MINUTES) return false;
    setMinutes_++;
    return true;
  }
  bool decMinutes() {
    if (mode_ != IDLE || setMinutes_ <= MIN_MINUTES) return false;
    setMinutes_--;
    return true;
  }

  // Center button: context-sensitive. Start from idle, otherwise stop
  // (silence the alarm / abort the run) and reset to idle.
  void pressCenter(uint32_t now) {
    if (mode_ == IDLE) {
      totalMs_ = static_cast<uint32_t>(setMinutes_) * 60UL * 1000UL;
      startMs_ = now;
      mode_ = RUNNING;
    } else {
      mode_ = IDLE;
    }
  }

  // Advance the clock. Returns true only on the tick that first crosses zero
  // (so the caller can kick off the alarm exactly once).
  bool tick(uint32_t now) {
    if (mode_ == RUNNING && (now - startMs_) >= totalMs_) {
      mode_ = ALARM;
      return true;
    }
    return false;
  }

  // Render the remaining time as zero-padded "MM:SS".
  void formatTime(uint32_t now, char* out, size_t n) const {
    uint16_t s = secondsRemaining(now);
    snprintf(out, n, "%02u:%02u", s / 60u, s % 60u);
  }

 private:
  static uint16_t clamp(uint16_t m) {
    if (m < MIN_MINUTES) return MIN_MINUTES;
    if (m > MAX_MINUTES) return MAX_MINUTES;
    return m;
  }

  Mode mode_ = IDLE;
  uint16_t setMinutes_ = 20;
  uint32_t startMs_ = 0;
  uint32_t totalMs_ = 0;
};
