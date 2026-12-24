import sys
import time

import serial


def main():
    port_name = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyACM0"
    seconds = float(sys.argv[2]) if len(sys.argv) > 2 else 20
    port = serial.Serial()
    port.port = port_name
    port.baudrate = 115200
    port.timeout = 0.2
    port.dtr = False
    port.rts = False
    port.open()
    end = time.time() + seconds
    while time.time() < end:
        data = port.read(512)
        if data:
            sys.stdout.write(data.decode(errors="replace"))
            sys.stdout.flush()
    port.write(b"det stat\r\n")
    time.sleep(0.5)
    sys.stdout.write(port.read(2048).decode(errors="replace"))
    port.close()


if __name__ == "__main__":
    main()
