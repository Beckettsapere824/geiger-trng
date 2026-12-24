/*
  Geiger pulse logger -- A0 analog threshold version (LED node).

  Signal measured 2026-12-24 across the counter's count LED:
  idle noise 20-40 mV, pulse peak 1.86-1.88 V. That is below the
  ~3 V digital threshold of D2 but ideal for analogRead with a
  software threshold at 0.9 V (ADC ~184 of 1023 at 5 V reference).
  Re-arm below 0.45 V (ADC ~92) so one pulse counts once.

  Caveat: analogRead takes ~104 us. This only works if the LED
  pulse is wider than a few hundred microseconds (MCU-driven LED
  pulses usually are, milliseconds). If counts fall far short of
  the counter display CPM, the pulse is too short for sampling;
  use comparator_logger instead (hardware interrupt, any width).

  Wiring:
    counter LED signal end -> Uno A0
    counter GND            -> Uno GND
  Serial 115200: seq,timestamp_us,interval_us
*/

#include <Arduino.h>

static const int TRIGGER_ADC = 184;  // ~0.9 V
static const int REARM_ADC = 92;     // ~0.45 V
static const uint32_t REFRACTORY_US = 10000;

void setup() {
  Serial.begin(115200);
  Serial.println("# geiger analog_logger A0 threshold 0.9V rearm 0.45V");
  Serial.println("seq,timestamp_us,interval_us");
}

void loop() {
  static bool armed = true;
  static bool have_last = false;
  static uint32_t last_us = 0;
  static uint32_t seq = 0;

  const int v = analogRead(A0);
  const uint32_t now = micros();

  if (armed && v > TRIGGER_ADC) {
    if (!have_last || now - last_us >= REFRACTORY_US) {
      Serial.print(seq++);
      Serial.print(',');
      Serial.print(now);
      Serial.print(',');
      Serial.println(have_last ? (now - last_us) : 0);
      last_us = now;
      have_last = true;
    }
    armed = false;
  } else if (!armed && v < REARM_ADC) {
    armed = true;
  }
}
