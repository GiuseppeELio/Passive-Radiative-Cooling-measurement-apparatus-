/*
  FRESCO-Core: lettura sensori, controllo PID e trasmissione dati (Arduino Uno/Nano)

  Riga di telemetria (ogni 10 s, via radio CC1101 oppure USB), letta dalla webapp:
    PID,T1,T3,P1,T2,T4,P2,LUX,TMLX
  Sensore guasto: -127.00 per le temperature, -1.0 per i lux.

  Riga di controllo (subito prima della telemetria e dopo ogni cambio di setpoint):
    CTRL,TAMB,SETPOINT,MODO     MODO: A = automatico, M = manuale
  Valori non disponibili: -127.00.

  Comandi (via radio o USB):
    ON, OFF     PID acceso / spento
    AUTO        setpoint = temperatura ambiente (all'accensione)
    SET 25.5    setpoint manuale in gradi C
    RADIO       cambia l'uscita dei dati fra radio e USB

  Sensore ambiente: un quinto DS18B20 sullo stesso bus, riconosciuto da solo
  all'accensione, oppure un DHT22 (vedi TAMB_CON_DHT22).
*/

// 0 = quinto DS18B20 (pin 3); 1 = DHT22 (richiede la libreria "DHT sensor library" di Adafruit)
#ifndef TAMB_CON_DHT22
#define TAMB_CON_DHT22 0
#endif

#include <Wire.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <BH1750.h>
#include <Adafruit_MLX90614.h>
#include <SDL_Arduino_INA3221.h>
#include <LiquidCrystal_I2C.h>
#include <ELECHOUSE_CC1101_SRC_DRV.h>
#if TAMB_CON_DHT22
#include <DHT.h>
#endif

// --- CONFIGURAZIONE PIN ---
const byte ONE_WIRE_BUS = 3;
const byte PWM_MOSFET_1 = 5;
const byte PWM_MOSFET_2 = 6;
#if TAMB_CON_DHT22
const byte PIN_DHT = 7;        // porta Grove D7
#endif

// --- PARAMETRI DI CONTROLLO ---
// Il setpoint vale per T3 (canale 1) e T4 (canale 2). Fuori da questi limiti non viene usato.
const float SETPOINT_MIN = -20.0;
const float SETPOINT_MAX = 60.0;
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
#if TAMB_CON_DHT22
DHT dht(PIN_DHT, DHT22);
#endif

const DeviceAddress INDIRIZZI_DS[4] = {
  { 0x28, 0x28, 0x7F, 0xA3, 0x1C, 0x20, 0x01, 0x44 },  // T1
  { 0x28, 0xE7, 0x32, 0xAF, 0x1C, 0x20, 0x01, 0xE8 },  // T2
  { 0x28, 0x5C, 0x34, 0xA1, 0x1C, 0x20, 0x01, 0x9E },  // T3
  { 0x28, 0x7F, 0x79, 0x9E, 0x1C, 0x20, 0x01, 0xA6 }   // T4
};

DeviceAddress indirizzoTamb;   // quinto DS18B20, trovato all'accensione
bool tambPresente = false;

// --- MEDIE ---
enum { T1, T2, T3, T4, LUX, MLX, P1, P2, TAMB, NUM_CANALI };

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
bool setpointAuto = true;      // true = segue la temperatura ambiente
float setpoint = NAN;          // NAN = non disponibile: riscaldatori spenti
bool radioMode = true;     // si parte in modalita' radio
bool radioPresente = false;
bool luxPronto = false;
bool schermata2 = false;
unsigned long ultimoCampione = 0;

// Trasmissioni radio in attesa del momento giusto
const __FlashStringHelper* notificaRadio = nullptr;
bool controlloInAttesa = false;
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
  cercaSensoreAmbiente();
  sensors.setWaitForConversion(false);
  sensors.requestTemperatures();   // pronta al primo campione, fra 1 s

  for (byte i = 0; i < NUM_CANALI; i++) media[i] = (i == LUX) ? LUX_ERRORE : TEMP_ERRORE;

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
      if (radioMode) {
        controlloInAttesa = true;
        telemetriaInAttesa = true;
      } else {
        inviaControllo();
        inviaTelemetria();
      }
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
float leggiDS(const uint8_t* indirizzo, byte canale) {
  float t = sensors.getTempC(indirizzo);
  if (t <= -55.0 || t > 125.0 || t == 85.0) return NAN;
  accumula(canale, t);
  return t;
}

// Il sensore ambiente e' l'unico DS18B20 sul bus che non compare in INDIRIZZI_DS.
// Se manca uno dei quattro noti il dubbio resta (sonda sostituita?): meglio nessuno.
void cercaSensoreAmbiente() {
#if TAMB_CON_DHT22
  dht.begin();
  tambPresente = true;
#else
  byte noti = 0;
  byte ignoti = 0;
  DeviceAddress trovato;
  for (byte i = 0; i < sensors.getDeviceCount(); i++) {
    if (!sensors.getAddress(trovato, i)) continue;
    bool noto = false;
    for (byte j = 0; j < 4; j++) {
      if (memcmp(trovato, INDIRIZZI_DS[j], 8) == 0) noto = true;
    }
    if (noto) {
      noti++;
    } else {
      ignoti++;
      memcpy(indirizzoTamb, trovato, 8);
    }
  }
  tambPresente = (noti == 4 && ignoti == 1);
#endif
  if (tambPresente) Serial.println(F("INFO: Sensore ambiente OK"));
  else Serial.println(F("INFO: Sensore ambiente non trovato, usare SET"));
}

float leggiAmbiente() {
  if (!tambPresente) return NAN;
#if TAMB_CON_DHT22
  float t = dht.readTemperature();   // il DHT22 si aggiorna ogni 2 s, la libreria lo sa
  if (!isnan(t)) accumula(TAMB, t);
  return t;
#else
  return leggiDS(indirizzoTamb, TAMB);
#endif
}

void leggiPotenza(byte canale, byte canaleINA) {
  accumula(canale, ina3221.getBusVoltage_V(canaleINA) * ina3221.getCurrent_mA(canaleINA) / 1000.0);
}

void campiona() {
  // Legge la conversione avviata al giro precedente, poi avvia la successiva
  leggiDS(INDIRIZZI_DS[0], T1);
  leggiDS(INDIRIZZI_DS[1], T2);
  float t3 = leggiDS(INDIRIZZI_DS[2], T3);
  float t4 = leggiDS(INDIRIZZI_DS[3], T4);
  float tAmb = leggiAmbiente();
  sensors.requestTemperatures();

  if (setpointAuto) {
    bool valido = !isnan(tAmb) && tAmb >= SETPOINT_MIN && tAmb <= SETPOINT_MAX;
    setpoint = valido ? tAmb : NAN;
  }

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
  // SICUREZZA: senza una temperatura o un setpoint validi il riscaldatore resta spento
  if (isnan(temp) || isnan(setpoint)) {
    analogWrite(c.pin, 0);
    c.ultimaTemp = NAN;
    return;
  }

  float errore = setpoint - temp;
  // Derivata sulla misura: evita il picco alla prima esecuzione
  float derivata = isnan(c.ultimaTemp) ? 0 : c.ultimaTemp - temp;
  c.ultimaTemp = temp;

  float pd = KP * errore + KD * derivata;
  float nuovoIntegrale = constrain(c.integrale + errore, 0, 255 / KI);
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
  } else if (strcmp_P(cmd, PSTR("AUTO")) == 0) {
    setpointAuto = true;
    setpoint = NAN;   // aggiornato al prossimo campione, entro 1 s
    if (tambPresente) notifica(F("INFO: Setpoint automatico (T ambiente)"), daRadio);
    else notifica(F("INFO: Sensore ambiente non trovato, usare SET"), daRadio);
  } else if (strncmp_P(cmd, PSTR("SET "), 4) == 0) {
    char* fine;
    float valore = strtod(cmd + 4, &fine);
    if (fine == cmd + 4 || *fine != '\0' || !(valore >= SETPOINT_MIN && valore <= SETPOINT_MAX)) {
      notifica(F("INFO: Setpoint non valido (da -20 a 60)"), daRadio);
      return;
    }
    setpointAuto = false;
    setpoint = valore;
    notifica(F("INFO: Setpoint manuale"), daRadio);
    if (radioMode) controlloInAttesa = true;
    else inviaControllo();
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
  if (!notificaRadio && !controlloInAttesa && !telemetriaInAttesa) return;
  if (millis() - radioUltimaAttivita < radioAttesa) return;

  if (notificaRadio) {
    char buf[RADIO_MAX_PAYLOAD + 1];
    strlcpy_P(buf, (PGM_P)notificaRadio, sizeof(buf));
    notificaRadio = nullptr;
    if (radioPresente) trasmettiRadio(buf);
  } else if (controlloInAttesa) {
    controlloInAttesa = false;
    inviaControllo();
  } else {
    telemetriaInAttesa = false;
    inviaTelemetria();
  }
}

void inviaControllo() {
  char buf[32];
  char numero[16];
  strcpy_P(buf, PSTR("CTRL,"));
  dtostrf(media[TAMB], 1, 2, numero);
  strlcat(buf, numero, sizeof(buf));
  strlcat(buf, ",", sizeof(buf));
  dtostrf(isnan(setpoint) ? TEMP_ERRORE : setpoint, 1, 2, numero);
  strlcat(buf, numero, sizeof(buf));
  strlcat(buf, setpointAuto ? ",A" : ",M", sizeof(buf));

  if (radioMode) trasmettiRadio(buf);
  else Serial.println(buf);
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
  // In fondo il setpoint: A = automatico, M = manuale
  char riga[21];
  char sp[8];
  if (isnan(setpoint)) strcpy_P(sp, PSTR("--.-"));
  else dtostrf(setpoint, 1, 1, sp);
  snprintf_P(riga, sizeof(riga), PSTR("PID:%-3s TX:%s %c%s"),
             pidActive ? "ON" : "OFF", radioMode ? "RAD" : "USB", setpointAuto ? 'A' : 'M', sp);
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
    snprintf_P(riga, sizeof(riga), PSTR("TEMP ARIA: %s C"), testoTemp(TAMB, a));
    stampaRigaLCD(3, riga);
  }
  schermata2 = !schermata2;
}
