// Garden Sentry - Teensy 4.0 <-> Pi Zero 2 W UART link test.
//
// Wiring (Turret_Driver schematic B01 / PI_Board V1):
//   Teensy pin 14 (TX3) -> R11 100R -> J2.8 -> PI_Board J1.8 (PI_RX) -> Pi GPIO15 / RXD0
//   Teensy pin 15 (RX3) <- J2.4 <- PI_Board J1.4 (PI_TX) <- R2 100R <- Pi GPIO14 / TXD0
//
// Protocol: ASCII lines terminated by '\n'. Each frame is "BODY*CS", where CS is the
// XOR of every byte in BODY, written as two hex digits.
//   Pi -> Teensy : PING,<seq>,<payload>*CS
//   Teensy -> Pi : PONG,<seq>,<payload>*CS      (payload echoed back)
//                  NAK,<seq or ?>,<reason>*CS   (bad checksum / malformed frame)
//                  HELLO,<uptime_ms>,<rx_ok>,<rx_bad>*CS   (once a second, always)
//
// HELLO proves the Teensy -> Pi direction on its own. PONG proves both directions.
// Everything sent and received is also mirrored to USB Serial for debugging, and
// anything typed into the USB serial monitor is forwarded raw to the Pi.
//
// LEDs: Status (pin 11) toggles on every good frame; Fault (pin 20) lights for
// 500 ms after a bad frame or RX overflow; MotorReady (pin 12) is lit while a
// good frame has arrived within the last 3 s ("link up").

#include <Arduino.h>

#define PI_SERIAL       Serial3   // pins 14 (TX3) / 15 (RX3)
#define PI_BAUD         115200

#define PIN_LED_STATUS  11
#define PIN_LED_FAULT   20
#define PIN_LED_LINK    12        // MotorReady LED, used here as "link up"

static const uint32_t HELLO_PERIOD_MS = 1000;
static const uint32_t LINK_TIMEOUT_MS = 3000;
static const uint32_t FAULT_HOLD_MS   = 500;
static const size_t   MAX_LINE        = 200;

static char     rxLine[MAX_LINE + 1];
static size_t   rxLen       = 0;
static bool     rxOverflow  = false;

static uint32_t rxOk        = 0;
static uint32_t rxBad       = 0;
static uint32_t lastGoodMs  = 0;
static uint32_t faultOnMs   = 0;
static bool     faultActive = false;
static bool     statusState = false;
static uint32_t lastHelloMs = 0;

static uint8_t xorChecksum(const char *s, size_t n) {
  uint8_t cs = 0;
  for (size_t i = 0; i < n; i++) cs ^= (uint8_t)s[i];
  return cs;
}

// Send BODY with checksum appended. Mirrors to USB.
static void sendFrame(const char *body) {
  char frame[MAX_LINE + 8];
  uint8_t cs = xorChecksum(body, strlen(body));
  snprintf(frame, sizeof(frame), "%s*%02X\n", body, cs);
  PI_SERIAL.print(frame);
  Serial.print("TX> ");
  Serial.print(frame);
}

static void flagFault() {
  rxBad++;
  faultActive = true;
  faultOnMs = millis();
  digitalWrite(PIN_LED_FAULT, HIGH);
}

static void sendNak(const char *seq, const char *reason) {
  char body[MAX_LINE];
  snprintf(body, sizeof(body), "NAK,%s,%s", seq, reason);
  sendFrame(body);
}

static void handleLine(char *line, size_t len) {
  Serial.print("RX< ");
  Serial.println(line);

  // Split off "*CS".
  char *star = strrchr(line, '*');
  if (!star || (size_t)(line + len - star) != 3) {
    flagFault();
    sendNak("?", "nocs");
    return;
  }
  *star = '\0';
  size_t bodyLen = star - line;
  uint8_t expected = (uint8_t)strtoul(star + 1, nullptr, 16);
  if (xorChecksum(line, bodyLen) != expected) {
    flagFault();
    sendNak("?", "badcs");
    return;
  }

  // BODY = CMD,SEQ,PAYLOAD (payload may be empty, and may contain commas).
  char *cmd = line;
  char *comma1 = strchr(cmd, ',');
  if (!comma1) { flagFault(); sendNak("?", "format"); return; }
  *comma1 = '\0';
  char *seq = comma1 + 1;
  char *payload = strchr(seq, ',');
  if (payload) *payload++ = '\0'; else payload = (char *)"";

  if (strcmp(cmd, "PING") == 0) {
    rxOk++;
    lastGoodMs = millis();
    statusState = !statusState;
    digitalWrite(PIN_LED_STATUS, statusState);

    char body[MAX_LINE];
    snprintf(body, sizeof(body), "PONG,%s,%s", seq, payload);
    sendFrame(body);
  } else {
    flagFault();
    sendNak(seq, "unknowncmd");
  }
}

static void pollPi() {
  while (PI_SERIAL.available()) {
    char c = (char)PI_SERIAL.read();
    if (c == '\r') continue;
    if (c == '\n') {
      if (rxOverflow) {
        Serial.println("RX< (line too long, dropped)");
        flagFault();
        sendNak("?", "overflow");
      } else if (rxLen > 0) {
        rxLine[rxLen] = '\0';
        handleLine(rxLine, rxLen);
      }
      rxLen = 0;
      rxOverflow = false;
    } else if (rxLen < MAX_LINE) {
      rxLine[rxLen++] = c;
    } else {
      rxOverflow = true;
    }
  }
}

// Anything typed into the USB serial monitor goes straight to the Pi.
static void pollUsb() {
  while (Serial.available()) PI_SERIAL.write((char)Serial.read());
}

void setup() {
  pinMode(PIN_LED_STATUS, OUTPUT);
  pinMode(PIN_LED_FAULT, OUTPUT);
  pinMode(PIN_LED_LINK, OUTPUT);

  // Lamp test so you can confirm the LEDs work before trusting them.
  digitalWrite(PIN_LED_STATUS, HIGH);
  digitalWrite(PIN_LED_FAULT, HIGH);
  digitalWrite(PIN_LED_LINK, HIGH);
  delay(500);
  digitalWrite(PIN_LED_STATUS, LOW);
  digitalWrite(PIN_LED_FAULT, LOW);
  digitalWrite(PIN_LED_LINK, LOW);

  Serial.begin(115200);
  PI_SERIAL.begin(PI_BAUD);

  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 2000) {}  // wait briefly for USB monitor
  Serial.printf("Pi UART test: Serial3 (TX=14, RX=15) @ %d baud\n", PI_BAUD);
}

void loop() {
  pollPi();
  pollUsb();

  uint32_t now = millis();

  if (now - lastHelloMs >= HELLO_PERIOD_MS) {
    lastHelloMs = now;
    char body[64];
    snprintf(body, sizeof(body), "HELLO,%lu,%lu,%lu",
             (unsigned long)now, (unsigned long)rxOk, (unsigned long)rxBad);
    sendFrame(body);
  }

  if (faultActive && now - faultOnMs >= FAULT_HOLD_MS) {
    faultActive = false;
    digitalWrite(PIN_LED_FAULT, LOW);
  }

  bool linkUp = rxOk > 0 && (now - lastGoodMs) < LINK_TIMEOUT_MS;
  digitalWrite(PIN_LED_LINK, linkUp);
}
