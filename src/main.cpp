// Mahjong game timer for the Ulanzi TC001.
//
// A dead-simple countdown timer on the 32x8 LED matrix with a loud two-tone
// alarm when time runs out. Three buttons:
//
//   O  (center)  start / silence the alarm / reset       -- does the right
//                                                            thing for the
//                                                            current state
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

CRGB leds[MW * MH];
FastLED_NeoMatrix *matrix = new FastLED_NeoMatrix(
    leds, MW, MH,
    NEO_MATRIX_TOP + NEO_MATRIX_LEFT + NEO_MATRIX_ROWS + NEO_MATRIX_ZIGZAG);

EasyButton btnLeft(BTN_LEFT_PIN);
EasyButton btnMid(BTN_MID_PIN);
EasyButton btnRight(BTN_RIGHT_PIN);

Preferences prefs;
TimerCore timer;

// Force the next frame to redraw regardless of the throttle.
bool needsRedraw = true;

// Color for the running countdown: calm with plenty of time, amber under
// 5 minutes, red under 1 minute.
static uint16_t runColor(uint16_t secLeft) {
  if (secLeft <= 60) return matrix->Color(255, 0, 0);
  if (secLeft <= 300) return matrix->Color(255, 130, 0);
  return matrix->Color(0, 180, 255);
}

// Draw "MM:SS" centered on the matrix in the given color.
static void drawTime(const char *buf, uint16_t color) {
  matrix->fillScreen(0);
  matrix->setTextColor(color);
  int16_t x1, y1;
  uint16_t w, h;
  matrix->getTextBounds(buf, 0, 0, &x1, &y1, &w, &h);
  matrix->setCursor((MW - (int16_t)w) / 2 - x1, 0);
  matrix->print(buf);
  matrix->show();
}

static void blankScreen() {
  matrix->fillScreen(0);
  matrix->show();
}

// ---- Button handlers: translate presses into TimerCore events -------------
static void onMid() {
  timer.pressCenter(millis());
  if (timer.mode() == TimerCore::IDLE) {  // stopped -> park the buzzer low
    noTone(BUZZER_PIN);
    digitalWrite(BUZZER_PIN, LOW);
  }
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

  if (timer.tick(now)) {  // just crossed zero -> alarm begins
    needsRedraw = true;
  }

  switch (timer.mode()) {
    case TimerCore::IDLE: {
      if (needsRedraw) {
        char buf[8];
        timer.formatTime(now, buf, sizeof(buf));
        drawTime(buf, matrix->Color(0, 180, 60));  // green: ready
        needsRedraw = false;
      }
      break;
    }

    case TimerCore::RUNNING: {
      static uint16_t lastSec = 0xFFFF;
      uint16_t sec = timer.secondsRemaining(now);
      if (needsRedraw || sec != lastSec) {
        char buf[8];
        timer.formatTime(now, buf, sizeof(buf));
        drawTime(buf, runColor(sec));
        lastSec = sec;
        needsRedraw = false;
      }
      break;
    }

    case TimerCore::ALARM: {
      // Loud two-tone warble, display flashing red in sync, until the center
      // button is pressed.
      static bool phase = false;
      static uint32_t lastToggle = 0;
      if (needsRedraw) {  // fresh entry into the alarm
        lastToggle = now - 250;
        phase = false;
        needsRedraw = false;
      }
      if (now - lastToggle >= 250) {
        lastToggle = now;
        phase = !phase;
        tone(BUZZER_PIN, phase ? 2500 : 3500);
        if (phase) {
          drawTime("00:00", matrix->Color(255, 0, 0));
        } else {
          blankScreen();
        }
      }
      break;
    }
  }
}
