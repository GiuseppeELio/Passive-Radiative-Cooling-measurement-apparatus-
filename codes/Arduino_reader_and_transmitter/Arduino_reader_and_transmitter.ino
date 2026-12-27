/*
  FRESCO-Core: sensor reading, PID control and data transmission (Arduino Uno/Nano)

  Telemetry line (every 10 s, over the CC1101 radio or USB), read by the dashboard:
    PID,T1,T3,P1,T2,T4,P2,LUX,TMLX
  Faulty sensor: -127.00 for temperatures, -1.0 for lux.

  Control line (just before the telemetry and after every setpoint change):
    CTRL,TAMB,SETPOINT,MODE     MODE: A = automatic, M = manual
  Values not available: -127.00.

  Sensor line (only during the sensor setup, one per DS18B20 found, every 3 s):
    SENS,NUMBER,TOTAL,ADDRESS,ROLE,TEMPERATURE     ROLE: T1, T2, T3, T4, TA (ambient) or -

  Commands (over radio or USB):
    ON, OFF                PID on / off
    AUTO                   setpoint = ambient temperature (default)
    SET 25.5               manual setpoint in degrees C
    RADIO                  switch the data output between radio and USB
    SCAN, SCAN OFF         start / stop the sensor setup (the heaters are switched off)
    MAP T1 28FF641E8216034C    give a role to a sensor; MAP T1 NONE removes it

  The sensor roles are assigned from the dashboard and stored in the EEPROM:
  there is no need to write the sensor addresses in this sketch.

  The firmware adapts to the parts that it finds at power-up and works without the others:
    LCD 20x4         any address of its I2C board (0x27, 0x3F...)
    BH1750           0x23 or 0x5C
    MLX90614         0x5A
    INA3221          0x40 to 0x43
    CC1101 radio     without it, the data go out on USB
    Ambient sensor   SHT31 (I2C), else DHT22 (pin 7), else DS18B20 with the role TA (pin 3)
  Values of missing parts are sent as faulty sensors.
*/

#include <Wire.h>
#include <EEPROM.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <BH1750.h>
#include <Adafruit_MLX90614.h>
#include <SDL_Arduino_INA3221.h>
#include <LiquidCrystal_I2C.h>
#include <ELECHOUSE_CC1101_SRC_DRV.h>
#include <DHT.h>   // "DHT sensor library" by Adafruit

// --- PINS ---
const byte ONE_WIRE_BUS = 3;
const byte PWM_MOSFET_1 = 5;
const byte PWM_MOSFET_2 = 6;
const byte DHT_PIN = 7;        // Grove port D7

// --- CONTROL PARAMETERS ---
// The setpoint applies to T3 (channel 1) and T4 (channel 2). Outside these limits it is not used.
const float SETPOINT_MIN = -20.0;
const float SETPOINT_MAX = 60.0;
const float KP = 20.0;
const float KI = 0.5;
const float KD = 10.0;

// --- TIMING (ms) ---
const unsigned long SAMPLE_INTERVAL = 1000;      // a 12-bit DS18B20 conversion takes 750 ms
const byte SAMPLES_PER_AVERAGE = 10;             // telemetry and LCD every 10 samples
const unsigned long SERIAL_LINE_TIMEOUT = 200;   // a command is valid even without "\n"
const unsigned long SCAN_LIST_INTERVAL = 3000;
const unsigned long SCAN_TIMEOUT = 600000;       // the sensor setup closes by itself after 10 minutes

// --- RADIO ---
// The ESP32 cannot listen for about 150 ms after sending a command: an earlier answer
// would be lost. After each of our packets it also needs a short time to read it and
// start listening again.
const unsigned long RADIO_WAIT_AFTER_RX = 200;
const unsigned long RADIO_WAIT_AFTER_TX = 60;
const byte RADIO_TX_TIME = 15;       // a 61-byte packet at 100 kbaud takes about 6 ms
const byte RADIO_RX_TIME = 10;
const byte RADIO_MAX_PAYLOAD = 61;   // 64-byte FIFO = length + payload + 2 status bytes

// --- SENSORS AND LCD ---
OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature sensors(&oneWire);
LiquidCrystal_I2C lcd(0x27, 20, 4);   // the address is corrected at power-up
BH1750 lightMeter;
Adafruit_MLX90614 mlx;
SDL_Arduino_INA3221 ina3221;
DHT dht(DHT_PIN, DHT22);

// --- AMBIENT SENSOR ---
// Once an SHT31 or a DHT22 is found it stays in use until the next restart: if it fails,
// the automatic setpoint stops instead of moving silently to another sensor.
enum { AMBIENT_DS18B20, AMBIENT_SHT31, AMBIENT_DHT22 };
const byte AMBIENT_SEARCH_SAMPLES = 6;   // a DHT22 needs about 2 s after power-up
byte ambientType = AMBIENT_DS18B20;
byte ambientSearch = AMBIENT_SEARCH_SAMPLES;
byte sht31Address = 0;

// --- CHANNELS ---
// The first five are DS18B20 roles, in the same order as ROLE_NAMES and roleAddress
enum { T1, T2, T3, T4, TAMB, LUX, MLX, P1, P2, NUM_CHANNELS };
const byte NUM_ROLES = 5;
const char ROLE_NAMES[NUM_ROLES][3] = { "T1", "T2", "T3", "T4", "TA" };

// Used only until the roles are assigned from the dashboard (sensors of the first prototype).
// A sensor that is not on the bus reads as missing, and its heater stays off.
const DeviceAddress DEFAULT_ADDRESSES[4] = {
  { 0x28, 0x28, 0x7F, 0xA3, 0x1C, 0x20, 0x01, 0x44 },  // T1
  { 0x28, 0xE7, 0x32, 0xAF, 0x1C, 0x20, 0x01, 0xE8 },  // T2
  { 0x28, 0x5C, 0x34, 0xA1, 0x1C, 0x20, 0x01, 0x9E },  // T3
  { 0x28, 0x7F, 0x79, 0x9E, 0x1C, 0x20, 0x01, 0xA6 }   // T4
};
DeviceAddress roleAddress[NUM_ROLES];   // all zeros = no sensor assigned

// EEPROM: marker, the five addresses, checksum
const int EEPROM_START = 0;
const byte EEPROM_MARKER = 0xF2;

const float TEMP_ERROR = -127.0;
const float LUX_ERROR = -1.0;

float sum[NUM_CHANNELS];
byte valid[NUM_CHANNELS];     // valid samples per channel: wrong ones are left out of the average
float average[NUM_CHANNELS];
byte sampleCount = 0;

// --- PID ---
struct PidChannel {
  byte pin;
  float integral;
  float lastTemp;   // NAN = no previous reading
};
PidChannel pid1 = { PWM_MOSFET_1, 0, NAN };
PidChannel pid2 = { PWM_MOSFET_2, 0, NAN };

// --- STATE ---
bool pidActive = false;
bool autoSetpoint = true;     // true = follows the ambient temperature
float setpoint = NAN;         // NAN = not available: heaters off
bool radioMode = true;        // starts in radio mode
bool radioPresent = false;
bool luxReady = false;
byte luxAddress = 0;          // 0 = BH1750 not found
bool mlxPresent = false;
bool powerPresent = false;
bool lcdPresent = false;
bool secondScreen = false;
unsigned long lastSample = 0;

// Sensor setup
const byte MAX_FOUND = 8;
DeviceAddress foundAddress[MAX_FOUND];
byte foundCount = 0;
bool scanMode = false;
bool scanListPending = false;
byte scanLine = 0;
unsigned long scanStart = 0;
unsigned long lastScanList = 0;

// Transmissions waiting for the right moment
const __FlashStringHelper* radioNotice = nullptr;
bool controlPending = false;
bool telemetryPending = false;
unsigned long lastRadioActivity = 0;
unsigned long radioWait = 0;

void setup() {
  // First of all, heaters off
  pinMode(PWM_MOSFET_1, OUTPUT);
  pinMode(PWM_MOSFET_2, OUTPUT);
  heatersOff();

  Serial.begin(115200);
  Wire.begin();
  // Without a timeout, noise on the I2C bus could freeze the program with the MOSFETs on
  Wire.setWireTimeout(25000, true);

  findModules();
  if (lcdPresent) {
    lcd.init();
    lcd.backlight();
    lcd.print(F("FRESCO-Core Ready"));
  }

  loadRoles();
  sensors.begin();
  dht.begin();
  sensors.setWaitForConversion(false);
  sensors.requestTemperatures();   // ready at the first sample, in 1 s

  for (byte i = 0; i < NUM_CHANNELS; i++) average[i] = (i == LUX) ? LUX_ERROR : TEMP_ERROR;

  initRadio();

  delay(1000);
  if (lcdPresent) lcd.clear();
  printHeaderLCD();
  lastSample = millis();
}

void loop() {
  checkSerial();
  checkRadio();
  updateScan();
  handleTransmissions();

  if (millis() - lastSample >= SAMPLE_INTERVAL) {
    lastSample = millis();
    takeSample();

    if (++sampleCount >= SAMPLES_PER_AVERAGE) {
      computeAverages();
      updateLCD();
      controlPending = true;
      telemetryPending = true;
    }
  }
}

// =====================================================================
// MODULES
// =====================================================================

bool i2cPresent(byte address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

// Returns the first address that answers, or 0
byte findI2C(byte first, byte last) {
  for (byte address = first; address <= last; address++) {
    if (i2cPresent(address)) return address;
  }
  return 0;
}

void reportModule(const __FlashStringHelper* name, bool present) {
  Serial.print(F("INFO: "));
  Serial.print(name);
  if (present) Serial.println(F(" OK"));
  else Serial.println(F(" not found"));
}

void findModules() {
  // LCD: the I2C boards use 0x20-0x27 or 0x38-0x3F. 0x23 is left out: it is the BH1750
  byte address = findI2C(0x24, 0x27);
  if (address == 0) address = findI2C(0x38, 0x3F);
  if (address == 0) address = findI2C(0x20, 0x22);
  lcdPresent = address != 0;
  if (lcdPresent) lcd = LiquidCrystal_I2C(address, 20, 4);
  reportModule(F("LCD"), lcdPresent);

  if (i2cPresent(0x23)) luxAddress = 0x23;
  else if (i2cPresent(0x5C)) luxAddress = 0x5C;
  startLightMeter();
  reportModule(F("BH1750 light sensor"), luxAddress != 0);

  mlxPresent = i2cPresent(0x5A);
  if (mlxPresent) mlx.begin();
  reportModule(F("MLX90614 IR thermometer"), mlxPresent);

  address = findI2C(0x40, 0x43);
  powerPresent = address != 0;
  if (powerPresent) {
    ina3221 = SDL_Arduino_INA3221(address);
    ina3221.begin();
  }
  reportModule(F("INA3221 power monitor"), powerPresent);
}

void startLightMeter() {
  if (luxAddress != 0) luxReady = lightMeter.begin(BH1750::CONTINUOUS_HIGH_RES_MODE, luxAddress);
}

// =====================================================================
// SENSORS
// =====================================================================

void accumulate(byte channel, float value) {
  sum[channel] += value;
  valid[channel]++;
}

// Returns NAN if the sensor is missing or has just restarted (exactly 85.00)
float readDS(const uint8_t* address) {
  float t = sensors.getTempC(address);
  if (t <= -55.0 || t > 125.0 || t == 85.0) return NAN;
  return t;
}

float readRole(byte role) {
  if (roleAddress[role][0] == 0) return NAN;
  float t = readDS(roleAddress[role]);
  if (!isnan(t)) accumulate(role, t);
  return t;
}

// --- Ambient sensor ---

void startSHT31() {
  Wire.beginTransmission(sht31Address);
  Wire.write(0x24);   // single measurement, high repeatability: ready in 15 ms
  Wire.write((byte)0x00);
  Wire.endTransmission();
}

// Reads the measurement started at the previous sample. NAN if missing or damaged
float readSHT31() {
  byte data[3];
  byte n = Wire.requestFrom(sht31Address, (byte)3);
  for (byte i = 0; i < n && i < 3; i++) data[i] = Wire.read();
  startSHT31();
  if (n < 3) return NAN;

  byte crc = 0xFF;
  for (byte i = 0; i < 2; i++) {
    crc ^= data[i];
    for (byte b = 0; b < 8; b++) crc = (crc & 0x80) ? (crc << 1) ^ 0x31 : crc << 1;
  }
  if (crc != data[2]) return NAN;
  return -45.0 + 175.0 * (((unsigned int)data[0] << 8) | data[1]) / 65535.0;
}

bool findSHT31() {
  sht31Address = findI2C(0x44, 0x45);
  if (sht31Address == 0) return false;
  startSHT31();
  return true;
}

// Called at the first samples after power-up
void searchAmbientSensor() {
  ambientSearch--;
  if (findSHT31()) {
    ambientType = AMBIENT_SHT31;
    notify(F("INFO: Ambient sensor: SHT31"), false);
  } else if (!isnan(dht.readTemperature())) {
    ambientType = AMBIENT_DHT22;
    notify(F("INFO: Ambient sensor: DHT22"), false);
  } else if (ambientSearch == 0) {
    if (ambientPresent()) notify(F("INFO: Ambient sensor: DS18B20"), false);
    else notify(F("INFO: Ambient sensor not found, use a manual setpoint"), false);
  }
  if (ambientType != AMBIENT_DS18B20) ambientSearch = 0;
}

bool ambientPresent() {
  if (ambientType != AMBIENT_DS18B20) return true;
  return roleAddress[TAMB][0] != 0 && sensors.isConnected(roleAddress[TAMB]);
}

float readAmbient() {
  if (ambientSearch > 0) {
    searchAmbientSensor();
    if (ambientType == AMBIENT_SHT31) return NAN;   // first measurement at the next sample
  }
  if (ambientType == AMBIENT_DS18B20) return readRole(TAMB);

  // The DHT22 updates every 2 s, the library takes care of it
  float t = (ambientType == AMBIENT_SHT31) ? readSHT31() : dht.readTemperature();
  if (!isnan(t)) accumulate(TAMB, t);
  return t;
}

void readPower(byte channel, byte inaChannel) {
  accumulate(channel, ina3221.getBusVoltage_V(inaChannel) * ina3221.getCurrent_mA(inaChannel) / 1000.0);
}

void takeSample() {
  // Reads the conversion started one second ago, then starts the next one
  readRole(T1);
  readRole(T2);
  float t3 = readRole(T3);
  float t4 = readRole(T4);
  float tAmb = readAmbient();
  sensors.requestTemperatures();

  if (autoSetpoint) {
    bool usable = !isnan(tAmb) && tAmb >= SETPOINT_MIN && tAmb <= SETPOINT_MAX;
    setpoint = usable ? tAmb : NAN;
  }

  // The PID acts at once, on the temperatures just read
  if (pidActive) {
    runPID(pid1, t3);
    runPID(pid2, t4);
  }

  if (!luxReady) startLightMeter();
  if (luxReady) {
    float lux = lightMeter.readLightLevel();
    if (lux >= 0) accumulate(LUX, lux);
  }

  if (mlxPresent) {
    float tMlx = mlx.readObjectTempC();
    if (!isnan(tMlx)) accumulate(MLX, tMlx);
  }

  if (powerPresent) {
    readPower(P1, 1);
    readPower(P2, 2);
  }
}

void clearSamples() {
  for (byte i = 0; i < NUM_CHANNELS; i++) {
    sum[i] = 0;
    valid[i] = 0;
  }
  sampleCount = 0;
}

void computeAverages() {
  for (byte i = 0; i < NUM_CHANNELS; i++) {
    if (valid[i] > 0) average[i] = sum[i] / valid[i];
    else average[i] = (i == LUX) ? LUX_ERROR : TEMP_ERROR;
  }
  clearSamples();
}

// =====================================================================
// SENSOR ROLES
// =====================================================================

void loadRoles() {
  byte* data = (byte*)roleAddress;
  for (byte i = 0; i < sizeof(roleAddress); i++) data[i] = EEPROM.read(EEPROM_START + 1 + i);
  bool ok = EEPROM.read(EEPROM_START) == EEPROM_MARKER &&
            EEPROM.read(EEPROM_START + 1 + sizeof(roleAddress)) == OneWire::crc8(data, sizeof(roleAddress));
  if (!ok) {
    memset(roleAddress, 0, sizeof(roleAddress));
    memcpy(roleAddress, DEFAULT_ADDRESSES, sizeof(DEFAULT_ADDRESSES));
  }
}

void saveRoles() {
  byte* data = (byte*)roleAddress;
  EEPROM.update(EEPROM_START, EEPROM_MARKER);
  for (byte i = 0; i < sizeof(roleAddress); i++) EEPROM.update(EEPROM_START + 1 + i, data[i]);
  EEPROM.update(EEPROM_START + 1 + sizeof(roleAddress), OneWire::crc8(data, sizeof(roleAddress)));
}

void startScan() {
  pidActive = false;   // the sensors are about to be warmed by hand and moved
  heatersOff();
  sensors.begin();     // searches the bus again
  foundCount = 0;
  byte total = sensors.getDeviceCount();
  for (byte i = 0; i < total && foundCount < MAX_FOUND; i++) {
    if (sensors.getAddress(foundAddress[foundCount], i) && foundAddress[foundCount][0] == 0x28) foundCount++;
  }
  scanMode = true;
  scanStart = millis();
  startScanList();
}

void startScanList() {
  scanLine = 0;
  scanListPending = true;
  lastScanList = millis();
}

void updateScan() {
  if (!scanMode) return;
  if (millis() - scanStart >= SCAN_TIMEOUT) {
    scanMode = false;
    scanListPending = false;
  } else if (!scanListPending && millis() - lastScanList >= SCAN_LIST_INTERVAL) {
    startScanList();
  }
}

void sendScanLine() {
  char buf[48];
  if (foundCount == 0) {
    strcpy_P(buf, PSTR("SENS,0,0,,-,-127.00"));
  } else {
    const uint8_t* a = foundAddress[scanLine];
    const char* role = "-";
    for (byte r = 0; r < NUM_ROLES; r++) {
      if (memcmp(a, roleAddress[r], 8) == 0) role = ROLE_NAMES[r];
    }
    float t = readDS(a);
    char number[12];
    dtostrf(isnan(t) ? TEMP_ERROR : t, 1, 2, number);
    snprintf_P(buf, sizeof(buf), PSTR("SENS,%u,%u,%02X%02X%02X%02X%02X%02X%02X%02X,%s,%s"),
               scanLine + 1, foundCount, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], role, number);
  }
  if (++scanLine >= foundCount) scanListPending = false;
  sendLine(buf);
}

// "28FF641E8216034C" -> 8 bytes. False if the address is not that of a DS18B20
bool parseAddress(const char* text, uint8_t* address) {
  if (strlen(text) != 16) return false;
  for (byte i = 0; i < 16; i++) {
    char c = text[i];
    byte v;
    if (c >= '0' && c <= '9') v = c - '0';
    else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
    else return false;
    if (i % 2 == 0) address[i / 2] = v << 4;
    else address[i / 2] |= v;
  }
  return address[0] == 0x28 && OneWire::crc8(address, 7) == address[7];
}

// text: "T1 28FF641E8216034C" or "T1 NONE"
bool assignRole(const char* text) {
  byte role = NUM_ROLES;
  for (byte r = 0; r < NUM_ROLES; r++) {
    if (strncmp(text, ROLE_NAMES[r], 2) == 0) role = r;
  }
  if (role == NUM_ROLES || text[2] != ' ') return false;

  DeviceAddress address;
  if (strcmp_P(text + 3, PSTR("NONE")) == 0) memset(address, 0, 8);
  else if (!parseAddress(text + 3, address)) return false;

  // One sensor, one role
  for (byte r = 0; r < NUM_ROLES; r++) {
    if (memcmp(roleAddress[r], address, 8) == 0) memset(roleAddress[r], 0, 8);
  }
  memcpy(roleAddress[role], address, 8);
  saveRoles();
  clearSamples();   // no average may mix two sensors
  return true;
}

// =====================================================================
// PID (called every second, so dt = 1)
// =====================================================================

void runPID(PidChannel& c, float temp) {
  // SAFETY: without a valid temperature or setpoint the heater stays off
  if (isnan(temp) || isnan(setpoint)) {
    analogWrite(c.pin, 0);
    c.lastTemp = NAN;
    return;
  }

  float error = setpoint - temp;
  // Derivative on the measurement: no spike at the first run
  float derivative = isnan(c.lastTemp) ? 0 : c.lastTemp - temp;
  c.lastTemp = temp;

  float pd = KP * error + KD * derivative;
  float newIntegral = constrain(c.integral + error, 0, 255 / KI);
  float output = pd + KI * newIntegral;

  // Anti-windup: with the output at its maximum the integral does not grow further
  if (output < 255 || error < 0) c.integral = newIntegral;

  analogWrite(c.pin, (int)constrain(output, 0, 255));
}

void heatersOff() {
  analogWrite(PWM_MOSFET_1, 0);
  analogWrite(PWM_MOSFET_2, 0);
  pid1.integral = pid2.integral = 0;
  pid1.lastTemp = pid2.lastTemp = NAN;
}

// =====================================================================
// COMMANDS
// =====================================================================

// The confirmation goes to the active output and also to where the command came from
void notify(const __FlashStringHelper* message, bool fromRadio) {
  if (radioMode || fromRadio) radioNotice = message;
  if (!radioMode || !fromRadio) Serial.println(message);
}

void processCommand(char* cmd, bool fromRadio) {
  // Removes spaces and "\r" at both ends
  while (isspace((unsigned char)*cmd)) cmd++;
  byte n = strlen(cmd);
  while (n > 0 && isspace((unsigned char)cmd[n - 1])) cmd[--n] = '\0';

  if (strcmp_P(cmd, PSTR("ON")) == 0) {
    if (!pidActive) heatersOff();   // starts from a clean state
    scanMode = false;
    scanListPending = false;
    pidActive = true;
    notify(F("INFO: PID on"), fromRadio);
  } else if (strcmp_P(cmd, PSTR("OFF")) == 0) {
    pidActive = false;
    heatersOff();
    notify(F("INFO: PID off"), fromRadio);
  } else if (strcmp_P(cmd, PSTR("AUTO")) == 0) {
    autoSetpoint = true;
    setpoint = NAN;   // updated at the next sample, within 1 s
    if (ambientPresent()) notify(F("INFO: Automatic setpoint (ambient temperature)"), fromRadio);
    else notify(F("INFO: Ambient sensor not found, use a manual setpoint"), fromRadio);
  } else if (strncmp_P(cmd, PSTR("SET "), 4) == 0) {
    char* end;
    float value = strtod(cmd + 4, &end);
    if (end == cmd + 4 || *end != '\0' || !(value >= SETPOINT_MIN && value <= SETPOINT_MAX)) {
      notify(F("INFO: Setpoint not valid (-20 to 60)"), fromRadio);
      return;
    }
    autoSetpoint = false;
    setpoint = value;
    notify(F("INFO: Manual setpoint"), fromRadio);
    controlPending = true;
  } else if (strcmp_P(cmd, PSTR("SCAN")) == 0) {
    startScan();
    notify(F("INFO: Sensor setup started, PID off"), fromRadio);
  } else if (strcmp_P(cmd, PSTR("SCAN OFF")) == 0) {
    scanMode = false;
    scanListPending = false;
    notify(F("INFO: Sensor setup closed"), fromRadio);
  } else if (strncmp_P(cmd, PSTR("MAP "), 4) == 0) {
    if (!scanMode) {
      notify(F("INFO: Open the sensor setup first"), fromRadio);
      return;
    }
    if (assignRole(cmd + 4)) notify(F("INFO: Sensor role saved"), fromRadio);
    else notify(F("INFO: Sensor role not valid"), fromRadio);
    scanStart = millis();
    startScanList();
  } else if (strcmp_P(cmd, PSTR("RADIO")) == 0) {
    if (!radioPresent) {
      notify(F("INFO: CC1101 connection error"), fromRadio);
      return;
    }
    radioMode = !radioMode;
    if (radioMode) notify(F("INFO: Output: RADIO"), fromRadio);
    else notify(F("INFO: Output: USB"), fromRadio);
  } else {
    return;
  }
  printHeaderLCD();
}

void checkSerial() {
  static char buf[32];
  static byte n = 0;
  static bool tooLong = false;
  static unsigned long lastChar = 0;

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
    if (!tooLong) processCommand(buf, false);
    n = 0;
    tooLong = false;
  }
}

// =====================================================================
// RADIO
// =====================================================================

void initRadio() {
  ELECHOUSE_cc1101.setSpiPin(13, 12, 11, 10);
  ELECHOUSE_cc1101.Init();
  radioPresent = ELECHOUSE_cc1101.getCC1101();

  if (!radioPresent) {
    radioMode = false;   // without the radio module the data still go out on USB
    Serial.println(F("INFO: CC1101 connection error"));
    return;
  }
  Serial.println(F("INFO: CC1101 connection OK"));

  // These parameters must match those of the ESP32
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

void keepRadioBusy(unsigned long wait) {
  lastRadioActivity = millis();
  radioWait = wait;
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
  restartReception();

  if (n > 0) {
    buf[n] = '\0';
    keepRadioBusy(RADIO_WAIT_AFTER_RX);
    processCommand(buf, true);
  }
}

void transmitRadio(char* text) {
  ELECHOUSE_cc1101.SendData((byte*)text, strlen(text), RADIO_TX_TIME);
  restartReception();
  keepRadioBusy(RADIO_WAIT_AFTER_TX);
}

void sendLine(char* text) {
  if (radioMode) transmitRadio(text);
  else Serial.println(text);
}

// Sends one waiting message as soon as the ESP32 is listening again, without blocking the loop
void handleTransmissions() {
  if (millis() - lastRadioActivity < radioWait) return;

  if (radioNotice) {
    char buf[RADIO_MAX_PAYLOAD + 1];
    strlcpy_P(buf, (PGM_P)radioNotice, sizeof(buf));
    radioNotice = nullptr;
    if (radioPresent) transmitRadio(buf);
  } else if (controlPending) {
    controlPending = false;
    sendControl();
  } else if (telemetryPending) {
    telemetryPending = false;
    sendTelemetry();
  } else if (scanListPending) {
    sendScanLine();
  }
}

void sendControl() {
  char buf[32];
  char number[16];
  strcpy_P(buf, PSTR("CTRL,"));
  dtostrf(average[TAMB], 1, 2, number);
  strlcat(buf, number, sizeof(buf));
  strlcat(buf, ",", sizeof(buf));
  dtostrf(isnan(setpoint) ? TEMP_ERROR : setpoint, 1, 2, number);
  strlcat(buf, number, sizeof(buf));
  strlcat(buf, autoSetpoint ? ",A" : ",M", sizeof(buf));
  sendLine(buf);
}

void sendTelemetry() {
  static const byte ORDER[] = { T1, T3, P1, T2, T4, P2, LUX, MLX };

  char buf[RADIO_MAX_PAYLOAD + 1];
  char number[16];
  strcpy(buf, pidActive ? "1" : "0");
  for (byte i = 0; i < sizeof(ORDER); i++) {
    byte channel = ORDER[i];
    dtostrf(average[channel], 1, channel == LUX ? 1 : 2, number);
    strlcat(buf, ",", sizeof(buf));
    strlcat(buf, number, sizeof(buf));
  }
  sendLine(buf);
}

// =====================================================================
// LCD 20x4
// =====================================================================

// Prints a line and clears any characters left over
void printLineLCD(byte line, const char* text) {
  if (!lcdPresent) return;
  lcd.setCursor(0, line);
  byte n = lcd.print(text);
  while (n++ < 20) lcd.print(' ');
}

void printHeaderLCD() {
  // At the end the setpoint: A = automatic, M = manual
  char line[21];
  char sp[8];
  if (isnan(setpoint)) strcpy_P(sp, PSTR("--.-"));
  else dtostrf(setpoint, 1, setpoint <= -9.95 ? 0 : 1, sp);   // no room for "-10.5"
  snprintf_P(line, sizeof(line), PSTR("PID:%-3s TX:%s %c%s"),
             pidActive ? "ON" : "OFF", radioMode ? "RAD" : "USB", autoSetpoint ? 'A' : 'M', sp);
  printLineLCD(0, line);
}

// Temperature or power with one decimal, or "--.-" if the sensor does not answer
char* valueText(byte channel, char* out) {
  if (average[channel] == TEMP_ERROR) return strcpy_P(out, PSTR("--.-"));
  return dtostrf(average[channel], 4, 1, out);
}

void updateLCD() {
  if (!lcdPresent) return;
  char line[21];
  char a[16];
  char b[16];

  printHeaderLCD();

  if (!secondScreen) {
    // SCREEN 1 - TEMPERATURES AND HEATER POWER
    snprintf_P(line, sizeof(line), PSTR("T1:%sC T2:%sC"), valueText(T1, a), valueText(T2, b));
    printLineLCD(1, line);
    snprintf_P(line, sizeof(line), PSTR("T3:%sC T4:%sC"), valueText(T3, a), valueText(T4, b));
    printLineLCD(2, line);
    snprintf_P(line, sizeof(line), PSTR("P1: %sW P2: %sW"), valueText(P1, a), valueText(P2, b));
    printLineLCD(3, line);
  } else {
    // SCREEN 2 - LIGHT, SKY AND AMBIENT (lux can exceed 32767: a long is needed)
    if (average[LUX] == LUX_ERROR) strcpy_P(line, PSTR("LIGHT: -- lx"));
    else snprintf_P(line, sizeof(line), PSTR("LIGHT: %ld lx"), (long)average[LUX]);
    printLineLCD(1, line);
    snprintf_P(line, sizeof(line), PSTR("SKY (IR): %s C"), valueText(MLX, a));
    printLineLCD(2, line);
    snprintf_P(line, sizeof(line), PSTR("AMBIENT:  %s C"), valueText(TAMB, a));
    printLineLCD(3, line);
  }
  secondScreen = !secondScreen;
}
