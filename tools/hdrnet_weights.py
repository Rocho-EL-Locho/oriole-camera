#!/usr/bin/env python3
"""Write the HDRnet weights (Google's LTM network from libgoog_catpipe.so, deobfuscated frozen_graph.pb) into a
simple archive for libcamera (soft IPA, algorithm Ltm). Local to the Pixel 6 port (camera K.5c).

  python3 -I hdrnet_weights.py <frozen_graph.pb> <output.hdrw>

Format (little endian): "HDRW", u32 version 1, u32 count; per tensor: u32 name length, name (UTF-8),
u32 rank, u32 dims[rank], float32 data row by row as in TensorFlow (convolutions [kh, kw, ci, co],
fully connected [in, out]). Only float32 constants; the graph structure is fixed in the C++ code (HDRnet).
"""
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from graphdef import graph  # noqa: E402

EXPECTED = ['splat/conv1', 'splat/conv2', 'splat/conv3', 'splat/conv4', 'local/conv1', 'local/conv2',
            'global/conv1', 'global/conv2', 'global/fc1', 'global/fc2', 'global/fc3', 'prediction/conv1']


def main(src, dst):
    nodes = graph(open(src, 'rb').read())
    weights = {}
    for k in nodes:
        if k['op'] != 'Const':
            continue
        v = k['attr']['value']['value']
        if isinstance(v, np.ndarray) and v.dtype == np.float32:
            name = k['name'].replace('inference/coefficients/', '')
            weights[name] = np.ascontiguousarray(v, dtype='<f4')
    for layer in EXPECTED:
        if layer + '/weights' not in weights:
            raise SystemExit(f'missing: {layer}/weights')
    with open(dst, 'wb') as f:
        f.write(b'HDRW' + struct.pack('<II', 1, len(weights)))
        for name in sorted(weights):
            v = weights[name]
            n = name.encode()
            f.write(struct.pack('<I', len(n)) + n + struct.pack('<I', v.ndim))
            f.write(struct.pack(f'<{v.ndim}I', *v.shape))
            f.write(v.tobytes())
    total = sum(v.size for v in weights.values())
    print(f'{len(weights)} tensors, {total} weights → {dst}')
    for name in sorted(weights):
        print(f'  {name:28} {list(weights[name].shape)}')


if __name__ == '__main__':
    main(*sys.argv[1:3])
