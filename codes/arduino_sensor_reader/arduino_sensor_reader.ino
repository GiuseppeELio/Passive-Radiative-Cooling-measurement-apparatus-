#include <Wire.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <BH1750.h>
#include <Adafruit_MLX90614.h>
#include <SDL_Arduino_INA3221.h> 
#include <LiquidCrystal_I2C.h>

// --- CONFIGURAZIONE PIN ---
#define ONE_WIRE_BUS 3
#define PWM_MOSFET_1 5
#define PWM_MOSFET_2 6

// --- SETUP SENSORI E LCD ---
OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature sensors(&oneWire);
LiquidCrystal_I2C lcd(0x3F, 20, 4);

DeviceAddress T1_Address = { 0x28, 0x28, 0x7F, 0xA3, 0x1C, 0x20, 0x01, 0x44 }; //Verde
DeviceAddress T2_Address = { 0x28, 0xE7, 0x32, 0xAF, 0x1C, 0x20, 0x01, 0xE8 }; //Blu
DeviceAddress T3_Address = { 0x28, 0x5C, 0x34, 0xA1, 0x1C, 0x20, 0x01, 0x9E }; //Giallo
DeviceAddress T4_Address = { 0x28, 0x7F, 0x79, 0x9E, 0x1C, 0x20, 0x01, 0xA6 }; //Arancione

BH1750 lightMeter;
Adafruit_MLX90614 mlx = Adafruit_MLX90614();
SDL_Arduino_INA3221 ina3221;

// --- GESTIONE TIME MANAGER (ASINCRONO) ---
unsigned long lastFastTask = 0;
unsigned long lastSlowTask = 0;
const unsigned long intervalFast = 1000;   // 1 Secondo (Acquisizione e PID)
const unsigned long intervalSlow = 10000;  // 10 Secondi (Media, LCD e Output PC)

// --- VARIABILI DI STATO E PID ---
bool pidActive = false;
float T1_raw, T2_raw, T3_raw, T4_raw;

// Accumulatori per la media software (Oversampling anti-rumore)
float sum_T1 = 0, sum_T2 = 0, sum_T3 = 0, sum_T4 = 0;
float sum_lux = 0, sum_mlx = 0, sum_p1 = 0, sum_p2 = 0;
int sampleCount = 0;

// Variabili mediate finali
float T1_avg, T2_avg, T3_avg, T4_avg;
float lux_avg, mlx_avg, p1_avg, p2_avg;

// Parametri PID
float kp = 20.0, ki = 0.5, kd = 10.0;
float integral1 = 0, integral2 = 0;
float lastError1 = 0, lastError2 = 0;

void setup() {
  Serial.begin(115200);
  Wire.begin();

  pinMode(PWM_MOSFET_1, OUTPUT);
  pinMode(PWM_MOSFET_2, OUTPUT);
  analogWrite(PWM_MOSFET_1, 0);
  analogWrite(PWM_MOSFET_2, 0);

  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print(F("FRESCO-Core Ready"));

  sensors.begin();
  lightMeter.begin();
  mlx.begin();
  ina3221.begin();

  // Imposta i DS18B20 in modalità asincrona (non bloccante)
  sensors.setWaitForConversion(false); 
  
  delay(1000);
  lcd.clear();
}

void loop() {
  // Il ciclo loop gira alla massima velocità, controllando i flag temporali
  checkSerial();

  unsigned long currentMillis = millis();

  // --- TASK RAPIDO (Ogni 1 Secondo) ---
  if (currentMillis - lastFastTask >= intervalFast) {
    lastFastTask = currentMillis;
    
    // 1. Leggi i sensori (Valori istantanei)
    sensors.requestTemperatures(); // Lancia la conversione (leggeremo i dati al prossimo ciclo)
    T1_raw = sensors.getTempC(T1_Address);
    T2_raw = sensors.getTempC(T2_Address);
    T3_raw = sensors.getTempC(T3_Address);
    T4_raw = sensors.getTempC(T4_Address);
    
    float lux_raw = lightMeter.readLightLevel();
    //float mlx_raw = mlx.readAmbientTempC();
    float mlx_raw = mlx.readObjectTempC();
    float p1_raw = ina3221.getBusVoltage_V(1) * (ina3221.getCurrent_mA(1) / 1000.0);
    float p2_raw = ina3221.getBusVoltage_V(2) * (ina3221.getCurrent_mA(2) / 1000.0);

    // 2. Accumula i dati per la media dei 10 secondi
    sum_T1 += T1_raw; sum_T2 += T2_raw; sum_T3 += T3_raw; sum_T4 += T4_raw;
    sum_lux += lux_raw; sum_mlx += mlx_raw;
    sum_p1 += p1_raw; sum_p2 += p2_raw;
    sampleCount++;

    // 3. Esegui il PID sul valore istantaneo corrente per massima reattività
    if (pidActive) {
      eseguiPID();
    } else {
      analogWrite(PWM_MOSFET_1, 0);
      analogWrite(PWM_MOSFET_2, 0);
      integral1 = 0; integral2 = 0;
      lastError1 = 0; lastError2 = 0;
    }
  }

  // --- TASK LENTO (Ogni 10 Secondi) ---
  if (currentMillis - lastSlowTask >= intervalSlow) {
    lastSlowTask = currentMillis;

    if (sampleCount > 0) {
      // Calcola la media matematica
      T1_avg = sum_T1 / sampleCount; T2_avg = sum_T2 / sampleCount;
      T3_avg = sum_T3 / sampleCount; T4_avg = sum_T4 / sampleCount;
      lux_avg = sum_lux / sampleCount; mlx_avg = sum_mlx / sampleCount;
      p1_avg = sum_p1 / sampleCount; p2_avg = sum_p2 / sampleCount;

      // Reset accumulatori per il prossimo blocco da 10 secondi
      sum_T1 = 0; sum_T2 = 0; sum_T3 = 0; sum_T4 = 0;
      sum_lux = 0; sum_mlx = 0; sum_p1 = 0; sum_p2 = 0;
      sampleCount = 0;
    }

    // Aggiorna l'interfaccia locale e invia al PC i dati puliti
    aggiornaLCD();
    inviaDatiPC();
  }
}

void checkSerial() {
  if (Serial.available() > 0) {
    String comando = Serial.readStringUntil('\n');
    comando.trim();

    if (comando == "ON") {
      pidActive = true;
    } 
    else if (comando == "OFF") {
      pidActive = false;
      analogWrite(5, 0); // Spegne tutto per sicurezza
      analogWrite(6, 0);
    } 
    // --- AGGIUNGI QUESTO COMANDO DI TEST ---
  }
}

void eseguiPID() {
  // Definiamo il Setpoint forzato a 40 gradi
  float setpoint_test = 40.0;

  // Canale 1: Inseguiamo i 40°C usando il sensore reale T3_raw
  float error1 = setpoint_test - T3_raw; 
  integral1 = constrain(integral1 + (error1 * 1.0), 0, 255);
  float derivative1 = error1 - lastError1;
  
  int outputPWM1 = constrain((kp * error1) + (ki * integral1) + (kd * derivative1), 0, 255);
  analogWrite(PWM_MOSFET_1, outputPWM1);
  lastError1 = error1;

  // Canale 2: Inseguiamo i 40°C usando il sensore reale T4_raw
  float error2 = setpoint_test - T4_raw;
  integral2 = constrain(integral2 + (error2 * 1.0), 0, 255);
  float derivative2 = error2 - lastError2;
  
  int outputPWM2 = constrain((kp * error2) + (ki * integral2) + (kd * derivative2), 0, 255);
  analogWrite(PWM_MOSFET_2, outputPWM2);
  lastError2 = error2;
}

void aggiornaLCD() {
  // Mostra i dati mediati sul display
  lcd.setCursor(0, 0);
  lcd.print(F("PID:")); lcd.print(pidActive ? F("ON ") : F("OFF"));
  lcd.setCursor(9, 0);
  lcd.print(F("Lux:")); lcd.print((int)lux_avg); lcd.print(F("   "));

  lcd.setCursor(0, 1);
  lcd.print(F("C1:")); lcd.print(T1_avg, 1); lcd.print(F("->")); lcd.print(T3_avg, 1);
  lcd.print(F(" P1:")); lcd.print(p1_avg, 1); lcd.print(F("W "));

  lcd.setCursor(0, 2);
  lcd.print(F("C2:")); lcd.print(T2_avg, 1); lcd.print(F("->")); lcd.print(T4_avg, 1);
  lcd.print(F(" P2:")); lcd.print(p2_avg, 1); lcd.print(F("W "));

  lcd.setCursor(0, 3);
  lcd.print(F("T_MLX: ")); lcd.print(mlx_avg, 1); lcd.print(F(" C    "));
}

void inviaDatiPC() {
  // Invio stringa CSV dei dati mediati ogni 10s
  Serial.print(pidActive ? 1 : 0); Serial.print(',');
  Serial.print(T1_avg, 2); Serial.print(',');
  Serial.print(T3_avg, 2); Serial.print(',');
  Serial.print(p1_avg, 2); Serial.print(',');
  Serial.print(T2_avg, 2); Serial.print(',');
  Serial.print(T4_avg, 2); Serial.print(',');
  Serial.print(p2_avg, 2); Serial.print(',');
  Serial.print(lux_avg, 1); Serial.print(',');
  Serial.println(mlx_avg, 2);
}