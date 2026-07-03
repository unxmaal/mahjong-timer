// Host-side unit tests for TimerCore, the hardware-free brain of the mahjong
// timer. Time is injected as a uint32_t (millis) so the whole countdown state
// machine is deterministic and testable without a board.
//
//   pio test -e native

#include <unity.h>

#include "TimerCore.h"

void setUp(void) {}
void tearDown(void) {}

// ---- Idle / setup ---------------------------------------------------------
void test_idle_defaults_to_full_duration(void) {
  TimerCore t(20);
  TEST_ASSERT_EQUAL(TimerCore::IDLE, t.mode());
  TEST_ASSERT_EQUAL_UINT16(20, t.setMinutes());
  TEST_ASSERT_EQUAL_UINT16(1200, t.secondsRemaining(0));
  TEST_ASSERT_FALSE(t.buzzerOn());
}

void test_constructor_clamps_out_of_range_minutes(void) {
  TEST_ASSERT_EQUAL_UINT16(1, TimerCore(0).setMinutes());
  TEST_ASSERT_EQUAL_UINT16(99, TimerCore(500).setMinutes());
}

void test_inc_dec_adjust_and_clamp_while_idle(void) {
  TimerCore t(20);
  TEST_ASSERT_TRUE(t.incMinutes());
  TEST_ASSERT_EQUAL_UINT16(21, t.setMinutes());
  TEST_ASSERT_TRUE(t.decMinutes());
  TEST_ASSERT_EQUAL_UINT16(20, t.setMinutes());

  TimerCore lo(1);
  TEST_ASSERT_FALSE(lo.decMinutes());  // already at MIN, no change
  TEST_ASSERT_EQUAL_UINT16(1, lo.setMinutes());

  TimerCore hi(99);
  TEST_ASSERT_FALSE(hi.incMinutes());  // already at MAX, no change
  TEST_ASSERT_EQUAL_UINT16(99, hi.setMinutes());
}

// ---- Running --------------------------------------------------------------
void test_center_starts_countdown(void) {
  TimerCore t(1);  // 1 minute == 60000 ms
  t.pressCenter(1000);
  TEST_ASSERT_EQUAL(TimerCore::RUNNING, t.mode());
  // full time still shown for the whole first second
  TEST_ASSERT_EQUAL_UINT16(60, t.secondsRemaining(1000));
  TEST_ASSERT_EQUAL_UINT16(60, t.secondsRemaining(1999));
  // ticks to 59 once a full second has elapsed
  TEST_ASSERT_EQUAL_UINT16(59, t.secondsRemaining(2000));
}

void test_seconds_remaining_ceilings_toward_end(void) {
  TimerCore t(1);
  t.pressCenter(0);
  TEST_ASSERT_EQUAL_UINT16(1, t.secondsRemaining(59999));   // last millisecond
  TEST_ASSERT_EQUAL_UINT16(0, t.secondsRemaining(60000));   // hit zero
}

void test_adjust_ignored_while_running(void) {
  TimerCore t(20);
  t.pressCenter(0);
  TEST_ASSERT_FALSE(t.incMinutes());
  TEST_ASSERT_FALSE(t.decMinutes());
  TEST_ASSERT_EQUAL_UINT16(20, t.setMinutes());
}

void test_center_aborts_a_run_back_to_idle(void) {
  TimerCore t(20);
  t.pressCenter(0);
  t.pressCenter(5000);  // abort mid-run
  TEST_ASSERT_EQUAL(TimerCore::IDLE, t.mode());
  TEST_ASSERT_EQUAL_UINT16(1200, t.secondsRemaining(5000));  // reset to full
}

// ---- Alarm ----------------------------------------------------------------
void test_tick_fires_alarm_exactly_at_zero(void) {
  TimerCore t(1);
  t.pressCenter(1000);
  TEST_ASSERT_FALSE(t.tick(60999));  // 59.999s elapsed, not yet
  TEST_ASSERT_EQUAL(TimerCore::RUNNING, t.mode());
  TEST_ASSERT_TRUE(t.tick(61000));   // exactly 60.000s -> alarm
  TEST_ASSERT_EQUAL(TimerCore::ALARM, t.mode());
  TEST_ASSERT_TRUE(t.buzzerOn());
  TEST_ASSERT_EQUAL_UINT16(0, t.secondsRemaining(61000));
}

void test_tick_reports_transition_only_once(void) {
  TimerCore t(1);
  t.pressCenter(0);
  TEST_ASSERT_TRUE(t.tick(60000));   // transition happens now
  TEST_ASSERT_FALSE(t.tick(60500));  // already alarming, not a new transition
}

void test_center_silences_alarm_and_resets(void) {
  TimerCore t(20);
  t.pressCenter(0);
  t.tick(1200000);
  TEST_ASSERT_EQUAL(TimerCore::ALARM, t.mode());
  t.pressCenter(1200000);  // press to stop
  TEST_ASSERT_EQUAL(TimerCore::IDLE, t.mode());
  TEST_ASSERT_FALSE(t.buzzerOn());
  TEST_ASSERT_EQUAL_UINT16(1200, t.secondsRemaining(1200000));
}

// ---- Robustness -----------------------------------------------------------
void test_countdown_survives_millis_overflow(void) {
  // Start near the uint32 rollover; the 60s countdown crosses it.
  TimerCore t(1);
  uint32_t start = 0xFFFFFF00u;  // ~256 ms before wrap
  t.pressCenter(start);
  uint32_t end = start + 60000u;  // wraps past 0
  TEST_ASSERT_FALSE(t.tick(end - 1));
  TEST_ASSERT_TRUE(t.tick(end));
  TEST_ASSERT_EQUAL(TimerCore::ALARM, t.mode());
}

// ---- Final-countdown klaxon window ----------------------------------------
void test_final_countdown_window(void) {
  TimerCore t(1);  // 60000 ms
  t.pressCenter(0);
  TEST_ASSERT_FALSE(t.inFinalCountdown(0));      // 60s left
  TEST_ASSERT_FALSE(t.inFinalCountdown(49000));  // 11s left
  TEST_ASSERT_TRUE(t.inFinalCountdown(50000));   // 10s left -> window opens
  TEST_ASSERT_TRUE(t.inFinalCountdown(59999));   // 1s left
  TEST_ASSERT_FALSE(t.inFinalCountdown(60000));  // 0s left -> that's the alarm
}

void test_final_countdown_false_when_idle_or_alarming(void) {
  TimerCore idle(20);
  TEST_ASSERT_FALSE(idle.inFinalCountdown(0));

  TimerCore a(1);
  a.pressCenter(0);
  a.tick(60000);  // -> ALARM
  TEST_ASSERT_FALSE(a.inFinalCountdown(60000));
}

// ---- Formatting -----------------------------------------------------------
void test_format_time_is_zero_padded_mmss(void) {
  char buf[8];
  TimerCore idle(20);
  idle.formatTime(0, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("20:00", buf);

  TimerCore t(10);
  t.pressCenter(0);
  t.formatTime(305000, buf, sizeof(buf));  // 600 - 305 = 295s = 04:55
  TEST_ASSERT_EQUAL_STRING("04:55", buf);
  t.formatTime(600000, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("00:00", buf);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_idle_defaults_to_full_duration);
  RUN_TEST(test_constructor_clamps_out_of_range_minutes);
  RUN_TEST(test_inc_dec_adjust_and_clamp_while_idle);
  RUN_TEST(test_center_starts_countdown);
  RUN_TEST(test_seconds_remaining_ceilings_toward_end);
  RUN_TEST(test_adjust_ignored_while_running);
  RUN_TEST(test_center_aborts_a_run_back_to_idle);
  RUN_TEST(test_tick_fires_alarm_exactly_at_zero);
  RUN_TEST(test_tick_reports_transition_only_once);
  RUN_TEST(test_center_silences_alarm_and_resets);
  RUN_TEST(test_countdown_survives_millis_overflow);
  RUN_TEST(test_final_countdown_window);
  RUN_TEST(test_final_countdown_false_when_idle_or_alarming);
  RUN_TEST(test_format_time_is_zero_padded_mmss);
  return UNITY_END();
}
