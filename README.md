# FRESCO 2.0 - Passive Radiative Cooling measurement apparatus

![Exploded view of FRESCO 2.0](docs/images/exploded-view.gif)

https://github.com/user-attachments/assets/743539ba-2ded-48ba-962b-ba3c7a328734

Arduino-based station that compares two passive radiative cooling materials. For each one, a free sample shows
how far it cools (T1, T2) and a heated twin, held at the setpoint by a PID loop, gives the net cooling power
(T3, T4). Data go by radio to a computer, where a web dashboard plots and logs them.

```
FRESCO-Core (Arduino) <--- 433.92 MHz radio (CC1101) ---> Gateway (ESP32) <--- USB ---> index.html
```

## Why FRESCO 2.0

FRESCO 2.0 brings passive radiative cooling measurements outside the research laboratory. It is modular and uses
ready-made boards that plug together, so schools, makers, small companies and research groups can build the same
instrument and get comparable results. It needs no custom circuit board and no advanced electronics knowledge.

It follows the [FRESCO-board](https://github.com/GiuseppeELio/FRESCO-Board), the open-hardware research platform
described in [Werlé et al., Cell Reports Physical Science (2025)](https://doi.org/10.1016/j.xcrp.2025.102688). The
measuring principle is the same; the construction is simpler:

| | FRESCO-board | FRESCO 2.0 |
| --- | --- | --- |
| Made for | Research laboratories | Everyone |
| Electronics | Arduino MEGA with two custom circuit boards | Arduino Uno with ready-made modules |
| Samples | Up to 4 free + 4 heated | 2 free + 2 heated |
| Temperature sensors | Analog NTC, to be characterized | Digital DS18B20, set up from the dashboard |
| Data link | Wi-Fi, web app, InfluxDB and Grafana | 433 MHz radio and a page in the browser |
| Data storage | SD card and database | CSV export; the page must stay open |
| Enclosure | 3D printed | Standard plastic box |
| Cost of the parts | About 220 EUR | About 150 EUR |

Choose the FRESCO-board if you need more samples or unattended logging for many days.

## Repository layout

| Path | Content |
| --- | --- |
| `index.html` | Web dashboard: live values, charts, PID control, CSV export |
| `index_weather.html` | Test version of the dashboard with a weather station as ambient reference |
| `docs/ASSEMBLY.md` | Step-by-step assembly guide with photos (draft) |
| `docs/BOM.xlsx` | Bill of materials with prices and links |
| `codes/Arduino_reader_and_transmitter/` | FRESCO-Core firmware: sensors, PID, LCD, radio/USB telemetry |
| `codes/ESP32_receiver/` | Gateway firmware: bridge between USB and radio |
| `codes/arduino_sensor_reader/` | Basic USB-only reader for bench tests (no radio, fixed 40 °C setpoint) |

## Hardware

- Arduino Uno/Nano and an ESP32 board
- 2 x CC1101 433 MHz radio modules
- 4 x DS18B20 temperature sensors (OneWire, pin 3)
- 1 x ambient temperature sensor, recognized by the firmware: DHT22 (pin 7), SHT31 (I2C) or a fifth DS18B20
- BH1750 light sensor, MLX90614 IR thermometer, INA3221 3-channel power monitor (I2C)
- 20x4 I2C LCD (any address)
- 2 x MOSFET modules (PWM pins 5 and 6) and 2 x 100 Ohm, 10 W heating resistors
- 12 V 1 A power supply

| CC1101 SPI | SCK | MISO | MOSI | CS |
| --- | --- | --- | --- | --- |
| FRESCO-Core (Arduino) | 13 | 12 | 11 | 10 |
| Gateway (ESP32) | 18 | 19 | 23 | 5 |

The firmware looks for the display, the sensors, the power monitor and the radio at power-up and **adapts to what it
finds**: you can start with a few parts and add the others later. To measure the cooling power you need at least T3,
one heater channel, the power monitor and a setpoint.

## Arduino libraries

OneWire, DallasTemperature, BH1750, Adafruit MLX90614, SDL_Arduino_INA3221, LiquidCrystal_I2C,
SmartRC-CC1101-Driver-Lib (`ELECHOUSE_CC1101_SRC_DRV.h`). DHT sensor library by Adafruit (needed also without a DHT22).

## Getting started

To build the hardware, follow the [assembly guide](docs/ASSEMBLY.md). With the unit already built:

1. Upload `Arduino_reader_and_transmitter` to the Arduino and `ESP32_receiver` to the ESP32.
2. Connect the ESP32 to the computer by USB.
3. Open `index.html` in Chrome or Edge, press **Connect Gateway** and pick the serial port.
4. Press **Sensor setup**, warm each temperature sensor with your fingers and choose its role (T1, T2, T3, T4 or
   ambient). The unit remembers the roles.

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

During the sensor setup, one line per DS18B20 found (role `T1`, `T2`, `T3`, `T4`, `TA` for ambient, or `-`):

```
SENS,NUMBER,TOTAL,ADDRESS,ROLE,TEMPERATURE
```

Commands: `ON`, `OFF` (PID), `AUTO` (setpoint = ambient temperature), `SET 25.5` (manual setpoint, -20 to 60 °C),
`RADIO` (toggle radio/USB output), `SCAN` and `SCAN OFF` (sensor setup, PID off), `MAP T1 <address>` or `MAP T1 NONE`
(sensor role, only during the setup). The unit confirms
each command; the dashboard sends it again, up to four times, if the confirmation does not arrive.

At power-up the setpoint is in auto mode and the PID is off. A heater is switched off whenever its temperature
or the setpoint is not valid.

## Cooling power

`PCool = heater power / sample area`, in W/m2. The dashboard shows it only at steady state, because only then does
the heater power equal the heat lost by the sample: over the last minute the heated sample must stay within 0.5 °C of
the setpoint (0.2 °C on average) and the heater power must be stable. The area is width x height: 36 cm2 for a 6 x 6 cm
sample.

## Ambient reference and weather stations (test)

The cooling power depends strongly on the ambient temperature used as setpoint. In
[Lio et al., ACS Appl. Opt. Mater. (2024)](https://doi.org/10.1021/acsaom.4c00099), low-cost radiation shields
read up to 5 °C too high in the sun, while a professional shield agreed with a nearby weather station.

`index_weather.html` adds an independent reference. Enter a place to get the nearest airport stations (METAR, from
the Iowa Environmental Mesonet) and the Open-Meteo model value. The page shows the difference from the local
sensor, logs everything in the CSV and can use either source as setpoint.

- Station values are rounded to 1 °C and usually updated every 30 to 60 minutes. The setpoint moves by at most
  0.2 °C per minute.
- Open-Meteo is a weather model, not a measurement. It is free for non-commercial use.
- When the data are too old, the unit goes back to the local sensor.
- Keep the page open: if it closes, the unit holds the last setpoint.
- A station far away, or at a different altitude, is not a valid reference for your site.

## Contributing

Ideas and improvements are welcome. The most useful one now is a **radio connection that needs no soldering** and is
safe for the 5 V signals of the Arduino Uno, for example a ready-made 433 MHz module with a Grove connector.

## License

Copyright (C) 2026 Giuseppe Emanuele Lio

The whole project (firmware, dashboards, wiring diagrams and documentation) is released under the
[GNU General Public License v3.0](LICENSE). You are free to use, study, modify and share it. If you distribute a
modified version, you must release it under the same license and make its source files available.
