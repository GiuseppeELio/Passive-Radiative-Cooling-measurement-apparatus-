# FRESCO 2.0 - Passive Radiative Cooling measurement apparatus

Arduino-based station that compares two passive radiative cooling materials. For each one, a free sample shows
how far it cools (T1, T2) and a heated twin, held at the setpoint by a PID loop, gives the net cooling power
(T3, T4). Data go by radio to a computer, where a web dashboard plots and logs them.

```
FRESCO-Core (Arduino) <--- 433.92 MHz radio (CC1101) ---> Gateway (ESP32) <--- USB ---> index.html
```

## Repository layout

| Path | Content |
| --- | --- |
| `index.html` | Web dashboard: live values, charts, PID control, CSV export |
| `docs/ASSEMBLY.md` | Step-by-step assembly guide with photos (draft) |
| `codes/Arduino_reader_and_transmitter/` | FRESCO-Core firmware: sensors, PID, LCD, radio/USB telemetry |
| `codes/ESP32_receiver/` | Gateway firmware: bridge between USB and radio |
| `codes/arduino_sensor_reader/` | Basic USB-only version of the reader (no radio) |

## Hardware

- Arduino Uno/Nano and an ESP32 board
- 2 x CC1101 433 MHz radio modules
- 4 x DS18B20 temperature sensors (OneWire, pin 3)
- 1 x ambient temperature sensor: a fifth DS18B20 on the same bus, or a DHT22 (pin 7)
- BH1750 light sensor, MLX90614 IR thermometer, INA3221 3-channel power monitor (I2C)
- 20x4 I2C LCD (address 0x3F)
- 2 x MOSFET modules (PWM pins 5 and 6) and 2 x 100 Ohm, 10 W heating resistors
- 12 V 1 A power supply

| CC1101 SPI | SCK | MISO | MOSI | CS |
| --- | --- | --- | --- | --- |
| FRESCO-Core (Arduino) | 13 | 12 | 11 | 10 |
| Gateway (ESP32) | 18 | 19 | 23 | 5 |

## Arduino libraries

OneWire, DallasTemperature, BH1750, Adafruit MLX90614, SDL_Arduino_INA3221, LiquidCrystal_I2C,
SmartRC-CC1101-Driver-Lib (`ELECHOUSE_CC1101_SRC_DRV.h`). With a DHT22, also Adafruit's DHT sensor library.

## Getting started

To build the hardware, follow the [assembly guide](docs/ASSEMBLY.md). With the unit already built:

1. In the FRESCO-Core sketch, replace the four DS18B20 addresses with those of your sensors.
2. Upload `Arduino_reader_and_transmitter` to the Arduino and `ESP32_receiver` to the ESP32.
3. Connect the ESP32 to the computer by USB.
4. Open `index.html` in Chrome or Edge, press **Connect Gateway** and pick the serial port.

## Protocol (115200 baud)

One telemetry line every 10 s:

```
PID,T1,T3,P1,T2,T4,P2,LUX,TMLX
```

Just before it, and after each manual setpoint, a control line (`A` = auto, `M` = manual):

```
CTRL,TAMB,SETPOINT,MODE
```

A faulty sensor is reported as `-127.00` (temperatures and power) or `-1.0` (lux). The dashboard shows
it as `--` and leaves the CSV cell empty.

Commands: `ON`, `OFF` (PID), `AUTO` (setpoint = ambient temperature), `SET 25.5` (manual setpoint, -20 to 60 °C),
`RADIO` (toggle radio/USB output).

At power-up the setpoint is in auto mode and the PID is off. A heater is switched off whenever its temperature
or the setpoint is not valid.

## Cooling power

`PCool = heater power / sample area`, in W/m2. The dashboard shows it only while the PID is on and the heated
sample is within 0.5 °C of the setpoint, because only then does the heater power equal the heat lost by the sample.
