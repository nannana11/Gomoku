"""Generate CPU ONNX fixtures for the cooperative deadline regression."""

import argparse
from pathlib import Path
import struct

from make_onnx_fixtures import data, integer, node, tensor_data, tensor_info, write_model


def scalar_info(name, element_type):
    tensor = integer(1, element_type) + data(2, b'')
    return data(1, name) + data(2, data(1, tensor))


def int64_data(name, value, vector=False):
    dims = integer(1, 1) if vector else b''
    return dims + integer(2, 7) + data(8, name) + data(9, struct.pack('<q', value))


def loop_body():
    return (
        data(1, node(['next_iteration'], 'continue_loop', 'Identity'))
        + data(1, node(['partial', 'increment'], 'updated_value', 'Add'))
        + data(2, 'Deadline loop body')
        + data(5, tensor_data('increment', [1, 1], [0.000000125]))
        + data(11, scalar_info('iteration', 7))
        + data(11, scalar_info('next_iteration', 9))
        + data(11, tensor_info('partial', [1, 1]))
        + data(12, scalar_info('continue_loop', 9))
        + data(12, tensor_info('updated_value', [1, 1]))
    )


def write_slow_model(path, iterations):
    # O15 in the current player's plane enables the loop. Swapping the
    # perspective in search can therefore make a fast root have a slow child.
    cast = node(['own_o15'], 'loop_enabled', 'Cast') + data(5, data(1, 'to') + integer(3, 7) + integer(20, 2))
    loop = node(['trip_count', 'first_iteration', 'initial_value'], 'value', 'Loop')
    loop += data(5, data(1, 'body') + data(6, loop_body()) + integer(20, 5))
    initial_condition = integer(2, 9) + data(8, 'first_iteration') + data(9, b'\x01')
    logits = [0.0] * 225
    logits[112] = 10.0
    graph = (
        data(1, node(['input', 'flatten_shape'], 'flat_board', 'Reshape'))
        + data(1, node(['flat_board', 'o15_index'], 'own_o15', 'Gather'))
        + data(1, cast)
        + data(1, node(['loop_enabled', 'slow_iterations'], 'trip_count', 'Mul'))
        + data(1, loop)
        + data(1, node(['policy_bias'], 'policy_logits', 'Identity'))
        + data(2, 'Input-dependent CPU deadline fixture')
        + data(5, int64_data('flatten_shape', -1, vector=True))
        + data(5, int64_data('o15_index', 224))
        + data(5, int64_data('slow_iterations', iterations))
        + data(5, initial_condition)
        + data(5, tensor_data('initial_value', [1, 1], [0.25]))
        + data(5, tensor_data('policy_bias', [1, 225], logits))
        + data(11, tensor_info('input', [1, 3, 15, 15]))
        + data(12, tensor_info('policy_logits', [1, 225]))
        + data(12, tensor_info('value', [1, 1]))
    )
    path.write_bytes(integer(1, 8) + data(2, 'Gomoku fixture QA (deadline)') + data(7, graph) + data(8, integer(2, 14)))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    parser.add_argument('--iterations', type=int, default=500_000)
    args = parser.parse_args()
    if not 1 <= args.iterations <= 1_000_000:
        parser.error('--iterations must be between 1 and 1000000')
    args.directory.mkdir(parents=True, exist_ok=True)
    write_model(args.directory / 'canonical.onnx', 'input')
    write_slow_model(args.directory / 'deadline_loop.onnx', args.iterations)
