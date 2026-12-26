/*
  FRESCO Gateway (ESP32): ponte fra la webapp (USB, 115200 baud) e FRESCO-Core (radio CC1101)

  USB -> radio: comandi ON, OFF, AUTO, SET, RADIO
  Radio -> USB: righe di telemetria e messaggi "INFO: ..."
*/
#include <ELECHOUSE_CC1101_SRC_DRV.h>

const byte RADIO_MAX_PAYLOAD = 61;   // FIFO 64 byte = lunghezza + payload + 2 di stato
const byte RADIO_DURATA_TX = 15;     // ms: un pacchetto di 61 byte a 100 kbaud dura circa 6 ms
const byte RADIO_DURATA_RX = 10;     // ms

// FRESCO-Core risponde circa 200 ms dopo un comando: non inviarne un altro prima,
// altrimenti i due pacchetti si sovrappongono. Nel frattempo il comando resta in coda.
const unsigned long PAUSA_FRA_COMANDI = 300;
const unsigned long SERIAL_FINE_RIGA = 200;    // comando valido anche senza "\n"
const unsigned long RIPROVA_RADIO = 5000;      // se il modulo CC1101 non risponde

bool radioPresente = false;
unsigned long ultimoTentativo = 0;
unsigned long ultimoInvio = 0;

void setup() {
  Serial.begin(115200);
  inizializzaRadio();
  if (radioPresente) Serial.println(F("INFO: Gateway pronto in modalita' Transricezione."));
}

void loop() {
  if (!radioPresente && millis() - ultimoTentativo >= RIPROVA_RADIO) inizializzaRadio();

  checkRadio();    // prima la ricezione, per non trasmettere sopra un pacchetto gia' arrivato
  checkSerial();
}

// =====================================================================
// RADIO
// =====================================================================

void inizializzaRadio() {
  ELECHOUSE_cc1101.setSpiPin(18, 19, 23, 5);
  ELECHOUSE_cc1101.Init();
  radioPresente = ELECHOUSE_cc1101.getCC1101();
  ultimoTentativo = millis();

  if (!radioPresente) {
    Serial.println(F("INFO: ESP32-Gateway CC1101 Connection Error"));
    return;
  }
  Serial.println(F("INFO: ESP32-Gateway CC1101 Connection OK"));

  // Questi parametri devono coincidere con quelli di FRESCO-Core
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
  riavviaRicezione();   // di nuovo in ascolto prima di scrivere sulla seriale

  if (n > 0) {
    buf[n] = '\0';
    Serial.println(buf);
  }
}

// =====================================================================
// COMANDI DALLA WEBAPP
// =====================================================================

void inviaComando(char* cmd) {
  // Elimina spazi e "\r" all'inizio e alla fine
  while (isspace((unsigned char)*cmd)) cmd++;
  size_t n = strlen(cmd);
  while (n > 0 && isspace((unsigned char)cmd[n - 1])) cmd[--n] = '\0';
  if (n == 0) return;

  if (!radioPresente) {
    Serial.println(F("INFO: Comando non inviato, CC1101 Connection Error"));
    return;
  }
  ELECHOUSE_cc1101.SendData((byte*)cmd, n, RADIO_DURATA_TX);
  riavviaRicezione();
  ultimoInvio = millis();
}

void checkSerial() {
  static char buf[RADIO_MAX_PAYLOAD + 1];
  static size_t n = 0;
  static bool troppoLungo = false;
  static unsigned long ultimoCarattere = 0;

  // I comandi ravvicinati attendono nel buffer della seriale
  if (millis() - ultimoInvio < PAUSA_FRA_COMANDI) return;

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
    if (!troppoLungo) inviaComando(buf);
    n = 0;
    troppoLungo = false;
  }
}
