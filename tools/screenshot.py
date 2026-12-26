"""Control the board over USB and save its screen as PNG files (needs pyserial).

Usage: screenshot.py <output folder> <step> [<step> ...]
A step is a console command, such as "tap 160 200", with an optional wait in seconds after @,
or "shot:<name>" to save the screen as <name>.png. Opening the port usually restarts the board.
"""
import os
import re
import struct
import sys
import time
import zlib

import serial


def save_png(path, rows):
    """rows: lists of RGB565 pixels."""
    raw = b''.join(b'\0' + b''.join(bytes(((p >> 11) * 255 // 31, (p >> 5 & 63) * 255 // 63, (p & 31) * 255 // 31))
                                    for p in row) for row in rows)
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', len(rows[0]), len(rows), 8, 2, 0, 0, 0))
                + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))


class Board:
    def __init__(self, port='COM8', boot=13):
        self.port = serial.Serial()
        self.port.port, self.port.baudrate, self.port.timeout = port, 115200, 0.05
        self.port.dtr = self.port.rts = False
        self.port.open()
        self.log = self.read(boot)

    def read(self, seconds):
        end, data = time.time() + seconds, b''
        while time.time() < end:
            data += self.port.read(65536)
        return data.decode('utf8', 'replace')

    def send(self, command, wait=1.2):
        self.port.write((command + '\n').encode())
        return self.read(wait)

    def shot(self, path):
        for _ in range(4):
            self.port.write(b'shot\n')
            rows, text, end = {}, '', time.time() + 12
            while len(rows) < 480 and time.time() < end:
                text += self.port.read(65536).decode('utf8', 'replace')
                *lines, text = text.split('\n')
                for line in lines:
                    m = re.search(r'\[SHOT\] (\d+) ((?:[0-9a-f]{7})+)\r?$', line)
                    if m:
                        runs = re.findall('(...)(....)', m[2])
                        row = [int(p, 16) for n, p in runs for _ in range(int(n, 16))]
                        if len(row) == 320:
                            rows[int(m[1])] = row
            if len(rows) == 480:
                self.last = [rows[y] for y in range(480)]
                save_png(path, self.last)
                return True
        print('screenshot failed:', path)
        return False


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    board = Board()
    for step in sys.argv[2:]:
        if step.startswith('shot:'):
            board.shot(os.path.join(out, step[5:] + '.png'))
        else:
            command, _, wait = step.partition('@')
            print('>>', command)
            print(board.send(command, float(wait or 1.2)).strip())


if __name__ == '__main__':
    main()
