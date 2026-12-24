import sys
import time

import serial


def main():
    command = sys.argv[1]
    wait = float(sys.argv[2]) if len(sys.argv) > 2 else 3
    port = serial.Serial()
    port.port = "/dev/ttyACM0"
    port.baudrate = 115200
    port.timeout = 0.2
    port.dtr = False
    port.rts = False
    port.open()
    port.reset_input_buffer()
    port.write((command + "\r\n").encode())
    end = time.time() + wait
    out = b""
    while time.time() < end:
        out += port.read(2048)
    sys.stdout.write(out.decode(errors="replace"))
    port.close()


if __name__ == "__main__":
    main()
