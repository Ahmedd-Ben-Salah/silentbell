import re
import sys
import time

import serial


def fetch(port, name):
    port.reset_input_buffer()
    port.write(f"sign get {name}\r\n".encode())
    buf = b""
    end = time.time() + 30
    while time.time() < end and b"CAM DUMP END" not in buf and b"SIGN get error" not in buf:
        buf += port.read(4096)
    text = buf.decode(errors="replace")
    head = re.search(r"CAM DUMP BEGIN (\d+)", text)
    if head is None:
        return None
    data = bytearray()
    for line in text.splitlines():
        if line.startswith("CAM HEX "):
            hexpart = line[8:].strip()
            if not re.fullmatch(r"(?:[0-9a-f]{2})+", hexpart):
                return None
            data += bytes.fromhex(hexpart)
    return bytes(data) if len(data) == int(head.group(1)) else None


def main():
    port_name, name, out = sys.argv[1], sys.argv[2], sys.argv[3]
    with serial.Serial(port_name, 115200, timeout=0.2) as port:
        port.dtr = False
        port.rts = False
        port.write(b"\r\n")
        time.sleep(0.3)
        for attempt in range(5):
            data = fetch(port, name)
            if data is not None:
                with open(out, "wb") as f:
                    f.write(data)
                print(f"saved {len(data)} bytes to {out} (attempt {attempt + 1})")
                return
    print("transfer failed")
    sys.exit(1)


if __name__ == "__main__":
    main()
