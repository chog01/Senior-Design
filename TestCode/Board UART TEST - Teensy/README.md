# Pi <-> Teensy UART link test (Teensy side)

Checks that the Pi Zero 2 W (PI_Board) and Teensy 4.0 (Turret_Driver) can talk over UART in both directions. This project is the Teensy firmware. The Pi script is in `Documents/Class/Senior Design/Code/Board UART TEST - PI`.

## Wiring (from the schematics)

| Signal | Teensy 4.0 | Turret_Driver J2 | PI_Board J1 | Pi Zero 2 W |
|---|---|---|---|---|
| Teensy -> Pi | pin 14 (TX3), via R11 100 Ω | pin 8 `Teensy_TX` | pin 8 `PI_RX` | GPIO15 / RXD0 (pin 10) |
| Pi -> Teensy | pin 15 (RX3), 10k pull-up R12 | pin 4 `Teensy_RX` | pin 4 `PI_TX` | GPIO14 / TXD0 (pin 8), via R2 100 Ω |

Firmware uses `Serial3` at 115200 baud.

## Use

Flash `src/main.cpp` with PlatformIO. At power-up all three LEDs light for 0.5 s (lamp test). After that:

- **Status (pin 11)** toggles on every good frame from the Pi.
- **Fault (pin 20)** flashes on a bad checksum, a malformed frame or an overflow.
- **MotorReady (pin 12)** stays on while the link is up (a good frame in the last 3 s).

The USB serial monitor at 115200 shows every frame in both directions (`TX>` / `RX<`). Anything you type there is sent to the Pi.

Then run the test from the Pi: see `Documents/Class/Senior Design/Code/Board UART TEST - PI/README.md`.

## Protocol

ASCII lines ending in `\n`, each `BODY*CS`, where `CS` is the XOR of the bytes in `BODY` as two hex digits.

| Direction | Frame |
|---|---|
| Pi -> Teensy | `PING,<seq>,<payload>*CS` |
| Teensy -> Pi | `PONG,<seq>,<payload>*CS` (payload echoed) |
| Teensy -> Pi | `NAK,<seq or ?>,<reason>*CS` |
| Teensy -> Pi | `HELLO,<uptime_ms>,<rx_ok>,<rx_bad>*CS` (once a second) |
