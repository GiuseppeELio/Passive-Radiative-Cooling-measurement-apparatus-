# FRESCO 2.0 - Passive Radiative Cooling measurement apparatus

Arduino-based station that reads temperatures, heater power, illuminance and IR (sky) temperature,
drives two heaters with a PID loop and sends the data by radio to a computer, where a web dashboard
plots and logs them.

```
FRESCO-Core (Arduino) <--- 433.92 MHz radio (CC1101) ---> Gateway (ESP32) <--- USB ---> index.html
```

## Repository layout

| Path | Content |
| --- | --- |
| `index.html` | Web dashboard: live values, charts, PID control, CSV export |
| `codes/Arduino_reader_and_transmitter/` | FRESCO-Core firmware: sensors, PID, LCD, radio/USB telemetry |
| `codes/ESP32_receiver/` | Gateway firmware: bridge between USB and radio |
| `codes/arduino_sensor_reader/` | Basic USB-only version of the reader (no radio) |

## Hardware

- Arduino Uno/Nano and an ESP32 board
- 2 x CC1101 433 MHz radio modules
- 4 x DS18B20 temperature sensors (OneWire, pin 3)
- BH1750 light sensor, MLX90614 IR thermometer, INA3221 3-channel power monitor (I2C)
- 20x4 I2C LCD (address 0x3F)
- 2 x MOSFET modules for the heaters (PWM pins 5 and 6)
- 12 V power supply

| CC1101 SPI | SCK | MISO | MOSI | CS |
| --- | --- | --- | --- | --- |
| FRESCO-Core (Arduino) | 13 | 12 | 11 | 10 |
| Gateway (ESP32) | 18 | 19 | 23 | 5 |

## Arduino libraries

OneWire, DallasTemperature, BH1750, Adafruit MLX90614, SDL_Arduino_INA3221, LiquidCrystal_I2C,
SmartRC-CC1101-Driver-Lib (`ELECHOUSE_CC1101_SRC_DRV.h`).

## Getting started

1. In the FRESCO-Core sketch, replace the four DS18B20 addresses with those of your sensors.
2. Upload `Arduino_reader_and_transmitter` to the Arduino and `ESP32_receiver` to the ESP32.
3. Connect the ESP32 to the computer by USB.
4. Open `index.html` in Chrome or Edge, press **Connect Gateway** and pick the serial port.

## Protocol (115200 baud)

One telemetry line every 10 s:

```
PID,T1,T3,P1,T2,T4,P2,LUX,TMLX
```

A faulty sensor is reported as `-127.00` (temperatures and power) or `-1.0` (lux). The dashboard shows
it as `--` and leaves the CSV cell empty.

Commands: `ON`, `OFF` (PID), `RADIO` (toggle radio/USB output).

The PID setpoint is 40 °C on T3 (channel 1) and T4 (channel 2); change `SETPOINT` in the firmware.
A heater is switched off whenever its temperature reading is not valid.
