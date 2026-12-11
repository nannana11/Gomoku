"""Write deterministic model contracts without requiring an ONNX Python SDK."""

import argparse
from pathlib import Path
import struct


def varint(n):
    result = bytearray()
    while n >= 128:
        result.append((n & 127) | 128)
        n >>= 7
    result.append(n)
    return bytes(result)


def integer(field, n):
    return varint(field << 3) + varint(n)


def data(field, payload):
    if isinstance(payload, str):
        payload = payload.encode('utf-8')
    return varint((field << 3) | 2) + varint(len(payload)) + payload


def tensor_info(name, shape):
    dimensions = b''.join(data(1, integer(1, dim) if isinstance(dim, int) else data(2, dim)) for dim in shape)
    tensor = integer(1, 1) + data(2, dimensions)
    return data(1, name) + data(2, data(1, tensor))


def tensor_data(name, shape, numbers):
    dims = b''.join(integer(1, dim) for dim in shape)
    return dims + integer(2, 1) + data(8, name) + data(9, struct.pack(f'<{len(numbers)}f', *numbers))


def node(inputs, output, operation):
    return b''.join(data(1, value) for value in inputs) + data(2, output) + data(4, operation)


def write_model(path, input_name, batch=1, invalid_value=False):
    # Canonical features for H8 and O15 test both player planes and the empty-plane index.
    weights = [0.0] * 675
    weights[112] = float('nan') if invalid_value else 0.25
    weights[225 + 112] = -0.25
    weights[450 + 224] = 0.125
    graph = (
        data(1, node([input_name], 'flattened', 'Flatten'))
        + data(1, node(['flattened', 'evaluation_weights'], 'value', 'MatMul'))
        + data(1, node(['logit_weights'], 'policy_logits', 'Identity'))
        + data(2, 'Gomoku canonical feature fixture')
        + data(5, tensor_data('logit_weights', [1, 225], [index / 10.0 for index in range(225)]))
        + data(5, tensor_data('evaluation_weights', [675, 1], weights))
        + data(11, tensor_info(input_name, [batch, 3, 15, 15]))
        + data(12, tensor_info('value', [batch, 1]))
        + data(12, tensor_info('policy_logits', [1, 225]))
    )
    path.write_bytes(integer(1, 8) + data(2, 'Gomoku fixture QA') + data(7, graph) + data(8, integer(2, 14)))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    directory = parser.parse_args().directory
    directory.mkdir(parents=True, exist_ok=True)
    write_model(directory / 'canonical.onnx', 'input')
    write_model(directory / 'invalid_value.onnx', 'input', invalid_value=True)
    write_model(directory / 'wrong_input.onnx', 'wrong_input')
    write_model(directory / '动态棋局.onnx', 'input', batch='batch')
