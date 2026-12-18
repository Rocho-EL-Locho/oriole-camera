#!/usr/bin/env python3
"""Test client for the gcam AE service (protocol gcam-ae-protocol.h): gray scene at several brightness levels.

  python3 -I gcam-ae-client.py <socket-path>
"""
import socket
import struct
import sys

MAGIC = 0x31454147
H, V = 64, 48
Z = H * V
REQUEST = struct.Struct('<IIIIiIqii4f5f4f9f3fI')
RESPONSE = struct.Struct('<Ii9fi3f')
assert REQUEST.size == 144 and RESPONSE.size == 60


def request(sock, gray, exposure_ms=10.0, gain=1.0):
    head = REQUEST.pack(MAGIC, 0, H, V, 959, 0, 0,
                        1, 5,                                # sensor_id, ux_mode (third-party app)
                        16.0, -1.0, 100.0, 2.0,              # SensorInfo
                        exposure_ms * gain, 24.0, -1.0, exposure_ms, gain,
                        2.0, 1.0, 1.0, 1.6,                  # WB RGGB
                        1, 0, 0, 0, 1, 0, 0, 0, 1,           # CCM
                        0.013, 66.7, 0.0, 0)
    pixel = 171
    factor = (0.5, 1.0, 1.0, 0.625)                          # R, Gr, Gb, B
    sums = b''.join(struct.pack(f'<{Z}I', *([int(gray * f * pixel)] * Z)) for f in factor)
    counts = b''.join(struct.pack(f'<{Z}H', *([pixel] * Z)) for _ in factor)
    empty32 = bytes(4 * 4 * Z)
    empty16 = bytes(4 * 2 * Z)
    sock.sendall(head + sums + counts + empty32 + empty16)
    data = b''
    while len(data) < RESPONSE.size:
        part = sock.recv(RESPONSE.size - len(data))
        if not part:
            raise SystemExit('Service closed the connection')
        data += part
    return RESPONSE.unpack(data)


def main(path):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.connect(path)
    print(f'{"Gray":>6} {"rc":>3} {"f_short":>8} {"f_long":>8} {"Bright":>8} {"rcF":>4} '
          f'{"Time_ms":>8} {"Gain":>6} {"Dur":>6}')
    for gray in (2, 10, 40, 120, 300, 600, 900):
        w = request(s, gray)
        (_, rc, fs, fl, _fp, _is, _il, _ip, bright, _ls, _su, rcf, exp_time, gain, duration) = w
        print(f'{gray:6} {rc:3} {fs:8.2f} {fl:8.2f} {bright:8.2f} {rcf:4} {exp_time:8.2f} {gain:6.2f} {duration:6.2f}')
    s.close()


if __name__ == '__main__':
    main(sys.argv[1])
