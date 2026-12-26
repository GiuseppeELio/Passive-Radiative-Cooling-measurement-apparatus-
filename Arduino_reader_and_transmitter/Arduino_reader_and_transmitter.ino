/*
  FRESCO-Core: lettura sensori, controllo PID e trasmissione dati (Arduino Uno/Nano)

  Riga di telemetria (ogni 10 s, via radio CC1101 oppure USB), letta dalla webapp:
    PID,T1,T3,P1,T2,T4,P2,LUX,TMLX
  Sensore guasto: -127.00 per le temperature, -1.0 per i lux.

  Comandi (via radio o USB): ON, OFF, RADIO
*/
#include <Wire.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <BH1750.h>
#include <Adafruit_MLX90614.h>
#include <SDL_Arduino_INA3221.h>
#include <LiquidCrystal_I2C.h>
#include <ELECHOUSE_CC1101_SRC_DRV.h>

// --- CONFIGURAZIONE PIN ---
const byte ONE_WIRE_BUS = 3;
const byte PWM_MOSFET_1 = 5;
const byte PWM_MOSFET_2 = 6;

// --- PARAMETRI DI CONTROLLO ---
const float SETPOINT = 40.0;   // gradi C, confrontato con T3 (canale 1) e T4 (canale 2)
const float KP = 20.0;
const float KI = 0.5;
const float KD = 10.0;

// --- TEMPI (ms) ---
const unsigned long INTERVALLO_CAMPIONE = 1000;  // i DS18B20 a 12 bit richiedono 750 ms
const byte CAMPIONI_PER_MEDIA = 10;              // telemetria e LCD ogni 10 campioni
const unsigned long SERIAL_FINE_RIGA = 200;      // comando valido anche senza "\n"

// --- RADIO ---
// L'ESP32 resta sordo per circa 150 ms dopo aver trasmesso un comando: rispondere
// prima significa perdere la risposta. Dopo ogni nostro pacchetto gli serve
// inoltre un po' di tempo per scaricarlo e tornare in ascolto.
const unsigned long RADIO_ATTESA_DOPO_RX = 200;
const unsigned long RADIO_ATTESA_DOPO_TX = 60;
const byte RADIO_DURATA_TX = 15;     // un pacchetto di 61 byte a 100 kbaud dura circa 6 ms
const byte RADIO_DURATA_RX = 10;
const byte RADIO_MAX_PAYLOAD = 61;   // FIFO 64 byte = lunghezza + payload + 2 di stato

// --- SENSORI E LCD ---
OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature sensors(&oneWire);
LiquidCrystal_I2C lcd(0x3F, 20, 4);
BH1750 lightMeter;
Adafruit_MLX90614 mlx;
SDL_Arduino_INA3221 ina3221;

const DeviceAddress INDIRIZZI_DS[4] = {
  { 0x28, 0x28, 0x7F, 0xA3, 0x1C, 0x20, 0x01, 0x44 },  // T1
  { 0x28, 0xE7, 0x32, 0xAF, 0x1C, 0x20, 0x01, 0xE8 },  // T2
  { 0x28, 0x5C, 0x34, 0xA1, 0x1C, 0x20, 0x01, 0x9E },  // T3
  { 0x28, 0x7F, 0x79, 0x9E, 0x1C, 0x20, 0x01, 0xA6 }   // T4
};

// --- MEDIE ---
enum { T1, T2, T3, T4, LUX, MLX, P1, P2, NUM_CANALI };

const float TEMP_ERRORE = -127.0;
const float LUX_ERRORE = -1.0;

float somma[NUM_CANALI];
byte validi[NUM_CANALI];   // campioni validi per canale: quelli errati non entrano in media
float media[NUM_CANALI];
byte campioni = 0;

// --- PID ---
struct CanalePID {
  byte pin;
  float integrale;
  float ultimaTemp;   // NAN = nessuna lettura precedente
};
CanalePID pid1 = { PWM_MOSFET_1, 0, NAN };
CanalePID pid2 = { PWM_MOSFET_2, 0, NAN };

// --- STATO ---
bool pidActive = false;
bool radioMode = true;     // si parte in modalita' radio
bool radioPresente = false;
bool luxPronto = false;
bool schermata2 = false;
unsigned long ultimoCampione = 0;

// Trasmissioni radio in attesa del momento giusto
const __FlashStringHelper* notificaRadio = nullptr;
bool telemetriaInAttesa = false;
unsigned long radioUltimaAttivita = 0;
unsigned long radioAttesa = 0;

void setup() {
  // Per prima cosa i riscaldatori spenti
  pinMode(PWM_MOSFET_1, OUTPUT);
  pinMode(PWM_MOSFET_2, OUTPUT);
  spegniPID();

  Serial.begin(115200);
  Wire.begin();
  // Senza timeout un disturbo sull'I2C bloccherebbe il programma con i MOSFET accesi
  Wire.setWireTimeout(25000, true);

  lcd.init();
  lcd.backlight();
  lcd.print(F("FRESCO-Core Ready"));

  luxPronto = lightMeter.begin();
  mlx.begin();
  ina3221.begin();

  sensors.begin();
  sensors.setWaitForConversion(false);
  sensors.requestTemperatures();   // pronta al primo campione, fra 1 s

  inizializzaRadio();

  delay(1000);
  lcd.clear();
  stampaIntestazioneLCD();
  ultimoCampione = millis();
}

void loop() {
  checkSerial();
  checkRadio();
  gestisciTrasmissioni();

  if (millis() - ultimoCampione >= INTERVALLO_CAMPIONE) {
    ultimoCampione = millis();
    campiona();

    if (++campioni >= CAMPIONI_PER_MEDIA) {
      calcolaMedie();
      aggiornaLCD();
      if (radioMode) telemetriaInAttesa = true;
      else inviaTelemetria();
    }
  }
}

// =====================================================================
// SENSORI
// =====================================================================

void accumula(byte canale, float valore) {
  somma[canale] += valore;
  validi[canale]++;
}

// Restituisce NAN se il sensore e' scollegato o si e' appena riavviato (85.00 esatti)
float leggiDS(byte i) {
  float t = sensors.getTempC(INDIRIZZI_DS[i]);
  if (t <= -55.0 || t > 125.0 || t == 85.0) return NAN;
  accumula(T1 + i, t);
  return t;
}

void leggiPotenza(byte canale, byte canaleINA) {
  accumula(canale, ina3221.getBusVoltage_V(canaleINA) * ina3221.getCurrent_mA(canaleINA) / 1000.0);
}

void campiona() {
  // Legge la conversione avviata al giro precedente, poi avvia la successiva
  leggiDS(0);
  leggiDS(1);
  float t3 = leggiDS(2);
  float t4 = leggiDS(3);
  sensors.requestTemperatures();

  // Il PID agisce subito, sulle temperature appena lette
  if (pidActive) {
    eseguiPID(pid1, t3);
    eseguiPID(pid2, t4);
  }

  if (!luxPronto) luxPronto = lightMeter.begin();
  if (luxPronto) {
    float lux = lightMeter.readLightLevel();
    if (lux >= 0) accumula(LUX, lux);
  }

  float tMlx = mlx.readObjectTempC();
  if (!isnan(tMlx)) accumula(MLX, tMlx);

  leggiPotenza(P1, 1);
  leggiPotenza(P2, 2);
}

void calcolaMedie() {
  for (byte i = 0; i < NUM_CANALI; i++) {
    if (validi[i] > 0) media[i] = somma[i] / validi[i];
    else media[i] = (i == LUX) ? LUX_ERRORE : TEMP_ERRORE;
    somma[i] = 0;
    validi[i] = 0;
  }
  campioni = 0;
}

// =====================================================================
// PID (chiamato ogni secondo, quindi dt = 1)
// =====================================================================

void eseguiPID(CanalePID& c, float temp) {
  // SICUREZZA: senza una temperatura valida il riscaldatore resta spento
  if (isnan(temp)) {
    analogWrite(c.pin, 0);
    c.ultimaTemp = NAN;
    return;
  }

  float errore = SETPOINT - temp;
  // Derivata sulla misura: evita il picco alla prima esecuzione
  float derivata = isnan(c.ultimaTemp) ? 0 : c.ultimaTemp - temp;
  c.ultimaTemp = temp;

  float pd = KP * errore + KD * derivata;
  float nuovoIntegrale = constrain(c.integrale + errore, 0, 255);
  float uscita = pd + KI * nuovoIntegrale;

  // Anti-windup: con l'uscita gia' al massimo l'integrale non cresce oltre
  if (uscita < 255 || errore < 0) c.integrale = nuovoIntegrale;

  analogWrite(c.pin, (int)constrain(uscita, 0, 255));
}

void spegniPID() {
  analogWrite(PWM_MOSFET_1, 0);
  analogWrite(PWM_MOSFET_2, 0);
  pid1.integrale = pid2.integrale = 0;
  pid1.ultimaTemp = pid2.ultimaTemp = NAN;
}

// =====================================================================
// COMANDI
// =====================================================================

// La conferma va sull'uscita attiva e anche al canale da cui e' arrivato il comando
void notifica(const __FlashStringHelper* messaggio, bool daRadio) {
  if (radioMode || daRadio) notificaRadio = messaggio;
  if (!radioMode || !daRadio) Serial.println(messaggio);
}

void elaboraComando(char* cmd, bool daRadio) {
  // Elimina spazi e "\r" all'inizio e alla fine
  while (isspace((unsigned char)*cmd)) cmd++;
  byte n = strlen(cmd);
  while (n > 0 && isspace((unsigned char)cmd[n - 1])) cmd[--n] = '\0';

  if (strcmp_P(cmd, PSTR("ON")) == 0) {
    if (!pidActive) spegniPID();   // riparte da uno stato pulito
    pidActive = true;
    notifica(F("INFO: PID Attivato"), daRadio);
  } else if (strcmp_P(cmd, PSTR("OFF")) == 0) {
    pidActive = false;
    spegniPID();
    notifica(F("INFO: PID Disattivato"), daRadio);
  } else if (strcmp_P(cmd, PSTR("RADIO")) == 0) {
    if (!radioPresente) {
      notifica(F("INFO: CC1101 Connection Error"), daRadio);
      return;
    }
    radioMode = !radioMode;
    if (radioMode) notifica(F("INFO: Modalita' RADIO Attiva"), daRadio);
    else notifica(F("INFO: Modalita' SERIALE Attiva. Output su USB."), daRadio);
  } else {
    return;
  }
  stampaIntestazioneLCD();
}

void checkSerial() {
  static char buf[16];
  static byte n = 0;
  static bool troppoLungo = false;
  static unsigned long ultimoCarattere = 0;

  bool completo = false;
  while (!completo && Serial.available() > 0) {
    char c = Serial.read();
    ultimoCarattere = millis();
    if (c == '\n') completo = true;
    else if (n < sizeof(buf) - 1) buf[n++] = c;
    else troppoLungo = true;
  }
  if (n > 0 && millis() - ultimoCarattere >= SERIAL_FINE_RIGA) completo = true;

  if (completo) {
    buf[n] = '\0';
    if (!troppoLungo) elaboraComando(buf, false);
    n = 0;
    troppoLungo = false;
  }
}

// =====================================================================
// RADIO
// =====================================================================

void inizializzaRadio() {
  ELECHOUSE_cc1101.setSpiPin(13, 12, 11, 10);
  ELECHOUSE_cc1101.Init();
  radioPresente = ELECHOUSE_cc1101.getCC1101();

  if (!radioPresente) {
    radioMode = false;   // senza modulo radio i dati escono comunque su USB
    Serial.println(F("INFO: CC1101 Connection Error"));
    return;
  }
  Serial.println(F("INFO: CC1101 Connection OK"));

  // Questi parametri devono coincidere con quelli dell'ESP32
  ELECHOUSE_cc1101.setCCMode(1);
  ELECHOUSE_cc1101.setModulation(0);
  ELECHOUSE_cc1101.setMHZ(433.92);
  ELECHOUSE_cc1101.setSyncMode(2);
  ELECHOUSE_cc1101.setCrc(1);
  // Il modulo scarta da solo i pacchetti piu' lunghi del buffer
  ELECHOUSE_cc1101.setPacketLength(RADIO_MAX_PAYLOAD);
  riavviaRicezione();
}

void riavviaRicezione() {
  ELECHOUSE_cc1101.setSidle();   // lo svuotamento della FIFO e' valido solo in IDLE
  ELECHOUSE_cc1101.SpiStrobe(CC1101_SFRX);
  ELECHOUSE_cc1101.SetRx();
}

void occupaRadio(unsigned long attesa) {
  radioUltimaAttivita = millis();
  radioAttesa = attesa;
}

void checkRadio() {
  if (!radioPresente || !ELECHOUSE_cc1101.CheckRxFifo(RADIO_DURATA_RX)) return;

  char buf[RADIO_MAX_PAYLOAD + 1];
  byte n = 0;

  if (ELECHOUSE_cc1101.CheckCRC()) {
    // La lunghezza arriva via radio: va verificata prima di scrivere nel buffer
    n = ELECHOUSE_cc1101.SpiReadReg(CC1101_RXFIFO);
    if (n > RADIO_MAX_PAYLOAD) n = 0;
    if (n > 0) ELECHOUSE_cc1101.SpiReadBurstReg(CC1101_RXFIFO, (byte*)buf, n);
  }
  riavviaRicezione();

  if (n > 0) {
    buf[n] = '\0';
    occupaRadio(RADIO_ATTESA_DOPO_RX);
    elaboraComando(buf, true);
  }
}

void trasmettiRadio(char* testo) {
  ELECHOUSE_cc1101.SendData((byte*)testo, strlen(testo), RADIO_DURATA_TX);
  riavviaRicezione();
  occupaRadio(RADIO_ATTESA_DOPO_TX);
}

// Invia quanto e' in coda appena l'ESP32 e' di nuovo in ascolto, senza bloccare il loop
void gestisciTrasmissioni() {
  if (!notificaRadio && !telemetriaInAttesa) return;
  if (millis() - radioUltimaAttivita < radioAttesa) return;

  if (notificaRadio) {
    char buf[RADIO_MAX_PAYLOAD + 1];
    strlcpy_P(buf, (PGM_P)notificaRadio, sizeof(buf));
    notificaRadio = nullptr;
    if (radioPresente) trasmettiRadio(buf);
  } else {
    telemetriaInAttesa = false;
    inviaTelemetria();
  }
}

void inviaTelemetria() {
  static const byte ORDINE[] = { T1, T3, P1, T2, T4, P2, LUX, MLX };

  char buf[RADIO_MAX_PAYLOAD + 1];
  char numero[16];
  strcpy(buf, pidActive ? "1" : "0");
  for (byte i = 0; i < sizeof(ORDINE); i++) {
    byte canale = ORDINE[i];
    dtostrf(media[canale], 1, canale == LUX ? 1 : 2, numero);
    strlcat(buf, ",", sizeof(buf));
    strlcat(buf, numero, sizeof(buf));
  }

  if (radioMode) trasmettiRadio(buf);
  else Serial.println(buf);
}

// =====================================================================
// LCD 20x4
// =====================================================================

// Stampa una riga cancellando eventuali caratteri residui
void stampaRigaLCD(byte riga, const char* testo) {
  lcd.setCursor(0, riga);
  byte n = lcd.print(testo);
  while (n++ < 20) lcd.print(' ');
}

void stampaIntestazioneLCD() {
  char riga[21];
  snprintf_P(riga, sizeof(riga), PSTR("PID:%s TX:%s"),
             pidActive ? "ON" : "OFF", radioMode ? "RAD" : "USB");
  stampaRigaLCD(0, riga);
}

// Temperatura con un decimale, oppure "--.-" se il sensore non risponde
char* testoTemp(byte canale, char* out) {
  if (media[canale] == TEMP_ERRORE) return strcpy_P(out, PSTR("--.-"));
  return dtostrf(media[canale], 4, 1, out);
}

void aggiornaLCD() {
  char riga[21];
  char a[16];
  char b[16];

  stampaIntestazioneLCD();

  if (!schermata2) {
    // SCHERMATA 1 - TEMPERATURE E POTENZE
    snprintf_P(riga, sizeof(riga), PSTR("T1:%sC T2:%sC"), testoTemp(T1, a), testoTemp(T2, b));
    stampaRigaLCD(1, riga);
    snprintf_P(riga, sizeof(riga), PSTR("T3:%sC T4:%sC"), testoTemp(T3, a), testoTemp(T4, b));
    stampaRigaLCD(2, riga);
    dtostrf(media[P1], 5, 1, a);
    dtostrf(media[P2], 5, 1, b);
    snprintf_P(riga, sizeof(riga), PSTR("P1:%sW P2:%sW"), a, b);
    stampaRigaLCD(3, riga);
  } else {
    // SCHERMATA 2 - IRRADIANZA E MLX (i lux superano 32767: serve un long)
    snprintf_P(riga, sizeof(riga), PSTR("IRRAD L: %ld"), (long)media[LUX]);
    stampaRigaLCD(1, riga);
    snprintf_P(riga, sizeof(riga), PSTR("TEMP MLX: %s C"), testoTemp(MLX, a));
    stampaRigaLCD(2, riga);
    stampaRigaLCD(3, "");
  }
  schermata2 = !schermata2;
}
