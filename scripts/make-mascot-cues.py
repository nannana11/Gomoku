"""Generate the original, wordless mascot cues bundled by Gomoku."""

import math
import struct
import wave
from pathlib import Path


RATE = 24000
CUES = {
    "laugh-rise": [(490, 0.0, 0.11), (620, 0.13, 0.10), (740, 0.25, 0.19)],
    "laugh-skip": [(520, 0.0, 0.08), (675, 0.10, 0.08), (570, 0.20, 0.08), (760, 0.29, 0.18)],
    "laugh-fanfare": [(440, 0.0, 0.12), (554, 0.08, 0.12), (659, 0.16, 0.12), (880, 0.26, 0.22)],
    "tear-fall": [(460, 0.0, 0.16), (340, 0.14, 0.17), (260, 0.31, 0.23)],
    "tear-drip": [(530, 0.0, 0.10), (380, 0.14, 0.14), (295, 0.29, 0.23)],
    "tear-sigh": [(405, 0.0, 0.19), (280, 0.17, 0.17), (195, 0.32, 0.27)],
    "undo-tap": [(580, 0.0, 0.11), (430, 0.13, 0.14)],
    "draw-pair": [(438, 0.0, 0.17), (438, 0.18, 0.20)],
}


def make_cue(notes):
    samples = [0.0] * round((max(start + duration for _, start, duration in notes) + 0.03) * RATE)
    for frequency, start, duration in notes:
        offset = round(start * RATE)
        for index in range(round(duration * RATE)):
            progress = index / (duration * RATE)
            phase = math.tau * (frequency * index / RATE + 1.6 * progress * progress)
            envelope = math.sin(math.pi * progress) ** 1.6
            tone = math.sin(phase) + 0.16 * math.sin(2 * phase)
            samples[offset + index] += 0.26 * envelope * tone
    return b"".join(struct.pack("<h", round(value * 32767)) for value in samples)


def main():
    directory = Path(__file__).resolve().parents[1] / "resources" / "mascot" / "audio"
    directory.mkdir(parents=True, exist_ok=True)
    for name, notes in CUES.items():
        with wave.open(str(directory / f"{name}.wav"), "wb") as file:
            file.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
            file.writeframes(make_cue(notes))


if __name__ == "__main__":
    main()
