import sys
import time

import serial


def main():
    port_name = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyACM0"
    out = sys.argv[2] if len(sys.argv) > 2 else "frame.jpg"
    with serial.Serial(port_name, 115200, timeout=0.1) as port:
        port.dtr = False
        port.rts = True
        time.sleep(0.1)
        port.rts = False
        buf = b""
        end = time.time() + 5
        while time.time() < end and b"hw_test>" not in buf:
            buf += port.read(256)
        port.write(b"cam dump\r\n")
        buf = b""
        end = time.time() + 30
        while time.time() < end and b"CAM DUMP END" not in buf:
            buf += port.read(4096)
    data = bytearray()
    for line in buf.decode(errors="replace").splitlines():
        if line.startswith("CAM HEX "):
            data += bytes.fromhex(line[8:].strip())
        elif line.startswith("CAM ") and "HEX" not in line:
            print(line)
    with open(out, "wb") as f:
        f.write(data)
    print(f"saved {len(data)} bytes to {out}")


if __name__ == "__main__":
    main()
