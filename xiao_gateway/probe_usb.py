"""Read-only Meshtastic USB identity probe; no config writes or radio packets.

Uses the serial framing/field tags in the pinned firmware. Prints only firmware
version, hardware model and config-completion status, never channels/keys/peers.
"""
import argparse
import secrets
import struct
import time

import serial


def varint(value):
    result = bytearray()
    while value > 127:
        result.append((value & 127) | 128)
        value >>= 7
    result.append(value)
    return bytes(result)


def fields(data):
    at = 0

    def number():
        nonlocal at
        value = 0
        for shift in range(0, 70, 7):
            if at >= len(data):
                raise ValueError('Truncated varint')
            byte = data[at]
            at += 1
            if shift == 63 and byte > 1:
                raise ValueError('Varint overflow')
            value |= (byte & 127) << shift
            if not byte & 128:
                return value
        raise ValueError('Overlong varint')

    while at < len(data):
        key = number()
        tag, wire = key >> 3, key & 7
        if not tag:
            raise ValueError('Invalid field tag')
        if wire == 0:
            value = number()
        elif wire in (1, 2, 5):
            size = number() if wire == 2 else (8 if wire == 1 else 4)
            if size > len(data) - at:
                raise ValueError('Truncated field')
            value = data[at:at + size]
            at += size
        else:
            raise ValueError('Unsupported wire type')
        yield tag, wire, value


def probe(port, timeout=25):
    request = secrets.randbelow(0x7ffffffe) + 1
    payload = b'\x18' + varint(request)  # ToRadio.want_config_id, not packet
    link = serial.Serial(port=None, baudrate=115200, timeout=0.2,
                         write_timeout=2)
    link.dtr, link.rts, link.port = True, False, port
    version, model, complete = None, None, False
    buffer = bytearray()
    try:
        link.open()
        link.write(b'\x94\xc3' + struct.pack('>H', len(payload)) + payload)
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            buffer.extend(link.read(min(max(link.in_waiting, 1), 4096)))
            while True:
                start = buffer.find(b'\x94\xc3')
                if start < 0:
                    buffer[:] = buffer[-1:]  # preserve possible split header
                    break
                del buffer[:start]
                if len(buffer) < 4:
                    break
                size = struct.unpack('>H', buffer[2:4])[0]
                if not 0 < size <= 2048:
                    del buffer[0]
                    continue
                if len(buffer) < size + 4:
                    break
                frame = bytes(buffer[4:size + 4])
                del buffer[:size + 4]
                try:
                    for tag, wire, value in fields(frame):
                        if tag == 13 and wire == 2:  # FromRadio.metadata
                            for subtag, subwire, item in fields(value):
                                if subtag == 1 and subwire == 2:
                                    version = item.decode('utf-8', 'strict')
                                if subtag == 9 and subwire == 0:
                                    model = item
                        if tag == 7 and wire == 0 and value == request:
                            complete = True
                except (ValueError, UnicodeError):
                    continue
                if complete and version is not None and model is not None:
                    print('Firmware:', version)
                    print('Hardware model:', model)
                    print('USB API config handshake: PASS')
                    return version, model
        raise RuntimeError('USB API identity/config handshake did not complete')
    finally:
        link.close()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', required=True)
    args = parser.parse_args()
    probe(args.port)
