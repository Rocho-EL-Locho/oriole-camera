#!/usr/bin/env python3
"""Probe client for the PDAF service (protocol pdaf-protocol.h, camera K.6e).

pdaf-client.py <socket> <dcc.bin> <pd-file> full|bin <lens-logical> [n]
"""
import socket
import struct
import sys

MAGIC = 0x31464450
FMT = '<12I I4f2i3f'           # struct pdaf_request, 88 bytes
assert struct.calcsize(FMT) == 88


def request(kind, **f):
    g = dict(pd_width=0, pd_height=0, pd_sensor_width=0, pd_sensor_height=0, downsample=0,
             infinity=0, macro=0, dcc_width=0, dcc_height=0, dcc_offset=0, tiles=0,
             roi=(0.0, 0.0, 0.0, 0.0), fps=0, lens=0, gain=0.0, exp_ns=0.0, bv=0.0)
    g.update(f)
    return struct.pack(FMT, MAGIC, kind, g['pd_width'], g['pd_height'], g['pd_sensor_width'],
                       g['pd_sensor_height'], g['downsample'], g['infinity'] & 0xffffffff,
                       g['macro'] & 0xffffffff, g['dcc_width'], g['dcc_height'], g['dcc_offset'],
                       g['tiles'], *g['roi'], g['fps'], g['lens'], g['gain'], g['exp_ns'],
                       g['bv'])


def read_exact(s, n):
    b = b''
    while len(b) < n:
        t = s.recv(n - len(b))
        if not t:
            raise SystemExit('Connection closed')
        b += t
    return b


def main():
    sock, dcc, pd_path, mode, lens = sys.argv[1:6]
    n = int(sys.argv[6]) if len(sys.argv) > 6 else 4
    binned = mode == 'bin'
    pdw, pdh = (1008, 384) if binned else (2032, 768)
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.connect(sock)
    s.sendall(request(0, pd_width=pdw, pd_height=pdh, pd_sensor_width=2032, pd_sensor_height=768,
                      downsample=2 if binned else 1, infinity=416, macro=3443, dcc_width=8,
                      dcc_height=6, dcc_offset=1) + open(dcc, 'rb').read())
    magic, rc, k, ms = struct.unpack('<IiIf', read_exact(s, 16))
    print(f'START rc {rc} {ms:.1f} ms')
    pd = open(pd_path, 'rb').read()[:pdw * 2 * pdh * 5 // 4]
    for _ in range(3):
        s.sendall(request(1, tiles=n, roi=(0.25, 0.25, 0.75, 0.75), fps=30, lens=int(lens),
                          gain=8.0, exp_ns=20e6, bv=0.0) + pd)
        magic, rc, k, ms = struct.unpack('<IiIf', read_exact(s, 16))
        values = [struct.unpack('<3f', read_exact(s, 12)) for _ in range(k)]
        print(f'FRAME rc {rc} {ms:.1f} ms, defocus:', ' '.join(f'{d:.0f}/{c:.1f}' for _, c, d in values))


if __name__ == '__main__':
    main()
