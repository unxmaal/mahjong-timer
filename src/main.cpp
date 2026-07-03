// Mahjong game timer for the Ulanzi TC001.
//
// A dead-simple countdown timer on the 32x8 LED matrix with a cheerful chime
// when time runs out.
//
//   O  (center)  start / silence the chime / reset      -- does the right
//                                                           thing for the
//                                                           current state
//   <  (left)    while idle: subtract one minute
//   >  (right)   while idle: add one minute
//
// The chosen duration is remembered across power cycles (default 20 min).
//
// This file is only the hardware shell: buttons, LED matrix, buzzer, and NVS.
// All the countdown logic lives in the hardware-free TimerCore (lib/TimerCore),
// which is unit-tested on the host (test/test_timer, `pio test -e native`).
//
// Pins are the stock TC001 wiring, taken from the nightscout-clock firmware
// for this same device.

#include <Arduino.h>
#include <FastLED.h>
#include <FastLED_NeoMatrix.h>
#include <EasyButton.h>
#include <Preferences.h>

#include "ChimeSequencer.h"
#include "TimerCore.h"

// ---- TC001 pin map --------------------------------------------------------
#define MATRIX_PIN 32
#define BUZZER_PIN 15
#define BTN_LEFT_PIN 26   // "<"
#define BTN_MID_PIN 27    // "O"  (center / select)
#define BTN_RIGHT_PIN 14  // ">"

// ---- Display --------------------------------------------------------------
#define MW 32  // matrix width
#define MH 8   // matrix height
#define BRIGHTNESS 70
#define COL_BLACK 0

CRGB leds[MW * MH];
FastLED_NeoMatrix *matrix = new FastLED_NeoMatrix(
    leds, MW, MH,
    NEO_MATRIX_TOP + NEO_MATRIX_LEFT + NEO_MATRIX_ROWS + NEO_MATRIX_ZIGZAG);

static uint16_t COL_GREEN, COL_CYAN, COL_AMBER, COL_RED;

EasyButton btnLeft(BTN_LEFT_PIN);
EasyButton btnMid(BTN_MID_PIN);
EasyButton btnRight(BTN_RIGHT_PIN);

Preferences prefs;
TimerCore timer;

// ---- Happy chime ----------------------------------------------------------
// A little rising major arpeggio (C-E-G-C) with a trailing rest, played three
// times when the timer finishes and then silent. freq 0 is a rest.
static const ChimeSequencer::Note CHIME[] = {
    {523, 140}, {659, 140}, {784, 140}, {1047, 320}, {0, 260},
};
static const uint8_t CHIME_LEN = sizeof(CHIME) / sizeof(CHIME[0]);
static const uint8_t CHIME_REPEATS = 3;
ChimeSequencer chime(CHIME, CHIME_LEN, CHIME_REPEATS);
uint32_t alarmStartMs = 0;  // when the alarm began, for chime timing

// ---- Shell state ----------------------------------------------------------
bool needsRedraw = true;
uint16_t lastSec = 0xFFFF;
int currentFreq = -1;  // last frequency handed to the buzzer

// ---- Buzzer ---------------------------------------------------------------
static void setTone(int f) {
  if (f == currentFreq) return;
  currentFreq = f;
  if (f <= 0) {
    noTone(BUZZER_PIN);
    digitalWrite(BUZZER_PIN, LOW);  // passive buzzer: park the pin low
  } else {
    tone(BUZZER_PIN, f);
  }
}

// Drive the chime from elapsed time; call every loop while the alarm is going.
// Goes (and stays) silent once it has played CHIME_REPEATS times.
static void playChime(uint32_t now) { setTone(chime.freqAt(now - alarmStartMs)); }

// ---- Rendering ------------------------------------------------------------
static void drawDigits(const char *buf, uint16_t fg) {
  matrix->fillScreen(COL_BLACK);
  matrix->setTextColor(fg);
  int16_t x1, y1;
  uint16_t w, h;
  matrix->getTextBounds(buf, 0, 0, &x1, &y1, &w, &h);
  matrix->setCursor((MW - (int16_t)w) / 2 - x1, 0);
  matrix->print(buf);
  matrix->show();
}

static void blankScreen() {
  matrix->fillScreen(COL_BLACK);
  matrix->show();
}

// Running countdown color: calm with time to spare, amber under 5 min, red
// under 1 min.
static uint16_t runColor(uint16_t secLeft) {
  if (secLeft <= 60) return COL_RED;
  if (secLeft <= 300) return COL_AMBER;
  return COL_CYAN;
}

// ---- Button handlers ------------------------------------------------------
static void onMid() {
  timer.pressCenter(millis());
  if (timer.mode() == TimerCore::IDLE) setTone(0);  // silence on stop/reset
  needsRedraw = true;
}

static void onLeft() {
  if (timer.decMinutes()) {
    prefs.putUShort("mins", timer.setMinutes());
    needsRedraw = true;
  }
}

static void onRight() {
  if (timer.incMinutes()) {
    prefs.putUShort("mins", timer.setMinutes());
    needsRedraw = true;
  }
}

// ---------------------------------------------------------------------------
void setup() {
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  prefs.begin("mahjong", false);
  timer = TimerCore(prefs.getUShort("mins", 20));  // constructor clamps

  FastLED.addLeds<NEOPIXEL, MATRIX_PIN>(leds, MW * MH);
  matrix->begin();
  matrix->setTextWrap(false);
  matrix->setBrightness(BRIGHTNESS);

  COL_GREEN = matrix->Color(0, 180, 60);
  COL_CYAN = matrix->Color(0, 180, 255);
  COL_AMBER = matrix->Color(255, 130, 0);
  COL_RED = matrix->Color(255, 0, 0);

  btnLeft.begin();
  btnMid.begin();
  btnRight.begin();
  btnLeft.onPressed(onLeft);
  btnMid.onPressed(onMid);
  btnRight.onPressed(onRight);
}

void loop() {
  uint32_t now = millis();

  btnLeft.read();
  btnMid.read();
  btnRight.read();

  if (timer.tick(now)) {  // just hit zero -> start the chime
    alarmStartMs = now;
    needsRedraw = true;
  }

  uint16_t sec = timer.secondsRemaining(now);

  switch (timer.mode()) {
    case TimerCore::IDLE: {
      if (needsRedraw) {
        char buf[8];
        timer.formatTime(now, buf, sizeof(buf));
        drawDigits(buf, COL_GREEN);  // green: ready
      }
      break;
    }

    case TimerCore::RUNNING: {
      if (needsRedraw || sec != lastSec) {
        char buf[8];
        timer.formatTime(now, buf, sizeof(buf));
        drawDigits(buf, runColor(sec));
      }
      break;
    }

    case TimerCore::ALARM: {
      playChime(now);
      // Gently blink a green 00:00 in time with the chime, until dismissed.
      static uint32_t lastBlink = 0;
      static bool on = false;
      if (needsRedraw) {
        on = true;
        lastBlink = now;
        drawDigits("00:00", COL_GREEN);
      } else if (now - lastBlink >= 400) {
        lastBlink = now;
        on = !on;
        if (on)
          drawDigits("00:00", COL_GREEN);
        else
          blankScreen();
      }
      break;
    }
  }

  lastSec = sec;
  needsRedraw = false;
}
