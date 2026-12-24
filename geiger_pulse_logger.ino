/*
  Geiger pulse logger for Arduino Uno/Nano -- analog-threshold version (v2).

  Why analog: on site 2026-12-24 the counter's J1 pulse output did not idle
  at a clean 0V. With a digital interrupt pin (D2, RISING) the floating /
  noisy idle level crossed the digital threshold >1000 times per second,
  flooding the log with ~1 ms intervals that were not decay pulses
  (pulling the signal wire stopped the flood, so the crossings came in on
  the wire). This version samples the actual voltage on A0 and only counts
  a pulse when the voltage clearly exceeds 2.5 V, then requires it to fall
  back below 1.0 V before the next pulse can count (hysteresis), with a
  50 ms refractory period. Real pulses measured on site jump to 4.5 V
  (the counter's 3xAA supply), so 2.5 V sits safely between idle noise
  and a real pulse.

  Wiring (counter is self-powered by its AA batteries):
    counter J1 GND pin    -> Uno GND        (common ground, required)
    counter J1 signal pin -> Uno A0         (NOT D2 anymore)
    Do NOT connect Uno 5V into the counter.
  A 10 kOhm pull-down resistor between A0 and GND is still recommended:
  it pins the idle level to 0 V if the output is high-impedance at idle.

  IMPORTANT:
  - Verify the pulse voltage for YOUR board before connecting. A 5V
    push-pull output must not go directly into a 3.3V-only pin.
  - The Geiger tube clips / high-voltage section sit around 400V. Do not
    touch them while powered.

  Serial output (115200 baud), one CSV row per accepted pulse:
    seq,timestamp_us,interval_us
  The first row has interval_us = 0 because there is no previous pulse.
  Timestamp resolution is limited by analogRead (~100 us per sample),
  negligible against second-scale background intervals.
*/

#include <Arduino.h>

// ------------------------- User configuration -------------------------
static const uint8_t PULSE_PIN = A0;  // analog input, signal wire goes here

// ADC is 10-bit against the 5V reference: 2.5 V -> 512, 1.0 V -> 205.
static const int TRIGGER_ADC = 512;   // count a pulse above 2.5 V
static const int REARM_ADC   = 205;   // re-arm only below 1.0 V

// Require this many consecutive samples above the trigger level, so a
// single-sample noise spike does not count. 2 samples ~ 200 us.
static const uint8_t CONFIRM_SAMPLES = 2;

// Ignore new pulses this soon after an accepted one. 50 ms is far below
// background intervals (seconds) and still below typical source intervals,
// but far above ringing / noise-burst timescales.
static const uint32_t REFRACTORY_US = 50000;
// ---------------------------------------------------------------------

static uint32_t seq = 0;
static uint32_t last_pulse_us = 0;
static bool have_last = false;
static bool armed = true;
static uint8_t above_count = 0;

void setup() {
  Serial.begin(115200);
  pinMode(PULSE_PIN, INPUT);

  // CSV header. Lines starting with '#' are comments for the Python script.
  Serial.println("# geiger_pulse_logger v2 analog threshold 2.5V on A0");
  Serial.println("seq,timestamp_us,interval_us");
}

void loop() {
  const int adc = analogRead(PULSE_PIN);
  const uint32_t now = micros();

  if (!armed) {
    // Wait for the voltage to fall back near idle before counting again,
    // and enforce the refractory period.
    if (adc < REARM_ADC && (!have_last || now - last_pulse_us >= REFRACTORY_US)) {
      armed = true;
      above_count = 0;
    }
    return;
  }

  if (adc > TRIGGER_ADC) {
    above_count++;
    if (above_count >= CONFIRM_SAMPLES) {
      const uint32_t interval = have_last ? (now - last_pulse_us) : 0;
      Serial.print(seq++);
      Serial.print(',');
      Serial.print(now);
      Serial.print(',');
      Serial.println(interval);
      last_pulse_us = now;
      have_last = true;
      armed = false;
      above_count = 0;
    }
  } else {
    above_count = 0;
  }
}
