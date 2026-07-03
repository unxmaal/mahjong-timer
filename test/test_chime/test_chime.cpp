// Host-side unit tests for ChimeSequencer, the pure note-sequencer that plays
// a short melody a fixed number of times and then goes quiet. Time is injected
// as elapsed milliseconds, so the "play exactly N times" logic is testable off
// the board.
//
//   pio test -e native

#include <unity.h>

#include "ChimeSequencer.h"

// A 3-note phrase: 100Hz for 10ms, 200Hz for 10ms, then a 10ms rest.
// phrase = 30ms; played 3 times => 90ms of activity.
static const ChimeSequencer::Note PHRASE[] = {
    {100, 10}, {200, 10}, {0, 10}};
static ChimeSequencer seq(PHRASE, 3, 3);

void setUp(void) {}
void tearDown(void) {}

void test_walks_the_phrase(void) {
  TEST_ASSERT_EQUAL_UINT16(100, seq.freqAt(0));
  TEST_ASSERT_EQUAL_UINT16(100, seq.freqAt(9));
  TEST_ASSERT_EQUAL_UINT16(200, seq.freqAt(10));
  TEST_ASSERT_EQUAL_UINT16(200, seq.freqAt(19));
  TEST_ASSERT_EQUAL_UINT16(0, seq.freqAt(20));  // rest inside the phrase
  TEST_ASSERT_EQUAL_UINT16(0, seq.freqAt(29));
}

void test_repeats_the_phrase(void) {
  TEST_ASSERT_EQUAL_UINT16(100, seq.freqAt(30));  // 2nd repeat
  TEST_ASSERT_EQUAL_UINT16(200, seq.freqAt(40));
  TEST_ASSERT_EQUAL_UINT16(100, seq.freqAt(60));  // 3rd repeat
  TEST_ASSERT_EQUAL_UINT16(200, seq.freqAt(70));
}

void test_silent_and_finished_after_three_repeats(void) {
  TEST_ASSERT_FALSE(seq.finished(89));
  TEST_ASSERT_TRUE(seq.finished(90));  // exactly at the end
  TEST_ASSERT_TRUE(seq.finished(10000));
  TEST_ASSERT_EQUAL_UINT16(0, seq.freqAt(90));
  TEST_ASSERT_EQUAL_UINT16(0, seq.freqAt(10000));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_walks_the_phrase);
  RUN_TEST(test_repeats_the_phrase);
  RUN_TEST(test_silent_and_finished_after_three_repeats);
  return UNITY_END();
}
