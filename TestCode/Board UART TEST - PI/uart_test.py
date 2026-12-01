#!/usr/bin/env python3
"""Pi Zero 2 W side of the Teensy <-> Pi UART link test.

Run on the Pi:   python3 uart_test.py [--port /dev/serial0] [--count 200]

Step 1 listens for the Teensy's HELLO frames (proves Teensy -> Pi).
Step 2 sends PING frames with random payloads and checks every PONG
(proves Pi -> Teensy -> Pi), then reports loss, corruption and latency.

Needs pyserial:  sudo apt install python3-serial
"""
import argparse
import random
import string
import sys
import time

import serial


def checksum(body: str) -> int:
    cs = 0
    for b in body.encode("ascii"):
        cs ^= b
    return cs


def make_frame(body: str) -> bytes:
    return f"{body}*{checksum(body):02X}\n".encode("ascii")


def parse_frame(raw: bytes):
    """Return the frame body, or None if it is malformed or fails its checksum."""
    try:
        line = raw.decode("ascii").strip()
    except UnicodeDecodeError:
        return None
    if len(line) < 4 or line[-3] != "*":
        return None
    body, cs = line[:-3], line[-2:]
    try:
        if int(cs, 16) != checksum(body):
            return None
    except ValueError:
        return None
    return body


def wait_for_hello(ser, timeout_s):
    print(f"[1/2] Listening for Teensy HELLO (up to {timeout_s:.0f} s)...")
    deadline = time.monotonic() + timeout_s
    junk = 0
    while time.monotonic() < deadline:
        raw = ser.readline()
        if not raw:
            continue
        body = parse_frame(raw)
        if body and body.startswith("HELLO,"):
            _, uptime, ok, bad = body.split(",")
            print(f"      OK  Teensy -> Pi works. Teensy uptime {int(uptime) / 1000:.1f} s, "
                  f"frames seen by Teensy so far: {ok} good / {bad} bad")
            return True
        junk += 1
        print(f"      ?   unexpected/corrupt line: {raw!r}")
    print("      FAIL no valid HELLO received.")
    if junk:
        print("           Garbage was received, which usually means a baud mismatch or the "
              "mini-UART is active (see README).")
    else:
        print("           Nothing received at all: check the cable, J1/J2 pinout, that the Teensy "
              "is powered and flashed, and that the serial console is disabled on the Pi.")
    return False


def ping_test(ser, count, payload_len, timeout_s):
    print(f"[2/2] Sending {count} PINGs with {payload_len}-byte payloads...")
    alphabet = string.ascii_letters + string.digits
    ok = lost = corrupt = nak = 0
    rtts = []

    for seq in range(count):
        payload = "".join(random.choices(alphabet, k=payload_len))
        ser.reset_input_buffer()
        t0 = time.perf_counter()
        ser.write(make_frame(f"PING,{seq},{payload}"))

        deadline = time.monotonic() + timeout_s
        result = "lost"
        while time.monotonic() < deadline:
            raw = ser.readline()
            if not raw:
                continue
            body = parse_frame(raw)
            if body is None:
                result = "corrupt"
                break
            if body.startswith("HELLO,"):
                continue  # heartbeat, ignore
            if body.startswith("NAK,"):
                result = "nak"
                print(f"      seq {seq}: Teensy NAK -> {body}")
                break
            parts = body.split(",", 2)
            if parts[0] == "PONG" and len(parts) == 3 and parts[1] == str(seq):
                result = "ok" if parts[2] == payload else "corrupt"
                break
            # stale/out-of-order reply: keep waiting

        if result == "ok":
            ok += 1
            rtts.append((time.perf_counter() - t0) * 1000)
        elif result == "lost":
            lost += 1
            print(f"      seq {seq}: no reply")
        elif result == "corrupt":
            corrupt += 1
            print(f"      seq {seq}: corrupt reply")
        else:
            nak += 1

    print()
    print(f"      sent {count}  ok {ok}  lost {lost}  corrupt {corrupt}  nak {nak}")
    if rtts:
        rtts.sort()
        print(f"      round trip ms: min {rtts[0]:.2f}  median {rtts[len(rtts) // 2]:.2f}  "
              f"max {rtts[-1]:.2f}")
    return ok == count


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", default="/dev/serial0")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--count", type=int, default=200)
    ap.add_argument("--payload", type=int, default=64, help="payload length in bytes")
    ap.add_argument("--timeout", type=float, default=0.5, help="per-PING reply timeout (s)")
    args = ap.parse_args()

    try:
        ser = serial.Serial(args.port, args.baud, timeout=0.1)
    except serial.SerialException as e:
        sys.exit(f"Could not open {args.port}: {e}")

    print(f"Port {args.port} @ {args.baud} baud\n")
    with ser:
        hello_ok = wait_for_hello(ser, timeout_s=3.0)
        print()
        ping_ok = ping_test(ser, args.count, args.payload, args.timeout)

    print()
    if hello_ok and ping_ok:
        print("PASS: Teensy and Pi communicate in both directions.")
        sys.exit(0)
    if hello_ok:
        print("FAIL: Teensy -> Pi works, but Pi -> Teensy (or the reply) is failing.")
    elif ping_ok:
        print("FAIL: PINGs passed but no HELLO was seen. Unusual: rerun the test.")
    else:
        print("FAIL: no working communication.")
    sys.exit(1)


if __name__ == "__main__":
    main()
