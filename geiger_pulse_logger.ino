/*
  Geiger pulse logger for Arduino Uno/Nano -- interrupt version (v3).

  Field history 2026-12-24:
  - v1 (D2 digital interrupt, 1 ms debounce): flooded >1000 rows/s with
    ~1 ms intervals. The counter's J1 output idles floating/noisy, so the
    pin crossed the digital threshold constantly. Pulling the signal wire
    stopped the flood.
  - v2 (A0 analog sampling, >2.5 V threshold, <1.0 V re-arm, 50 ms
    refractory): opposite failure. Counter display read 500-600 CPM with
    the source nearby (>100 counts per 15 s) but the log produced <1
    row/s. analogRead takes ~100 us per sample and v2 required two
    consecutive samples above 2.5 V, so pulses shorter than ~200 us were
    almost all missed; the <1.0 V re-arm may also rarely be satisfied if
    the idle level floats above 1 V.
  - v3 (this version): back to the D2 hardware interrupt, which catches
    pulses of any width, but with a 10 ms refractory period instead of
    1 ms. The remaining requirement is hardware: a 10 kOhm pull-down
    resistor between D2 and GND to pin the idle level to 0 V. Without it
    the floating idle level will flood again (capped at 100 rows/s by
    the refractory period, still not real pulses).

  Wiring (counter is self-powered by its AA batteries):
    counter J1 GND pin    -> Uno GND        (common ground, required)
    counter J1 signal pin -> Uno D2
    10 kOhm resistor      -> between D2 and GND (pull-down, required)
    Do NOT connect Uno 5V into the counter.

  Note on the refractory period: at 600 CPM the mean interval is 100 ms,
  so a 10 ms refractory drops roughly 10% of the closest pulse pairs and
  truncates the interval distribution below 10 ms. Pairwise-comparison
  bit extraction stays fair under identical truncation of both intervals,
  which is acceptable for this demo; it is not a metrology-grade logger.

  IMPORTANT:
  - Verify the pulse voltage for YOUR board before connecting.
  - The Geiger tube clips / high-voltage section sit around 400V. Do not
    touch them while powered.

  Serial output (115200 baud), one CSV row per accepted pulse:
    seq,timestamp_us,interval_us
  The first row has interval_us = 0 because there is no previous pulse.
*/

#include <Arduino.h>

// ------------------------- User configuration -------------------------
static const uint8_t PULSE_PIN = 2;        // Uno/Nano D2, interrupt pin
static const int PULSE_EDGE = RISING;      // measured: idle 0V, pulse 4.5V
static const uint32_t REFRACTORY_US = 10000;  // 10 ms between accepted pulses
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

void onPulse() {
  const uint32_t now = micros();
  if (have_last && now - last_accepted_us < REFRACTORY_US) {
    return;  // ringing / noise burst, not a new decay
  }
  const uint8_t next_head = (queue_head + 1) & (QUEUE_SIZE - 1);
  if (next_head == queue_tail) {
    dropped_events++;
    return;  // do not update last_accepted_us for a dropped event
  }
  queue[queue_head].timestamp_us = now;
  queue[queue_head].interval_us = have_last ? (now - last_accepted_us) : 0;
  queue_head = next_head;
  last_accepted_us = now;
  have_last = true;
}

void setup() {
  Serial.begin(115200);
  pinMode(PULSE_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(PULSE_PIN), onPulse, PULSE_EDGE);

  // CSV header. Lines starting with '#' are comments for the Python script.
  Serial.println("# geiger_pulse_logger v3 interrupt D2, 10ms refractory, needs 10k pull-down");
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
