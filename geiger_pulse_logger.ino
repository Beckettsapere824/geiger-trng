/*
  Geiger pulse logger for Arduino Uno/Nano and ESP32 (Arduino core).

  Wiring for the common RadiationD-v1.1 / CAJOE-style module:
    module GND -> MCU GND
    module 5V  -> 5V supply (Arduino 5V pin; for ESP32 use a proper 5V rail)
    module VIN -> PULSE_PIN below (VIN is the pulse output on that board,
                  despite the misleading silkscreen)

  IMPORTANT:
  - Verify the pulse voltage and polarity for YOUR board before connecting.
    A 5V push-pull output must not go directly into a 3.3V-only ESP32/STM32 pin.
  - The Geiger tube clips / high-voltage section sit around 400V. Do not touch
    them while powered, and do not probe them with a normal multimeter lead
    unless you know exactly what you are doing.

  Serial output (115200 baud), one CSV row per accepted pulse:
    seq,timestamp_us,interval_us
  The first row has interval_us = 0 because there is no previous pulse.
*/

#include <Arduino.h>

// ------------------------- User configuration -------------------------
#if defined(ESP32)
static const uint8_t PULSE_PIN = 27;   // ESP32 GPIO27; change if needed
#else
static const uint8_t PULSE_PIN = 2;    // Arduino Uno/Nano D2 (interrupt pin)
#endif

// Most RadiationD-style boards pulse LOW. If your board pulses HIGH,
// change FALLING to RISING.
// Measured on site 2026-12-24: the СБМ-20 counter's J1 pulse output idles
// at 0V and jumps to 4.5V (its 3xAA supply) on each count, so RISING.
static const int PULSE_EDGE = RISING;

// Ignore extra edges this soon after an accepted pulse. This suppresses
// ringing / double-triggering. 1000 us = 1 ms, far below background-radiation
// intervals (seconds) and still below typical source intervals.
static const uint32_t DEBOUNCE_US = 1000;

// Board versions differ here, and published schematics/tutorials conflict:
// some RadiationD/CAJOE VIN outputs are open-collector (only pull LOW, need
// a pull-up to idle HIGH), others drive the pulse through a large series
// resistor (an internal pull-up then prevents the pin ever going LOW).
// Start with plain INPUT. If the board clicks but no rows appear, flip this
// one line to INPUT_PULLUP and re-upload; one of the two will match your
// board. Measuring the idle voltage on VIN settles it directly.
static const uint8_t PIN_MODE = INPUT;
// ---------------------------------------------------------------------

static const uint8_t QUEUE_SIZE = 64;  // must be a power of two

struct PulseEvent {
  uint32_t timestamp_us;
  uint32_t interval_us;
};

static volatile PulseEvent queue[QUEUE_SIZE];
static volatile uint8_t queue_head = 0;  // written by ISR
static volatile uint8_t queue_tail = 0;  // written by loop()
static volatile uint32_t dropped_events = 0;

static volatile uint32_t last_accepted_us = 0;
static volatile bool have_last = false;

#if defined(ESP32)
void IRAM_ATTR onPulse() {
#else
void onPulse() {
#endif
  const uint32_t now = micros();

  if (have_last) {
    const uint32_t interval = now - last_accepted_us;  // unsigned: overflow-safe
    if (interval < DEBOUNCE_US) {
      return;
    }
    last_accepted_us = now;

    const uint8_t next_head = (queue_head + 1) & (QUEUE_SIZE - 1);
    if (next_head == queue_tail) {
      dropped_events++;
      return;
    }
    queue[queue_head].timestamp_us = now;
    queue[queue_head].interval_us = interval;
    queue_head = next_head;
  } else {
    have_last = true;
    last_accepted_us = now;

    const uint8_t next_head = (queue_head + 1) & (QUEUE_SIZE - 1);
    if (next_head == queue_tail) {
      dropped_events++;
      return;
    }
    queue[queue_head].timestamp_us = now;
    queue[queue_head].interval_us = 0;
    queue_head = next_head;
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PULSE_PIN, PIN_MODE);
  attachInterrupt(digitalPinToInterrupt(PULSE_PIN), onPulse, PULSE_EDGE);

  // CSV header. Lines starting with '#' are comments for the Python script.
  Serial.println("# geiger_pulse_logger v1");
  Serial.println("seq,timestamp_us,interval_us");
}

void loop() {
  static uint32_t seq = 0;
  static uint32_t last_reported_dropped = 0;

  while (queue_tail != queue_head) {
    PulseEvent event;
    noInterrupts();
    event.timestamp_us = queue[queue_tail].timestamp_us;
    event.interval_us = queue[queue_tail].interval_us;
    queue_tail = (queue_tail + 1) & (QUEUE_SIZE - 1);
    interrupts();

    Serial.print(seq++);
    Serial.print(',');
    Serial.print(event.timestamp_us);
    Serial.print(',');
    Serial.println(event.interval_us);
  }

  if (dropped_events != last_reported_dropped) {
    last_reported_dropped = dropped_events;
    Serial.print("# dropped_events=");
    Serial.println(last_reported_dropped);
  }
}
