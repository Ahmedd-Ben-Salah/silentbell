import base64
import re
import sys
import time
from pathlib import Path

import serial

CHUNK = 300


def open_port(path):
    port = serial.Serial()
    port.port = path
    port.baudrate = 115200
    port.timeout = 0.1
    port.dtr = False
    port.rts = False
    port.open()
    return port


def send(port, line, pattern, timeout=5.0):
    port.reset_input_buffer()
    port.write((line + "\r\n").encode())
    end = time.time() + timeout
    out = b""
    while time.time() < end:
        out += port.read(1024)
        m = re.search(pattern, out.decode(errors="replace"))
        if m:
            return m
    raise RuntimeError(f"no answer to {line[:40]}: {out[-200:]!r}")


def main():
    port = open_port(sys.argv[1])
    for path in map(Path, sys.argv[2:]):
        data = path.read_bytes()
        offset = 0
        start = time.time()
        while offset < len(data):
            chunk = base64.b64encode(data[offset:offset + CHUNK]).decode()
            m = send(port, f"sign put {path.name} {offset} {chunk}", r"SIGN put (ok (\d+)|error[^\r\n]*)")
            if not m.group(1).startswith("ok"):
                raise RuntimeError(m.group(1))
            offset = int(m.group(2))
        print(f"{path.name} {len(data)} bytes in {time.time() - start:.1f} s")
    port.close()


if __name__ == "__main__":
    main()
