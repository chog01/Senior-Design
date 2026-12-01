# Pi <-> Teensy UART link test (Pi side)

This project runs on the Pi Zero 2 W. It needs the Teensy firmware from the `Board UART TEST - Teensy` PlatformIO project flashed to the Turret_Driver board.

## Wiring

| Signal | Pi Zero 2 W | PI_Board J1 | Turret_Driver J2 | Teensy 4.0 |
|---|---|---|---|---|
| Pi -> Teensy | GPIO14 / TXD0 (pin 8), via R2 100 Ω | pin 4 `PI_TX` | pin 4 `Teensy_RX` | pin 15 (RX3) |
| Teensy -> Pi | GPIO15 / RXD0 (pin 10) | pin 8 `PI_RX` | pin 8 `Teensy_TX` | pin 14 (TX3) |

## One-time Pi setup

GPIO14/15 have to use the full PL011 UART with no Linux console on it:

```bash
sudo raspi-config   # Interface Options -> Serial Port
                    #   login shell over serial: No
                    #   serial port hardware enabled: Yes
```

Then add this line to `/boot/firmware/config.txt` (`/boot/config.txt` on older OS releases):

```
dtoverlay=disable-bt
```

Reboot. Without `disable-bt`, the Pi uses the mini-UART, whose baud rate drifts with the CPU clock, so you get garbage or dropped bytes. If you need Bluetooth, use `dtoverlay=miniuart-bt` instead.

Install the dependency:

```bash
sudo apt install python3-serial     # or: pip install -r requirements.txt
```

## Copy to the Pi and run

```bash
scp -r "Board UART TEST - PI" pi@<pi-address>:~/
ssh pi@<pi-address>
cd ~/"Board UART TEST - PI"
python3 uart_test.py                      # 200 pings, 64-byte payloads
python3 uart_test.py --count 2000 --payload 150
python3 uart_test.py --baud 1000000       # change PI_BAUD in the Teensy main.cpp to match
```

Step 1 waits for the Teensy's once-a-second `HELLO`, which proves Teensy -> Pi. Step 2 sends `PING`s with random payloads and checks every `PONG`, which proves Pi -> Teensy -> Pi. The script prints loss, corruption and round-trip latency, then `PASS` or `FAIL` and says which direction failed.

Quick manual check without the script: `minicom -D /dev/serial0 -b 115200` should show `HELLO,...` lines once a second.
