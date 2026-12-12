#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Linux raw 115200-8N1 external USART1 qualifier. No third-party modules."""
import argparse
import fcntl
import os
import select
import termios
import time
import tty

TIMEOUT = 15.0


def pattern(count, seed):
    return bytes(((i * 73) ^ (i >> 8) ^ (i >> 16) ^ seed) & 255
                 for i in range(count))


def wait(fd, writing, deadline):
    remaining = deadline - time.monotonic()
    if remaining <= 0:
        raise TimeoutError("serial phase deadline")
    r, w, _ = select.select([] if writing else [fd],
                            [fd] if writing else [], [], remaining)
    if not (r or w):
        raise TimeoutError("serial phase deadline")


def write_all(fd, payload):
    deadline = time.monotonic() + TIMEOUT
    view = memoryview(payload)
    while view:
        wait(fd, True, deadline)
        try:
            n = os.write(fd, view)
        except BlockingIOError:
            continue
        if n <= 0:
            raise OSError("serial write made no progress")
        view = view[n:]


def read_exact(fd, count):
    deadline = time.monotonic() + TIMEOUT
    data = bytearray()
    while len(data) < count:
        wait(fd, False, deadline)
        try:
            part = os.read(fd, count - len(data))
        except BlockingIOError:
            continue
        if not part:
            raise OSError("serial disconnected")
        data.extend(part)
    return bytes(data)


def expect(fd, expected):
    got = read_exact(fd, len(expected))
    if got != expected:
        first = next(i for i, (a, b) in enumerate(zip(got, expected)) if a != b)
        raise ValueError(f"mismatch at {first}: got {got[first]:02x}, "
                         f"expected {expected[first]:02x}")


def configure(fd):
    tty.setraw(fd)
    attrs = termios.tcgetattr(fd)
    attrs[0] &= ~(termios.IXON | termios.IXOFF | termios.IXANY)
    attrs[2] &= ~(termios.PARENB | termios.CSTOPB | termios.CSIZE |
                  getattr(termios, "CRTSCTS", 0))
    attrs[2] |= termios.CS8 | termios.CREAD | termios.CLOCAL
    attrs[4] = attrs[5] = termios.B115200
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    termios.tcflush(fd, termios.TCIOFLUSH)


def run(fd):
    write_all(fd, b"\xa1")
    expect(fd, b"\xa1")
    begin = time.monotonic()
    write_all(fd, pattern(32768, 0x31))
    expect(fd, b"\xa2")
    seconds = time.monotonic() - begin
    print(f"RX 32768 bytes acknowledged, elapsed={seconds:.6f}s, "
          f"payload_rate={32768 / seconds:.1f} B/s", flush=True)
    write_all(fd, pattern(384, 0x52))
    expect(fd, b"\xa3")
    print("Overflow phase acknowledged", flush=True)
    write_all(fd, pattern(512, 0x63))
    expect(fd, b"\xa4")
    print("Overflow recovery acknowledged", flush=True)
    # Linux ioctl numbers: TIOCSBRK/TIOCCBRK, not all adapters implement them.
    fcntl.ioctl(fd, getattr(termios, "TIOCSBRK", 0x5427), 0)
    try:
        time.sleep(0.030)
    finally:
        fcntl.ioctl(fd, getattr(termios, "TIOCCBRK", 0x5428), 0)
    expect(fd, b"\xa5")
    write_all(fd, pattern(512, 0x74))
    expect(fd, b"\xa6")
    begin = time.monotonic()
    expect(fd, pattern(4096, 0x85))
    print(f"TX 4096 bytes exact, read_elapsed={time.monotonic()-begin:.6f}s")
    print("HOST UART EXTERNAL: PASS", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--device", required=True)
    args = parser.parse_args()
    fd = os.open(args.device, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        fcntl.ioctl(fd, termios.TIOCEXCL)
        configure(fd)
        print(f"Serial: {args.device}, 115200 8N1, no flow control", flush=True)
        run(fd)
    finally:
        os.close(fd)


if __name__ == "__main__":
    main()
