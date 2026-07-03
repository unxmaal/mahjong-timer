// ChimeSequencer -- a pure, hardware-free note sequencer.
//
// Plays a short melody (a list of {frequency, duration} notes) a fixed number
// of times, then falls silent. The caller injects elapsed milliseconds since
// the chime started, so the "play exactly N times" behavior is deterministic
// and unit-testable without a board (see test/test_chime).
//
// A note frequency of 0 is a rest (silence) within the melody. Once all
// repeats are done, freqAt() returns 0 forever and finished() is true.

#pragma once

#include <cstdint>

class ChimeSequencer {
 public:
  struct Note {
    uint16_t freq;
    uint16_t ms;
  };

  ChimeSequencer(const Note* notes, uint8_t len, uint8_t repeats)
      : notes_(notes), len_(len), repeats_(repeats) {}

  // Frequency to sound `elapsed` ms into the chime. 0 means silent (either a
  // rest inside the melody, or the whole thing has finished).
  uint16_t freqAt(uint32_t elapsed) const {
    if (finished(elapsed)) return 0;
    uint32_t pos = elapsed % phraseMs();
    uint32_t acc = 0;
    for (uint8_t i = 0; i < len_; i++) {
      acc += notes_[i].ms;
      if (pos < acc) return notes_[i].freq;
    }
    return 0;
  }

  // True once the melody has played `repeats` times.
  bool finished(uint32_t elapsed) const {
    uint32_t phrase = phraseMs();
    return phrase == 0 || elapsed >= phrase * repeats_;
  }

 private:
  uint32_t phraseMs() const {
    uint32_t s = 0;
    for (uint8_t i = 0; i < len_; i++) s += notes_[i].ms;
    return s;
  }

  const Note* notes_;
  uint8_t len_;
  uint8_t repeats_;
};
