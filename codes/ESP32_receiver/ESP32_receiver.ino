/*
  FRESCO Gateway (ESP32): bridge between the dashboard (USB, 115200 baud) and FRESCO-Core (CC1101 radio)

  USB -> radio: commands ON, OFF, AUTO, SET, RADIO, SCAN, MAP
  Radio -> USB: telemetry, control and sensor lines, and "INFO: ..." messages
*/
#include <ELECHOUSE_CC1101_SRC_DRV.h>

const byte RADIO_MAX_PAYLOAD = 61;   // 64-byte FIFO = length + payload + 2 status bytes
const byte RADIO_TX_TIME = 15;     // ms: a 61-byte packet at 100 kbaud takes about 6 ms
const byte RADIO_RX_TIME = 10;     // ms

// FRESCO-Core answers about 200 ms after a command: do not send another one before,
// or the two packets overlap. Meanwhile the command waits in the queue.
const unsigned long COMMAND_PAUSE = 300;
const unsigned long SERIAL_LINE_TIMEOUT = 200;    // a command is valid even without "\n"
const unsigned long RADIO_RETRY = 5000;      // if the CC1101 module does not answer

bool radioPresent = false;
unsigned long lastAttempt = 0;
unsigned long lastCommand = 0;

void setup() {
  Serial.begin(115200);
  initRadio();
  if (radioPresent) Serial.println(F("INFO: Gateway ready"));
}

void loop() {
  if (!radioPresent && millis() - lastAttempt >= RADIO_RETRY) initRadio();

  checkRadio();    // reception first, not to transmit over a packet already arrived
  checkSerial();
}

// =====================================================================
// RADIO
// =====================================================================

void initRadio() {
  ELECHOUSE_cc1101.setSpiPin(18, 19, 23, 5);
  ELECHOUSE_cc1101.Init();
  radioPresent = ELECHOUSE_cc1101.getCC1101();
  lastAttempt = millis();

  if (!radioPresent) {
    Serial.println(F("INFO: ESP32-Gateway CC1101 connection error"));
    return;
  }
  Serial.println(F("INFO: ESP32-Gateway CC1101 connection OK"));

  // These parameters must match those of FRESCO-Core
  ELECHOUSE_cc1101.setCCMode(1);
  ELECHOUSE_cc1101.setModulation(0);
  ELECHOUSE_cc1101.setMHZ(433.92);
  ELECHOUSE_cc1101.setSyncMode(2);
  ELECHOUSE_cc1101.setCrc(1);
  // The module drops by itself the packets longer than the buffer
  ELECHOUSE_cc1101.setPacketLength(RADIO_MAX_PAYLOAD);
  restartReception();
}

void restartReception() {
  ELECHOUSE_cc1101.setSidle();   // the FIFO can be flushed only in IDLE
  ELECHOUSE_cc1101.SpiStrobe(CC1101_SFRX);
  ELECHOUSE_cc1101.SetRx();
}

void checkRadio() {
  if (!radioPresent || !ELECHOUSE_cc1101.CheckRxFifo(RADIO_RX_TIME)) return;

  char buf[RADIO_MAX_PAYLOAD + 1];
  byte n = 0;

  if (ELECHOUSE_cc1101.CheckCRC()) {
    // The length comes from the radio: check it before writing to the buffer
    n = ELECHOUSE_cc1101.SpiReadReg(CC1101_RXFIFO);
    if (n > RADIO_MAX_PAYLOAD) n = 0;
    if (n > 0) ELECHOUSE_cc1101.SpiReadBurstReg(CC1101_RXFIFO, (byte*)buf, n);
  }
  restartReception();   // listen again before writing to the serial port

  if (n > 0) {
    buf[n] = '\0';
    Serial.println(buf);
  }
}

// =====================================================================
// COMMANDS FROM THE DASHBOARD
// =====================================================================

void sendCommand(char* cmd) {
  // Removes spaces and "\r" at both ends
  while (isspace((unsigned char)*cmd)) cmd++;
  size_t n = strlen(cmd);
  while (n > 0 && isspace((unsigned char)cmd[n - 1])) cmd[--n] = '\0';
  if (n == 0) return;

  if (!radioPresent) {
    Serial.println(F("INFO: Command not sent, CC1101 connection error"));
    return;
  }
  ELECHOUSE_cc1101.SendData((byte*)cmd, n, RADIO_TX_TIME);
  restartReception();
  lastCommand = millis();
}

void checkSerial() {
  static char buf[RADIO_MAX_PAYLOAD + 1];
  static size_t n = 0;
  static bool tooLong = false;
  static unsigned long lastChar = 0;

  // Commands close together wait in the serial buffer
  if (millis() - lastCommand < COMMAND_PAUSE) return;

  bool complete = false;
  while (!complete && Serial.available() > 0) {
    char c = Serial.read();
    lastChar = millis();
    if (c == '\n') complete = true;
    else if (n < sizeof(buf) - 1) buf[n++] = c;
    else tooLong = true;
  }
  if (n > 0 && millis() - lastChar >= SERIAL_LINE_TIMEOUT) complete = true;

  if (complete) {
    buf[n] = '\0';
    if (!tooLong) sendCommand(buf);
    n = 0;
    tooLong = false;
  }
}
