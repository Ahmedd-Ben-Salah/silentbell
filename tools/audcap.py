import sys
import time

import serial


def main():
    port_name = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyACM0"
    prefix = sys.argv[2] if len(sys.argv) > 2 else "capture"
    with serial.Serial(port_name, 115200, timeout=0.1) as port:
        port.dtr = False
        port.rts = True
        time.sleep(0.1)
        port.rts = False
        buf = b""
        end = time.time() + 6
        while time.time() < end and b"hw_test>" not in buf:
            buf += port.read(512)
        port.write(b"aud start\r\n")
        time.sleep(3)
        port.reset_input_buffer()
        port.write(b"aud dump\r\n")
        buf = b""
        end = time.time() + 20
        while time.time() < end and b"AUD DUMP END" not in buf:
            buf += port.read(4096)
    raw, mag, head = [], [], ""
    for line in buf.decode(errors="replace").splitlines():
        if line.startswith("AUD RAW"):
            raw += [int(v) for v in line.split()[2:]]
        elif line.startswith("AUD MAG"):
            mag += [float(v) for v in line.split()[2:]]
        elif line.startswith("AUD DUMP fs="):
            head = line
    print(head)
    fs = float(head.split("fs=")[1].split()[0]) if head else 8000.0
    n = len(raw)
    with open(prefix + "_raw.csv", "w") as f:
        f.write("t_ms,raw\n")
        for i, v in enumerate(raw):
            f.write(f"{i * 1000.0 / fs:.4f},{v}\n")
    with open(prefix + "_spectrum.csv", "w") as f:
        f.write("freq_hz,power\n")
        for k, v in enumerate(mag):
            f.write(f"{k * fs / n:.2f},{v}\n")
    print(f"saved {n} samples to {prefix}_raw.csv and {len(mag)} bins to {prefix}_spectrum.csv")


if __name__ == "__main__":
    main()
