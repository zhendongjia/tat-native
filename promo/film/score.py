"""Render the original TAT Native cue. Python 3 + NumPy + SciPy, no audio assets."""

import argparse
from pathlib import Path

import numpy as np
from scipy import signal
from scipy.io import wavfile

RATE = 48_000
BEAT = 60 / 120
LENGTH = 20 * 4 * BEAT
TAU = 2 * np.pi

# Bass, close keyboard voicing, four notes for the moving upper part.
D = (38, (57, 61, 64, 66), (62, 69, 66, 76))
G = (31, (55, 59, 62, 66), (59, 66, 62, 69))
A = (33, (57, 61, 64, 71), (61, 69, 64, 71))
Bm = (35, (54, 57, 61, 62), (59, 66, 62, 73))
Em = (40, (55, 59, 62, 66), (59, 67, 62, 71))
Fsm = (30, (54, 57, 61, 64), (57, 66, 61, 73))
HOME = (38, (57, 62, 64, 66), (62, 69, 66, 74))
BARS = (
    D, G,                   # Brand
    Bm, G, D,               # Search
    A, Bm, G,               # Thread capture
    Em, G, A,               # Five rows to two
    D, Fsm, G,              # Software
    Bm, G, A,               # Performance
    (30, *D[1:]), G, HOME,  # Platforms and sign-off
)


def axis(seconds):
    return np.arange(round(seconds * RATE)) / RATE


def freq(note):
    return 440 * 2 ** ((note - 69) / 12)


def edge(t, attack, release):
    """Raised-cosine ends avoid clicks on short notes."""
    k = np.minimum(t / attack, (t[-1] - t) / release)
    return .5 - .5 * np.cos(np.pi * np.minimum(k, 1))


def band(x, low, high):
    sos = signal.butter(2, [low, high], btype="bandpass", fs=RATE, output="sos")
    return signal.sosfilt(sos, x, axis=0)


def compose():
    rng = np.random.default_rng(716)
    bed = np.zeros((round(RATE * LENGTH), 2))
    drums = np.zeros_like(bed)
    keys = np.zeros_like(bed)
    duck = np.ones(len(bed))

    def mix(bus, beat, wave, gain, pan=0):
        start = round(beat * BEAT * RATE)
        out = bus[start:start + len(wave)]
        lr = np.sqrt([(1 - pan) / 2, (1 + pan) / 2])
        out += wave[:len(out), None] * (gain * lr)

    def air(t, low, high):
        x = band(rng.standard_normal(len(t)), low, high)
        return x / np.std(x)

    def chord(at, notes, gain):
        # Detuned pairs with slow independent pitch drift, like a soft string patch.
        t = axis(2.62)
        shape = edge(t, .34, .77) * (1 - .16 * t)
        for j, note in enumerate(notes):
            for side in (-1, 1):
                phase = TAU * freq(note) * (1 + side * .00125) * t
                phase += .28 * np.sin(TAU * .42 * t + j) + rng.uniform(0, TAU)
                tone = np.sin(phase) + .26 * np.sin(2 * phase) + .09 * np.sin(3 * phase)
                mix(bed, at, tone * shape, gain, side * (.34 + j * .13))

    def bell(at, note, gain, pan=0, decay=.46):
        # Sine carrier, transient FM tine and a quiet, slightly inharmonic overtone.
        t = axis(decay * 5)
        p = TAU * freq(note) * t
        x = np.sin(p + .48 * np.sin(2.006 * p) * np.exp(-10 * t))
        x += (.35 * np.sin(2 * p) + .11 * np.sin(3.99 * p)) * np.exp(-5 * t)
        x *= np.exp(-t / decay) * edge(t, .006, .06)
        mix(keys, at, x, gain, pan)

    def bass(at, note, duration, gain):
        t = axis(duration * BEAT)
        p = TAU * freq(note) * (t + .0016 * (1 - np.exp(-36 * t)))
        tone = np.sin(p) + .38 * np.sin(2 * p) + .15 * np.sin(3 * p)
        mix(bed, at, tone * edge(t, .018, .105) * np.exp(-.65 * t), gain)

    def kick(at, gain):
        t = axis(.42)
        p = TAU * (51 * t + 2.45 * (1 - np.exp(-44 * t)))
        x = np.sin(p) * np.exp(-10 * t) + .07 * air(t, 600, 3600) * np.exp(-170 * t)
        mix(drums, at, x * edge(t, .001, .09), gain)
        start = round(at * BEAT * RATE)
        duck[start:start + len(t)] *= 1 - .30 * np.exp(-12 * t) * edge(t, .004, .05)

    def snap(at, gain):
        t = axis(.24)
        for offset, side in ((0, -.21), (.016, .28)):
            x = (air(t, 1150, 6100) + .48 * np.sin(TAU * 226 * t)) * np.exp(-32 * t)
            mix(drums, at + offset, x * edge(t, .0015, .05), gain, side)

    def tick(at, gain, pan, decay=.022):
        t = axis(.23)
        x = air(t, 5200, 10800) * np.exp(-t / decay) * edge(t, .002, .06)
        mix(drums, at, x, gain, pan)

    for bar, (root, notes, steps) in enumerate(BARS):
        at = bar * 4
        flowing = 2 <= bar <= 7 or 11 <= bar <= 16
        peak = 14 <= bar <= 16
        chord(at, notes, .066 if flowing else .080)
        if not flowing:
            bass(at, root, 3.80, .164 if bar != 8 else .095)
            continue

        # Lightly syncopated pocket, with an extra pickup in the benchmark.
        for beat in ((0, 1.5, 2, 3.5) if peak else (0, 1.5, 2.75) if bar % 2 else (0, 2.5)):
            if bar in (7, 16) and beat > 2:
                continue
            kick(at + beat, .49 if beat == 0 else .39)
        bass(at, root, 1.30, .25)
        bass(at + 1.55, root + 12, .53, .125)
        bass(at + 2.24, root, 1.14, .209)
        if bar not in (7, 16):
            bass(at + 3.52, root + 7, .43, .096)
        if bar >= 5:
            snap(at + 1, .073)
        snap(at + 3, .079)
        for j in range(8):
            tick(at + .5 * j + .013 * (j % 2), .032 if j % 2 else .011,
                 (-1) ** j * .4, .042 if j == 7 else .020)
        # Break the ascending pattern on alternating bars. Leave a breath before each drop.
        pattern = (0, 1, 2, 1, 3, 2, 1, 2) if bar % 2 else (0, 2, 1, 3, 2, 1, 0, 1)
        for j, k in enumerate(pattern):
            if bar in (7, 16) and j >= 5:
                break
            when = at + .5 * j + rng.uniform(0, .014)
            bell(when, steps[k], .066 if j % 2 else .080, .46 * (-1) ** j, .145)
            if peak and j in (1, 4, 6):
                bell(when + .25, steps[2] + 12, .043, .52, .095)
                tick(when + .255, .021, -.52)

    # Main theme and its shorter answers. Offsets are in beats from each cue.
    def motif(at, phrase, gain):
        for j, (beat, pitch) in enumerate(phrase):
            bell(at + beat, pitch, gain * (1 if j % 2 == 0 else .82), .16 * (-1) ** j)

    theme = [(0, 66), (.75, 69), (1.5, 76), (3, 74), (4.5, 71), (6, 69)]
    motif(.18, theme, .21)
    motif(11, [(0, 73), (1.5, 71), (3, 69), (5, 66), (6, 69)], .132)
    motif(20, [(0, 76), (1, 73), (2.5, 69), (4, 71), (5.75, 73), (6.5, 74), (9, 71)], .167)
    # Five scan tones, then a spaced pair in the quiet breakdown.
    for j, note in enumerate((59, 62, 66, 67, 71)):
        bell(32 + .5 * j, note, .133, -.65 + .33 * j, .23)
        tick(32 + .5 * j, .027, -.65 + .33 * j)
    motif(36, [(0, 71), (1.5, 74), (4, 69), (6, 73)], .18)
    motif(44, theme, .18)
    motif(52, [(0, 71), (1.5, 69), (2.5, 66), (4, 74), (6, 73), (7, 71)], .16)
    motif(60, [(0, 74), (1.5, 76), (3, 78), (4, 76), (5.5, 73)], .165)
    motif(68, [(0, 66), (1, 69), (2, 76), (4, 74), (5.5, 71), (7, 69)], .196)
    for j, note in enumerate((62, 66, 69, 74)):
        bell(76 + .064 * j, note, .122, .24 * (j - 1.5), .64)

    for second in (4, 10, 16, 22, 28, 34, 38):
        t = axis(1.32)
        for side in (-1, 1):
            swell = air(t, 620, 5400) * edge(t, .88, .44)
            mix(bed, (second - .88) / BEAT, swell, .010 if second in (10, 28, 38) else .013, side * .84)
        if second in (16, 34):
            kick(second / BEAT, .29)

    # Dotted eighth stereo echo and a short diffuse room, both generated in memory.
    for repeat, level in enumerate((.21, .097, .043), 1):
        offset = round(repeat * .75 * BEAT * RATE)
        echo = keys[:-offset]
        bed[offset:] += level * (echo[:, ::-1] if repeat % 2 else echo)
    sends = keys + .47 * bed + .12 * drums
    t = axis(2)
    for side in (0, 1):
        ir = air(t, 370, 6600) * np.exp(-3.7 * t) * edge(t, .031, .12)
        ir /= np.linalg.norm(ir)
        wet = signal.oaconvolve(sends[:, side], ir)
        bed[:, side] += .145 * wet[:len(bed)]
    mixdown = (bed + keys) * duck[:, None] + drums
    mixdown = band(mixdown, 28, 16100)
    rms = np.sqrt(np.mean(mixdown ** 2))
    master = .84 * np.tanh(mixdown * (.18 / rms) / .84)
    # Pull back in the five-line breakdown and leave headroom for video encoding.
    t = axis(LENGTH)
    level = np.interp(t, [0, 3, 4, 15, 16.5, 20.5, 22, 27, 28, 33, 34.5, 38, 40],
                      [.72, .72, .83, .83, .66, .66, .83, .83, .89, .89, .76, .76, .76])
    master *= (level * edge(t, .04, 1.47))[:, None]
    return master


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    audio = compose()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    wavfile.write(args.output, RATE, np.rint(audio * 32767).astype("<i2"))
    print(f"{len(audio)} stereo frames, {len(audio) / RATE:.3f} s, "
          f"sample peak {20 * np.log10(abs(audio).max()):.2f} dBFS")
