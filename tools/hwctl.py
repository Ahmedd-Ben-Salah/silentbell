import argparse
import sys
import time

import serial


def reset(port):
    port.dtr = False
    port.rts = True
    time.sleep(0.1)
    port.rts = False
    time.sleep(0.05)


def read_for(port, seconds, until=None):
    end = time.time() + seconds
    buf = b""
    while time.time() < end:
        chunk = port.read(port.in_waiting or 1)
        if chunk:
            buf += chunk
            sys.stdout.write(chunk.decode(errors="replace"))
            sys.stdout.flush()
            if until and until.encode() in buf:
                break
    return buf


def main():
    p = argparse.ArgumentParser()
    p.add_argument("-p", "--port", default="/dev/ttyACM0")
    p.add_argument("-b", "--baud", type=int, default=115200)
    p.add_argument("-t", "--time", type=float, default=5.0)
    p.add_argument("--no-reset", dest="reset", action="store_false")
    p.add_argument("cmd", nargs="?")
    a = p.parse_args()

    with serial.Serial(a.port, a.baud, timeout=0.1) as port:
        port.dtr = False
        port.rts = False
        if a.reset:
            reset(port)
        seen = read_for(port, 4.0, until="hw_test>")
        if b"hw_test>" not in seen:
            port.write(b"\r\n")
            read_for(port, 1.0, until="hw_test>")
        if a.cmd:
            port.write((a.cmd + "\r\n").encode())
            read_for(port, a.time, until="hw_test>")


if __name__ == "__main__":
    main()
