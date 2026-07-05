#include <Arduino.h>
#include "target.h"
#include <helpers/ArduinoHelpers.h>

FaketecHandheldBoard board;

RADIO_CLASS radio = new Module(P_LORA_NSS, P_LORA_DIO_1, P_LORA_RESET, P_LORA_BUSY, SPI);

WRAPPER_CLASS radio_driver(radio, board);

VolatileRTCClock fallback_clock;
AutoDiscoverRTCClock rtc_clock(fallback_clock);

EnvironmentSensorManager sensors = EnvironmentSensorManager();

#ifdef DISPLAY_CLASS
  DISPLAY_CLASS display;
  // args: (pin, long_press_ms, reverse=active-low, pulldownup=use internal pull-up, multiclick)
  // pulldownup MUST be true: begin() otherwise reconfigures the pin as a floating
  // input (no external pull resistors on this board) causing phantom presses
  MomentaryButton user_btn(PIN_USER_BTN, 1000, true, true, false);
  MomentaryButton joystick_up(JOYSTICK_UP, 1000, true, true, false);
  MomentaryButton joystick_down(JOYSTICK_DOWN, 1000, true, true, false);
  MomentaryButton joystick_left(JOYSTICK_LEFT, 1000, true, true, false);
  MomentaryButton joystick_right(JOYSTICK_RIGHT, 1000, true, true, false);
  MomentaryButton back_btn(PIN_BACK_BTN, 1000, true, true, true);
#endif

bool radio_init() {
  rtc_clock.begin(Wire);

  return radio.std_init(&SPI);
}

mesh::LocalIdentity radio_new_identity() {
  RadioNoiseListener rng(radio);
  return mesh::LocalIdentity(&rng);  // create new random identity
}
