[English](debugging-retrospective.md) · [中文](debugging-retrospective.zh-CN.md)

# How we actually got this working

This is a record of one evening of debugging, written because the final
circuit — two wires — gives no hint of how long it took to find them.
I was at the bench with a classmate who studies materials engineering;
he brought the hardware, I wrote the code, and an AI assistant was on
the other end of a voice call, working from whatever numbers I read
out to it. That arrangement worked, but it also caused our worst
mistake, so it is worth being precise about who knew what, and when.

## The plan assumed hardware we did not have

The idea is old and simple. Radioactive decay is a Poisson process:
the gaps between counts follow an exponential distribution, so if you
record the exact moment of each count, the intervals themselves carry
randomness. Compare two intervals at a time — longer, shorter — and
you get fair bits without needing to know the count rate. HotBits has
done this since 1996.

The night before, we had planned around a bare Geiger module with a
pulse output pin: three wires into an Arduino Uno interrupt pin, done.
Then the actual device showed up. It was a complete handheld counter —
SBM-20 board, M4011 tube, its own ATmega328P, an OLED, a buzzer,
three AA batteries. No pulse output. Nothing on the outside of the
box tells you when a count happens except the screen, the click, and
a blinking LED.

So the problem changed shape before we had soldered anything. We were
no longer connecting to an interface; we were looking for a node inside
someone else's finished product that happened to move when a decay
event was registered. There were candidates — the buzzer terminal,
the LED, whatever fed the counter's own MCU interrupt — and a
connector, J1, that we did not fully understand. We started with J1,
because it looked like the intended way in. That was the first
assumption, and we never really questioned it until much later.

## Two hours on a number nobody had measured

Early on I reported a measurement over the voice call: idle difference
around 0 V, about 4.5 V when radiation was detected. The assistant
took that as "the pulse pin idles at 0 and jumps to 4.5 V" — noted
that 4.5 V is exactly three AA cells, found the story satisfying, and
built on it. Three versions of the logger followed, all waiting for a
3-volt-threshold digital pin to see a 4.5 V pulse.

What the serial monitor actually did was flood. Thousands of lines.
We argued about floating inputs, pull-down resistors, whether the
200 Ω resistor we had in series was collapsing the signal. A CSV of
the captured intervals came back with a median of exactly 10.0 ms —
the debounce floor in the code — and an implied rate five times what
the counter's own screen showed. Whatever we were logging, it was not
decay. It was the input pin listening to the room.

The oscilloscope settled it, but slowly, because reading a scope over
a voice call is its own skill. First report: about 800 mV of
interference, pulses visible but flashing past too fast to read.
Then, with the counter wired straight to the scope, nothing else
attached: a baseline around 80 mV, and small excursions, 20 to 40 mV
above it, peaking a little past 164 mV. There was a detour about
probe attenuation — 800 mV versus 80 mV is suspiciously exactly ten
times — before we accepted the reading at face value.

J1 was an analog whisper, not a digital pulse. The 4.5 V had almost
certainly been measured across the supply, not across a pulse; a
multimeter cannot catch a microsecond event anyway. I asked the
assistant, not politely, why it had defaulted to 4.5 V. The honest
answer was that the number fit a story. That is the part of this
evening I keep coming back to: nobody lied, nobody misread an
instrument. A plausible interpretation got promoted to a fact because
it was plausible, and two hours of competent work stacked up on top
of it. Every version of the code was fine. The premise was not.

## Designing carefully for the wrong signal

Once we knew the signal was ~164 mV, the assistant went and looked up
how people normally solve this, which is the right instinct. The
standard answer is a comparator: weak pulse on one input, a fixed
reference on the other, clean 0/5 V out. We had no LM393, but the
Uno's ATmega328P has a comparator built in, so the design became:
signal into D6, a ~120 mV reference into D7, interrupt on crossing.

Then the evening turned into an argument about margins. Baseline
80 mV, peak 164 mV, threshold in the middle: about 40 mV of room on
each side. The internal comparator's offset voltage is typically
10 mV and at most 40 mV — it could eat the entire margin. The
assistant explained, correctly, that offset is a fixed bias and an
adjustable reference can calibrate it away, which meant we needed a
potentiometer, or a PWM pin filtered by a capacitor, or a divider we
could not build from the 200 Ω resistors on hand. We discussed
borrowing a potentiometer, what value, whether a diode could clip
the negative-going noise we had seen (it could, and it would not
help; filtering noise is not amplifying signal, and a series diode
would have swallowed a 164 mV pulse whole).

I want to be fair to this phase: the reasoning was sound. Given that
signal, a comparator with a tunable reference is the right circuit,
and the margin analysis was real engineering. But we were now
designing carefully, at length, for a signal that turned out not to
be the one we should use. Nobody asked the cheaper question: is there
a better node? The assistant had actually named the buzzer and the
LED as candidates hours earlier, in passing, and then we had both
forgotten them while optimizing the J1 path. Competence has a
gravity of its own. Each solved sub-problem makes the current path
feel more like the path.

## The LED

What broke it was probing across the count LED. The LED is driven by
the counter's own MCU; it blinks when the firmware decides a count
happened. Across it: idle noise of 20 to 40 mV, pulses of 1.86 to
1.88 V, wide enough to see clearly on the scope. Not a whisper — a
digital-quality signal, roughly fifty times the noise, produced by a
chip that had already done all the hard work of detecting the decay
and deciding it was real.

My first reaction was that we could just connect it and be done.
The assistant's first reaction was to keep the comparator design and
retune it: threshold 0.9 V instead of 120 mV, potentiometer wiper
into D7, margins now enormous. This is where I got impatient, and
I think rightly. Why a potentiometer? The signal was clean. The
answer involved the D2 pin's guaranteed-high threshold of about 3 V —
1.88 V sits in the undefined band, so a digital pin might never see
it — and then a revised design using the comparator's internal
1.1 V reference, no external parts. Better, but still a comparator.

The actual simplification came from remembering what an analog input
is. A0 has no 3 V threshold to clear; it reports a voltage, and the
threshold lives in code. Cross 0.9 V, count a pulse; fall below
0.45 V, re-arm. Two wires: LED signal to A0, counter ground to Uno
ground. The one real risk was sampling speed — an analog read takes
about 104 µs, so the pulse had to be wider than that — and the scope
had already shown a wide, clearly visible peak, because the LED pulse
is stretched so a human eye can see it blink. The property that made
it a good indicator made it a good signal.

We kept two sketches in the repo: `analog_logger`, the one that
collects data, and `pulse_probe`, the diagnostic from the flooding
phase. Deleting the diagnostic would have made the repo tidier and
the history less honest.

## Checking it was real

With uranium-glazed porcelain near the tube, the counter reads
500–600 CPM, so the serial output should run at roughly ten lines a
second, with irregular gaps. Two checks mattered more than the rate
itself. First, the logger has a 10 ms dead time, so at that rate it
should systematically miss about 8% of counts — if the serial count
had matched the screen exactly, that would have been suspicious, not
reassuring. Second, taking the porcelain away should drop the rate
back to background. A signal that does not respond to removing the
source is not measuring the source, whatever its distribution looks
like. That test is the one the J1 data would have failed, had we
thought to run it before building three loggers.

Extraction is the HotBits pairing: non-overlapping interval pairs,
one bit each, direction alternated to cancel drift. At 500–600 CPM
that is roughly 250–300 raw bits a minute; 512 raw bits, hashed with
SHA-256, give a 256-bit output in about two minutes. The CSV of raw
intervals is committed to this repo as evidence, which is fine for a
demo and would be a complete break for anything real: whoever holds
the CSV can rerun the extraction and reproduce the output exactly.
The randomness is physical. The secrecy, if you publish the
intervals, is not.

And the honest limit: this is a demo. The intervals are genuinely
from decay, the bits are fair by construction, and none of that makes
it a cryptographic entropy source. That would need noise-source
modeling and health tests in the style of NIST SP 800-90B, which we
did not do and do not claim.

## What I would do differently

Ask where the probes were. Every voltage in this story that caused
trouble arrived without its reference points: 4.5 V across what,
1.88 V across the LED rather than to ground. A number with no
terminals is a rumor.

Run the discriminating test early. Remove the source, watch the
rate. Five minutes, and it would have killed the J1 path before the
comparator debate started.

When the signal gets better, delete parts. The comparator,
potentiometer, and capacitor were taxes owed to a 164 mV problem.
Keeping them after finding a 1.88 V signal would have been loyalty
to sunk work, not engineering.

And notice when a path starts feeling inevitable because you have
solved three sub-problems on it. The better node was on our own list
from the beginning. We just stopped looking at the list.
