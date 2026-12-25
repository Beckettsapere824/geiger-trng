[English](README.md) · [中文](README.zh-CN.md)

# Geiger Counter True Random Number Generator

Full debugging retrospective: [How we actually got this working](docs/debugging-retrospective.md) · [中文版](docs/debugging-retrospective.zh-CN.md)

A true-random demo built from radioactive decay: pulse intervals from a
Geiger counter, extracted into fair bits with the classic HotBits method.
Built by Rick (programming) with a materials-engineering classmate
(hardware), December 2026. **Demo only — not for real keys or seed phrases.**

## What actually worked (final setup)

The counter is a complete handheld unit (SBM-20 board, M4011 tube, its own
ATmega328P, OLED, buzzer, 3×AA) with **no external pulse-output pin**.
After chasing a weak ~164 mV analog signal on an internal node for hours
(all noise), the clean signal turned out to be the **count LED node**,
driven by the counter's own MCU:

- Idle noise: ~20–40 mV
- Pulse: **1.86–1.88 V**, wide enough to see clearly on an oscilloscope
- Signal-to-noise ≈ 50× — a digital-quality signal, no amplifier,
  comparator, potentiometer, or capacitor needed

Wiring is two lines:

```text
counter count-LED signal terminal ──► Arduino Uno A0
counter GND (battery negative)    ──► Arduino Uno GND
```

`analog_logger/analog_logger.ino` samples A0, registers a pulse when the
signal crosses **0.9 V**, and re-arms below **0.45 V** (thresholds sit
midway between noise and pulse, ~0.9 V of margin on both sides). Each
pulse is printed over serial (115200) as:

```text
seq,timestamp_us,interval_us
```

`pulse_probe/pulse_probe.ino` is the diagnostic sketch kept from the
debugging process.

## Extraction: why pairwise comparison

Fixed-window counts follow a Poisson distribution; **intervals between
pulses follow an exponential distribution**. The randomness is in the
decay moments. Taking interval low bits, modulo, or comparing against a
median all inherit bias from dead time, timer quantization, and count-rate
drift, so we use the HotBits method (in use since 1996):

- Take non-overlapping adjacent interval pairs (T1, T2), each used once
- T1 < T2 → bit 1; T1 > T2 → bit 0; equal → discarded
- Alternate the comparison direction per bit to cancel systematic drift

For i.i.d. intervals the output bit is exactly fair **without knowing the
count rate λ**. The cost is speed: two intervals per bit, so
bit rate ≈ CPM / 2. With uranium-glazed porcelain near the tube the
counter reads ~500–600 CPM → ~250–300 raw bits/minute.

After collecting enough raw bits, optional SHA-256 conditioning
(entropy concentration, not creation): 512 raw bits → 256-bit output,
rendered as hex / base64 / password string.

## Run it

1. Wire as above. Upload `analog_logger/analog_logger.ino` to the Uno.
2. Serial monitor at 115200: with the source near, expect ~10 lines/sec
   at ~600 CPM, intervals irregular; source removed, a few lines per
   minute at background. Line rate should track the counter's own CPM
   display (the logger's 10 ms dead time drops ~8% at 500–600 CPM —
   that gap is expected, not missing pulses).
3. Close the serial monitor (only one program can hold the port), then:

```bash
py geiger_trng.py --port COM3 --bits 512 --condition sha256 --save-csv pulses.csv
```

Collection stops automatically once enough raw bits are gathered
(~2 minutes at 600 CPM for 512 bits).

## Validation

- Interval histogram ≈ exponential (many short intervals, long tail);
  mean ≈ standard deviation
- Per-minute counts ≈ Poisson; mean ≈ variance
- Output bits ≈ 50/50, no obvious runs or autocorrelation
- Removing the source drops the rate back to background — the
  discriminating test that the signal is decay, not noise

Small samples only catch gross errors; they do not prove cryptographic
strength. A serious entropy source needs NIST SP 800-90B noise-source
modeling and health tests. This project deliberately stops at demo grade.

## A note on the CSV

`pulses.csv` is the complete entropy record: anyone holding it can rerun
the same extraction and reproduce the generated string exactly. Demo
CSVs are committed here as evidence the pipeline ran on real decay data;
never commit (or share) a CSV whose output you actually use as a secret.

## Safety

Only uranium-238 glazed porcelain was used as a source — no thorium
powder, no bare Am-241. The tube circuit runs at ~400 V; do not touch
the tube clips or boost section while powered, and note capacitors can
stay charged after switch-off.
