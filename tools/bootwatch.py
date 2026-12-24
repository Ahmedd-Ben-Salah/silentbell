import os
import sys
import time

import serial


def main():
    path = "/dev/ttyACM0"
    deadline = time.time() + float(sys.argv[1] if len(sys.argv) > 1 else 120)
    while os.path.exists(path) and time.time() < deadline:
        time.sleep(0.05)
    print("unplugged", flush=True)
    while not os.path.exists(path) and time.time() < deadline:
        time.sleep(0.02)
    port = serial.Serial()
    port.port = path
    port.baudrate = 115200
    port.timeout = 0.1
    port.dtr = False
    port.rts = False
    for _ in range(50):
        try:
            port.open()
            break
        except serial.SerialException:
            time.sleep(0.02)
    print("plugged", flush=True)
    out = b""
    end = time.time() + 4
    while time.time() < end:
        out += port.read(4096)
    print(out.decode(errors="replace")[:600])


if __name__ == "__main__":
    main()
