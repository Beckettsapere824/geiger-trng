/*
  Pulse probe: is there a pulse on the wire right now, and what does it
  look like? Diagnostic only, not the logger.

  Wiring:
    counter J1 GND pin    -> Uno GND
    counter J1 signal pin -> Uno A0
    jumper wire           -> Uno A0 to Uno D2 (same signal into both)
    10 kOhm pull-down     -> between A0/D2 and GND, if fitted
    Do NOT connect Uno 5V into the counter.

  Every second it prints one line:
    sec,adc_min,adc_max,adc_mean,cross_2v5,d2_edges
  - adc_* : analog samples on A0 that second (0..1023, 5V reference;
            0.05V~10, 0.1V~20, 1V~205, 2.5V~512, 4.5V~920)
  - cross_2v5: times the sampled voltage rose above 2.5V after being
            below 1.0V (hysteresis), i.e. pulses wide enough to sample
  - d2_edges: rising edges the D2 hardware interrupt saw, any width,
            no debounce. This is the raw truth about the wire.

  Reading it:
  - source far, adc_max low (<100) and d2_edges ~0-1/s: clean idle
  - source far but d2_edges in the hundreds/thousands: noise spikes a
    multimeter cannot see; the wire is not a clean pulse output
  - source near (~600 CPM = 10/s): expect d2_edges ~10/s if clean
*/

#include <Arduino.h>

static volatile uint32_t d2_edges = 0;
void onEdge() { d2_edges++; }

void setup() {
  Serial.begin(115200);
  pinMode(A0, INPUT);
  pinMode(2, INPUT);
  attachInterrupt(digitalPinToInterrupt(2), onEdge, RISING);
  Serial.println("# pulse_probe: signal -> A0 and D2 (jumper), GND common");
  Serial.println("sec,adc_min,adc_max,adc_mean,cross_2v5,d2_edges");
}

void loop() {
  static uint32_t sec = 0;
  int adc_min = 1023, adc_max = 0;
  uint32_t sum = 0, n = 0, cross = 0;
  bool armed = true;

  noInterrupts(); d2_edges = 0; interrupts();
  const uint32_t start = millis();
  while (millis() - start < 1000) {
    const int adc = analogRead(A0);
    if (adc < adc_min) adc_min = adc;
    if (adc > adc_max) adc_max = adc;
    sum += adc; n++;
    if (armed && adc > 512) { cross++; armed = false; }
    if (!armed && adc < 205) { armed = true; }
  }
  noInterrupts(); const uint32_t edges = d2_edges; interrupts();

  Serial.print(sec++); Serial.print(',');
  Serial.print(adc_min); Serial.print(',');
  Serial.print(adc_max); Serial.print(',');
  Serial.print(n ? sum / n : 0); Serial.print(',');
  Serial.print(cross); Serial.print(',');
  Serial.println(edges);
}
