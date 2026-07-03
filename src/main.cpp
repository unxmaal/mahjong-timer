// Mahjong game timer for the Ulanzi TC001 -- "Swan Station" edition.
//
// Counts down on the 32x8 LED matrix, then re-enacts the Lost hatch timer:
//
//   - Normal countdown: lit MM:SS, cyan -> amber as time runs low.
//   - Final 10 seconds: display inverts to black-on-red and strobes while a
//     harsh BRRRRP klaxon fires on every second.
//   - Time's up: a repeating air-raid siren wails and the counter does a
//     split-flap tumble, settling into four hieroglyphs (black on red).
//
// Buttons (stock TC001 wiring):
//   O (center)  start / silence the alarm / reset
//   < (left)    while idle: -1 minute
//   > (right)   while idle: +1 minute
//
// The duration is remembered across power cycles (default 20 min).
//
// This file is only the hardware shell: buttons, matrix, buzzer, NVS, and the
// audio/animation effects. All countdown *logic* lives in the hardware-free
// TimerCore (lib/TimerCore), unit-tested on the host (`pio test -e native`).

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

#define COL_BLACK 0
static uint16_t COL_RED, COL_GREEN, COL_CYAN, COL_AMBER;

EasyButton btnLeft(BTN_LEFT_PIN);
EasyButton btnMid(BTN_MID_PIN);
EasyButton btnRight(BTN_RIGHT_PIN);

Preferences prefs;
TimerCore timer;

// ---- Hieroglyphs ----------------------------------------------------------
// Eight-pixel-wide stylized glyphs approximating the Swan countdown symbols
// (Gardiner S29-Z7-U29-G1-Z6). We can only fit four across a 32px row, so the
// first four are the "answer"; the extras just add variety to the flap tumble.
// Bits are drawn black over a red field. MSB = leftmost column.
static const uint8_t GLYPHS[][8] = {
    {0b00111100, 0b01100110, 0b01100110, 0b00111100,   // 0: looped stem (S29)
     0b00011000, 0b00011000, 0b00011000, 0b00111100},
    {0b00000000, 0b00111100, 0b01000010, 0b01011010,   // 1: coil / eye (Z7)
     0b01001010, 0b01000010, 0b00111100, 0b00000000},
    {0b10000000, 0b01000000, 0b00100000, 0b00111100,   // 2: hooked stroke (U29)
     0b00010010, 0b00010010, 0b00001100, 0b00000000},
    {0b00000000, 0b00100000, 0b01110100, 0b00111110,   // 3: bird / vulture (G1)
     0b01111100, 0b00110000, 0b00101000, 0b01000100},
    {0b00000010, 0b00000100, 0b00001000, 0b00010000,   // 4: diagonal (Z6)
     0b00100000, 0b01000100, 0b10001000, 0b00010000},
    {0b00000000, 0b01000100, 0b10101010, 0b00010001,   // 5: ripples (filler)
     0b00000000, 0b01000100, 0b10101010, 0b00010001},
};
static const uint8_t NUM_GLYPHS = 6;
static const uint8_t FINAL_GLYPHS[4] = {0, 1, 2, 3};

// ---- Shell state ----------------------------------------------------------
bool needsRedraw = true;
uint16_t lastSec = 0xFFFF;
bool lastStrobe = false;
uint32_t brrrpEnd = 0;     // klaxon burst active until this millis
uint32_t alarmStartMs = 0; // when the ALARM state began (drives siren + flap)
int currentFreq = -1;      // last frequency handed to the buzzer

// ---- Buzzer ---------------------------------------------------------------
// Set (or silence) the buzzer, skipping redundant calls so the tone doesn't
// click as we sweep it.
static void setTone(int f) {
  if (f == currentFreq) return;
  currentFreq = f;
  if (f <= 0) {
    noTone(BUZZER_PIN);
    digitalWrite(BUZZER_PIN, LOW);
  } else {
    tone(BUZZER_PIN, f);
  }
}

// Harsh loud rasp: fast alternation across the piezo's loud band reads as a
// low "BRRRRP" while staying near the resonant peak where it's actually loud.
static void klaxonBurst(uint32_t now) {
  static uint32_t last = 0;
  static bool hi = false;
  if (now - last >= 6) {
    last = now;
    hi = !hi;
    setTone(hi ? 2450 : 1750);
  }
}

// Air-raid wail: a triangle sweep up and down, repeating, in the loud band.
static void airRaid(uint32_t now) {
  const uint32_t period = 1500;
  uint32_t t = (now - alarmStartMs) % period;
  uint32_t half = period / 2;
  // 0..1..0 triangle
  float x = (t < half) ? (float)t / half : 1.0f - (float)(t - half) / half;
  int f = 1500 + (int)(x * 1700.0f);  // 1500..3200 Hz
  static uint32_t last = 0;
  if (now - last >= 12) {
    last = now;
    setTone(f);
  }
}

// ---- Rendering ------------------------------------------------------------
static void drawDigits(const char *buf, uint16_t fg, uint16_t bg) {
  matrix->fillScreen(bg);
  matrix->setTextColor(fg);
  int16_t x1, y1;
  uint16_t w, h;
  matrix->getTextBounds(buf, 0, 0, &x1, &y1, &w, &h);
  matrix->setCursor((MW - (int16_t)w) / 2 - x1, 0);
  matrix->print(buf);
  matrix->show();
}

static uint16_t runColor(uint16_t secLeft) {
  if (secLeft <= 60) return COL_RED;
  if (secLeft <= 300) return COL_AMBER;
  return COL_CYAN;
}

// Split-flap tumble into the four hieroglyphs, black on a red field. Each
// position rattles through glyphs, then locks in left-to-right.
static void drawFlap(uint32_t now) {
  uint32_t e = now - alarmStartMs;
  matrix->fillScreen(COL_RED);
  for (uint8_t p = 0; p < 4; p++) {
    uint32_t lock = 400 + (uint32_t)p * 350;  // staggered lock-in
    uint8_t gi = (e >= lock) ? FINAL_GLYPHS[p]
                             : (uint8_t)(((e / 70) + p * 2) % NUM_GLYPHS);
    matrix->drawBitmap(p * 8, 0, GLYPHS[gi], 8, 8, COL_BLACK);
  }
  matrix->show();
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
  timer = TimerCore(prefs.getUShort("mins", 20));

  FastLED.addLeds<NEOPIXEL, MATRIX_PIN>(leds, MW * MH);
  matrix->begin();
  matrix->setTextWrap(false);
  matrix->setBrightness(BRIGHTNESS);

  COL_RED = matrix->Color(255, 0, 0);
  COL_GREEN = matrix->Color(0, 180, 60);
  COL_CYAN = matrix->Color(0, 180, 255);
  COL_AMBER = matrix->Color(255, 130, 0);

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

  if (timer.tick(now)) {  // just hit zero
    alarmStartMs = now;
    randomSeed(micros());
    needsRedraw = true;
  }

  uint16_t sec = timer.secondsRemaining(now);
  bool finalCountdown = timer.inFinalCountdown(now);

  // ---- audio --------------------------------------------------------------
  if (timer.mode() == TimerCore::ALARM) {
    airRaid(now);
  } else if (finalCountdown) {
    if (sec != lastSec) brrrpEnd = now + 220;  // new second -> fire a burst
    if (now < brrrpEnd) klaxonBurst(now);
    else setTone(0);
  } else {
    setTone(0);
  }

  // ---- display ------------------------------------------------------------
  switch (timer.mode()) {
    case TimerCore::IDLE: {
      if (needsRedraw) {
        char buf[8];
        timer.formatTime(now, buf, sizeof(buf));
        drawDigits(buf, COL_GREEN, COL_BLACK);
      }
      break;
    }

    case TimerCore::RUNNING: {
      if (finalCountdown) {
        // inverted black-on-red, strobing in time with the klaxon
        bool strobe = (now < brrrpEnd);
        if (needsRedraw || sec != lastSec || strobe != lastStrobe) {
          char buf[8];
          timer.formatTime(now, buf, sizeof(buf));
          if (strobe)
            drawDigits(buf, COL_RED, COL_BLACK);  // flash bright
          else
            drawDigits(buf, COL_BLACK, COL_RED);  // black on red
          lastStrobe = strobe;
        }
      } else if (needsRedraw || sec != lastSec) {
        char buf[8];
        timer.formatTime(now, buf, sizeof(buf));
        drawDigits(buf, runColor(sec), COL_BLACK);
      }
      break;
    }

    case TimerCore::ALARM: {
      static uint32_t lastFrame = 0;
      if (needsRedraw || now - lastFrame >= 50) {  // ~20fps flap animation
        lastFrame = now;
        drawFlap(now);
      }
      break;
    }
  }

  lastSec = sec;
  needsRedraw = false;
}
