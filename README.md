# Mahjong Timer (Ulanzi TC001)

A minimal countdown timer for the Ulanzi TC001 pixel clock. Counts down a set
number of minutes on the 32x8 LED matrix and sounds a loud two-tone alarm when
time runs out. Built for running mahjong rounds, so the controls are one-thumb
simple.

This is fresh firmware that reuses only the TC001's pin wiring. It replaces
whatever is currently flashed (the source stays in git, so you can reflash the
old firmware any time).

## Controls

Three buttons, matching the TC001's `<`, `O`, `>`.

| Button | Idle | Running | Alarm |
|--------|------|---------|-------|
| `O` (center) | Start the countdown | Abort, reset to idle | Silence and reset |
| `<` (left)   | Duration minus 1 min | (ignored) | (ignored) |
| `>` (right)  | Duration plus 1 min  | (ignored) | (ignored) |

The center button always does the sensible thing for the current state, so in
practice it is the only button you touch during a game: press to start, press
to stop the alarm.

The duration is adjustable from 1 to 99 minutes (default 20) and is remembered
across power cycles.

## Display colors

- Idle: green, showing the duration, ready to start
- Running: cyan, turning amber under 5 minutes and red under 1 minute
- Alarm: flashing red `00:00` in time with the beeps

## Build and flash

Uses PlatformIO. The TC001 is an ESP32 (`esp32dev`).

```sh
pio run              # build the firmware
pio run -t upload    # flash over USB (auto-detects the serial port)
pio device monitor   # optional serial log at 115200 baud
```

If you have several USB serial devices plugged in and upload picks the wrong
one, set `upload_port` in `platformio.ini` (on macOS it looks like
`/dev/cu.usbserial-XXXX` or `/dev/cu.wchusbserialXXXX`).

## Tests

The countdown logic lives in a hardware-free unit, `lib/TimerCore/TimerCore.h`,
so it runs and is tested on the host with no board attached:

```sh
pio test -e native
```

`src/main.cpp` is only the hardware shell (buttons, LED matrix, buzzer, saved
settings) and delegates every decision to `TimerCore`, so the tested logic is
the logic that runs on the device.

## Hardware pins (stock TC001)

Taken from the nightscout-clock firmware for this same device.

| Function | GPIO |
|----------|------|
| LED matrix data (32x8, WS2812, zigzag) | 32 |
| Buzzer (passive piezo) | 15 |
| Button `<` (left) | 26 |
| Button `O` (center) | 27 |
| Button `>` (right) | 14 |
