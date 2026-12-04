"""Create synthetic reference dossiers for the numerical checker."""

import argparse
from pathlib import Path
import random
import struct

from make_onnx_fixtures import write_model


BOARD_CELLS = 225
SAMPLES = 100
HEADER = struct.Struct('<8sI')
RECORD = struct.Struct('<901f')


def samples():
    rng = random.Random(20261205)
    for index in range(SAMPLES):
        count = index % 8 + 1
        positions = rng.sample(range(BOARD_CELLS), count)
        if index % 3 == 0 and 112 not in positions:
            positions[0] = 112
        if index % 3 == 1 and 224 not in positions:
            positions[0] = 224

        board = [0] * BOARD_CELLS
        for turn, position in enumerate(positions):
            board[position] = 1 + turn % 2
        current = 1 + count % 2
        features = [float(stone == color) for color in (current, 3 - current, 0) for stone in board]
        logits = [column / 10.0 for column in range(BOARD_CELLS)]
        value = 0.25 * features[112] - 0.25 * features[337] + 0.125 * features[674]
        yield features + logits + [value]


def write_reference(path, change=None):
    with path.open('wb') as output:
        output.write(HEADER.pack(b'GMKREF01', SAMPLES))
        for index, record in enumerate(samples()):
            if change is not None and index == change[0]:
                record[change[1]] += change[2]
            output.write(RECORD.pack(*record))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    directory = parser.parse_args().directory
    directory.mkdir(parents=True, exist_ok=True)
    write_model(directory / 'canonical.onnx', 'input')
    write_reference(directory / 'reference-ok.gmkref')
    write_reference(directory / 'reference-policy-fail.gmkref', (16, 3 * BOARD_CELLS + 73, 0.02))
    write_reference(directory / 'reference-value-fail.gmkref', (82, 4 * BOARD_CELLS, -0.125))
    write_reference(directory / 'reference-invalid.gmkref', (0, 0, 0.5))
