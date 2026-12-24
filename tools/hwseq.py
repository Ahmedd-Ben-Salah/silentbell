import sys
import time

import serial


def run(cmds, port_name="/dev/ttyACM0", reset=True):
    with serial.Serial(port_name, 115200, timeout=0.1) as p:
        p.dtr = False
        p.rts = False
        if reset:
            p.rts = True
            time.sleep(0.1)
            p.rts = False
        buf = b""
        end = time.time() + 6
        while time.time() < end and b"hw_test>" not in buf:
            buf += p.read(512)
        if b"hw_test>" not in buf:
            p.write(b"\r\n")
            time.sleep(0.5)
            buf += p.read(4096)
        sys.stdout.write(buf.decode(errors="replace").replace("\r", ""))
        for cmd in cmds:
            print(f"\n>>> {cmd}", flush=True)
            p.write((cmd + "\r\n").encode())
            out = b""
            end = time.time() + 180
            while time.time() < end and not out.rstrip().endswith(b"hw_test>"):
                out += p.read(1024)
            sys.stdout.write(out.decode(errors="replace").replace("\r", ""))
            sys.stdout.flush()


if __name__ == "__main__":
    run(sys.argv[1:])
