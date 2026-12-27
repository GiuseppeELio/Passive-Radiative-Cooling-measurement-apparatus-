# FRESCO 2.0 - Assembly guide

> **Draft.** Lines marked **TODO** still need a value, a check or a better photo.

This guide builds the FRESCO-Core unit step by step: the box with the Arduino, the sensors, the two heater
channels, the LCD and the 433 MHz radio. The last part covers the ESP32 gateway that connects to the computer.

![Finished unit, closed and running](images/08-closed-and-running.jpg)

## What it measures

FRESCO compares two passive radiative cooling (PRC) materials at the same time, one per channel. Each channel
uses **two identical samples**:

| Channel | Free sample | Heated twin |
| --- | --- | --- |
| 1 | **T1**: cools down on its own | **T3**: held at the setpoint by heater 1 |
| 2 | **T2**: cools down on its own | **T4**: held at the setpoint by heater 2 |

- The **free sample** shows how far the material cools on its own.
- The **heated twin** gives the cooling power. When its temperature is steady, the heater supplies exactly
  the heat that the sample loses, so the measured power (P1 or P2) equals the net cooling power at that
  temperature. Divide it by the sample area to get W/m2.

The setpoint of the heated twins can be set in two ways:

- **Auto (default):** it follows the ambient temperature, so the reading is the net cooling power at ambient
  temperature. It needs the ambient sensor.
- **Manual:** you type a value between -20 and 60 °C in the dashboard. Above ambient, the reading also
  includes the heat lost to the air.

## Before you start

- **Disconnect the 12 V supply and the USB cable** before you touch any wiring.
- **The heaters get hot.** The firmware regulates them, but a sensor that has come loose from its
  sample reads the wrong temperature, and the heater can then stay on. Never leave a first test unattended.
- **The CC1101 radio is a 3.3 V part.** Never power it from 5 V.
- **Screw the antenna on before you power the radio.** Transmitting without one can damage the module.
- **Cutting the box removes its IP55 rating.** Seal every opening before you use the unit outdoors.

## Parts

Prices are for the quantity shown, without shipping (December 2026). The same list, ready to edit,
is in [BOM.xlsx](BOM.xlsx).

### FRESCO-Core

| Qty | Part | Price (EUR) | Link | Notes |
| --- | --- | --- | --- | --- |
| 1 | Arduino Uno | 28.00 | [Amazon.it](https://www.amazon.it/dp/B008GRTSV6) |  |
| 1 | Grove Base Shield | 17.00 | [Amazon.it](https://www.amazon.it/dp/B01EK9449O) | Plugs onto the Arduino |
| 1 | Prototyping / SD logger shield | 7.00 | [Amazon.it](https://www.amazon.it/dp/B07F6XTXZ6) | Carries the radio. The photos show a SparkFun microSD Shield. Leave the SD slot empty: the firmware does not use it |
| 2 | CC1101 radio module with antenna, 433 MHz | 13.00 | [Amazon.it](https://www.amazon.it/dp/B0FPQ9Q5FM) | One is for the gateway. Make sure that the antenna is not for 2.4 GHz: they look alike |
| 1 | 20x4 LCD with I2C backpack | 13.00 | [Amazon.it](https://www.amazon.it/dp/B0B76VGXYH) | The firmware finds the I2C address by itself |
| 1 | Pack of 10 Grove cables | 11.00 | [Amazon.it](https://www.amazon.it/dp/B0D4PFPSMY) | Six are used |
| 1 | Pack of 5 DS18B20 temperature sensors on a small board | 4.00 | [AliExpress](https://it.aliexpress.com/item/32242626689.html) | Four are used. Each board carries its own 4.7 kOhm pull-up resistor |
| 1 | MLX90614 infrared thermometer | 6.50 | [AliExpress](https://it.aliexpress.com/item/1005009291217290.html) | Address `0x5A` |
| 1 | BH1750 light sensor | 3.00 | [Amazon.it](https://www.amazon.it/dp/B0CHM7R8YM) | Address `0x23` |
| 1 | Plastic box with lid, IP55 | 10.00 |  | TODO: size and model |
| 1 | DHT22, for the ambient temperature | 1.60 | [AliExpress](https://it.aliexpress.com/item/1005012742789341.html) | Or an SHT31, more accurate: 3.00 EUR, [AliExpress](https://it.aliexpress.com/item/1005006187432319.html) |
| 1 | Pack of 5 dual-MOSFET switch modules | 4.30 | [AliExpress](https://it.aliexpress.com/item/1005009812054697.html) | Two are used, one per heater channel |
| 1 | INA3221 3-channel monitor board | 2.80 | [AliExpress](https://it.aliexpress.com/item/1005011547623327.html) | R100 shunt resistors |
| 2 | Heating resistor, 100 Ohm, 10 W, aluminium case | 4.60 | [AliExpress](https://it.aliexpress.com/item/1005001267742631.html) | CGS THS10 100R |
| 1 | 12 V 1 A supply, barrel plug | 3.70 | [AliExpress](https://it.aliexpress.com/item/1005010072316039.html) | See [Power budget](#power-budget) |
|  | USB data cables for Arduino and ESP32, pin headers, wire, screws, heat-shrink tubing, hot glue | 6.00 |  | Estimate |

### Gateway

| Qty | Part | Price (EUR) | Link | Notes |
| --- | --- | --- | --- | --- |
| 1 | ESP32 development board | 10.00 | [Amazon.it](https://www.amazon.it/dp/B0D86JDPD6) | ESP32-WROOM-32D |
| 1 | Plastic box | 8.00 |  |  |

**Total: 153.50 EUR**, without shipping.

### Outdoor setup

These parts are not included in the total.

| Qty | Part | Notes |
| --- | --- | --- |
| 1 | Radiation shield (Stevenson screen) | Professional type, such as the Davis 7714 |
| 4 | PRC samples: two of material 1, two of material 2 | Same size within each pair, for example 6 x 6 cm and no larger than 8 x 8 cm |
| 4 | Thin aluminium plate, same size as the samples | One per sample |
| 1 | Expanded polystyrene (EPS) block, about 20 cm high, and a 0.5 cm EPS sheet | Sample holder |
| | Aluminium tape, white reflective film, Kapton tape, thermal paste, thermally conductive double-sided tape | To mount the samples |

### Tools

Soldering iron, small screwdrivers, wire stripper, drill, cutter or rotary tool, hot-glue gun, multimeter.

## Wiring at a glance

The numbers show the step where each part is connected. Every step has its own diagram.

![Overview of all the connections](images/wiring-overview.svg)

| Signal | Arduino pin | Where it connects |
| --- | --- | --- |
| DS18B20 data | D3 | Grove port **D3** |
| DHT22 data (ambient) | D7 | Grove port **D7** |
| Heater 1 PWM | D5 | Grove port **D5**, yellow wire |
| Heater 2 PWM | D6 | Grove port **D5**, white wire |
| LCD, INA3221, BH1750, MLX90614, SHT31 (if used) | SDA / SCL | Grove **I2C** ports |
| CC1101 CS / MOSI / MISO / SCK | D10 / D11 / D12 / D13 | microSD Shield |

The Grove D5 port carries both D5 and D6, so a single cable drives both MOSFET modules.

## Step 1 - Prepare the box

1. Hold the Arduino against one wall of the box and mark the USB connector and the power jack.
2. Cut the two openings and check that both plugs go in fully.
3. On the same side, cut a notch in the upper edge for the antenna connector.
4. On the opposite side, drill a hole for the sensor and heater cables.
5. In the lid, cut a window the size of the LCD's metal frame. Measure your own display first.

![Openings for USB and power](images/01-box-openings.jpg)

**Check:** the USB cable and the 12 V plug both go in from outside.

## Step 2 - Mount the Arduino

1. Place the Arduino in the box with its connectors in the two openings.
2. Fix it to the bottom of the box. TODO: how it is fixed (screws, standoffs, glue).

![Arduino in the box](images/02-arduino-in-box.jpg)

**Check:** the board does not move when you plug in the USB cable.

## Step 3 - Add the Grove Base Shield

1. Line up the shield's pins with the Arduino headers and press down evenly.
2. Set the shield's voltage switch to **5V**.

![Grove Base Shield on the Arduino](images/03-grove-shield.jpg)

**Check:** no pin is bent or sits outside its header.

## Step 4 - Install the power section

The two MOSFET modules and the INA3221 board sit next to the Arduino, on the free side of the box.

1. Fix the three boards to the bottom so that no metal parts touch.
2. Wire the 12 V line as in the diagram. The INA3221 sits on the **positive** side of each heater (high side):

   - +12 V from **Vin** goes to **IN+** of channel 1 and channel 2. A small terminal block makes it easy to split.
   - **IN-** of channel 1 goes to **VIN+** of MOSFET module 1, and IN- of channel 2 to VIN+ of module 2.
   - **VIN-** of both modules goes to the common ground.
   - Each heater goes between **OUT+** and **OUT-** of its module. OUT- is switched by the module: never connect it
     to ground.
   - Channel 3 of the INA3221 is free.

   ![Power wiring diagram](images/power-schematic.svg)

3. Measure each heating resistor with the multimeter and check that it reads about
   100 Ohm. A much lower value can overload the supply: see [Power budget](#power-budget).
4. Join the 12 V ground, the MOSFET grounds and the Arduino GND.
5. Connect the Grove cable from port **D5** to the control inputs: yellow to module 1, white to module 2,
   black to the ground of both. The red wire is not used.
6. Connect the INA3221 to a Grove **I2C** port.
7. Prepare a red/black pair for +12 V and GND. It plugs onto the **Vin** and **GND** pins in step 7.

![MOSFET modules, INA3221 and wiring](images/04-power-wiring.jpg)

**Check:** with the multimeter, make sure there is no short between +12 V and GND.

## Step 5 - Connect the sensors and heaters

1. Pass the cables through the hole in the side of the box.
2. Wire the four DS18B20 in parallel to Grove port **D3**. The 4.7 kOhm pull-up resistor is
   already on each sensor board, so you do not need to add one. The order of the pins changes from board to board:
   follow the names printed on yours.

   ![DS18B20 wiring](images/wiring-temperature-sensors.svg)

3. Connect the BH1750 and the MLX90614 to a Grove **I2C** port.

   ![Light sensor and infrared thermometer wiring](images/wiring-light-ir.svg)

4. Connect heater 1 to the output of MOSFET module 1 and heater 2 to the output of module 2, as in the
   [power wiring diagram](images/power-schematic.svg).
5. Leave the sensors loose for now. Give each one its role in [Step 11](#step-11---give-each-sensor-its-role), then
   come back here to mount them.
6. Attach the sensors to the back of the samples:

   | Sensor | Sample | Heater | Cable colour in the prototype |
   | --- | --- | --- | --- |
   | T1 | Material 1, free | None | Green |
   | T3 | Material 1, heated twin | Heater 1 | Yellow |
   | T2 | Material 2, free | None | Blue |
   | T4 | Material 2, heated twin | Heater 2 | Orange |

7. Fix heater 1 to the sample with T3 and heater 2 to the sample with T4. If the two are swapped, each loop
   reads the wrong sample and neither temperature is under control.
8. Mount the two samples of each pair in the same way: same insulation, same view of the sky. See
   [Sample holder](#sample-holder).
9. Add the ambient sensor inside a **professional radiation shield** (Stevenson screen), in moving air, away from
   the samples and the box, at least 1.25 m above the ground. The shield matters: in our
   [outdoor tests](https://doi.org/10.1021/acsaom.4c00099), a low-cost shield read up to 5 °C too high in the sun
   and about 1.5 °C too high in the shade. An error of this size can make a material that does not cool in
   daytime look as if it does.
   The firmware recognizes the sensor by itself at power-up. Connect only one of these:
   - **DHT22:** Grove port **D7**.
   - **SHT31:** a Grove **I2C** port, wired like the BH1750. It is more accurate than the DHT22.
   - **Fifth DS18B20:** in parallel with the others on port **D3**, with the role Ambient in Step 11. Use one
     without a pull-up resistor: five 4.7 kOhm resistors in parallel draw more current than a DS18B20 is
     specified to sink.

   ![DHT22 wiring](images/wiring-dht22.svg)

TODO: photos of the samples, the sensors and the heaters.

**Check:** pull each cable gently; nothing should move inside the box.

### Sample holder

This holder follows the one used in [Werlé et al. (2025)](https://doi.org/10.1016/j.xcrp.2025.102688):

![Cross-section of the sample holder](images/sample-holder.svg)

1. Take an EPS block about 20 cm high. It insulates the samples from the ground.
2. Cover its sides with aluminium tape and its top with a white, highly reflective film.
3. Make a lid from a 0.5 cm EPS sheet and cut one slot per sample, the same size as the sample. Leave a small gap
   underneath for the sensor and the heater.
4. Apply each material to an identical, thin aluminium plate, so that all samples have the same thermal mass.
5. Fix the sensor to the back of the plate with a little thermal paste and Kapton tape.
6. On the heated samples, fix the heater with thermally conductive double-sided tape.
7. Leave the samples open to the air. A closed box warms up and gives wrong results.

The heater gives about 1.4 W at most. For a cooling power of 170 W/m2 this is enough for samples of about 8 x 8 cm.

## Step 6 - Mount the LCD in the lid

1. Place the LCD behind the window, with the display facing out.
2. Fix it with hot glue around the edges. Keep the glue off the display and off the contrast trimmer (the
   small blue component).
3. Connect the backpack (GND, VCC, SDA, SCL) to a Grove cable and secure the joint.

   ![LCD wiring](images/wiring-lcd.svg)

4. Plug the cable into a free Grove **I2C** port. Do this **before** step 7: the radio shield covers the ports.

![LCD fixed inside the lid](images/05-lcd-in-lid.jpg)

**Check:** the lid can lie open next to the box without pulling the cable.

## Step 7 - Build and add the radio shield

1. Solder the stacking pins to the SparkFun microSD Shield.
2. Solder a 2x4 female header for the CC1101 to the prototyping area, so that the antenna connector points
   towards the antenna notch.
3. Wire the header. Check the pin numbers against the datasheet of your module, because they can differ:

   | CC1101 signal | Shield |
   | --- | --- |
   | VCC | **3.3 V** |
   | GND | GND |
   | CSN | D10 |
   | SI (MOSI) | D11 |
   | SO (MISO) | D12 |
   | SCK | D13 |

   GDO0 and GDO2 stay unconnected.

   ![Radio shield wiring](images/wiring-radio.svg)

4. Plug in the CC1101 and screw on the antenna.
5. Press the shield onto the Grove Base Shield.
6. Plug the red/black pair from step 4 onto **Vin** (red) and **GND** (black).

![Radio shield with the CC1101](images/06-radio-shield.jpg)

**Check:** with the multimeter, make sure there is no short between 3.3 V and GND.

![Everything connected, before closing](images/07-everything-connected.jpg)

## Step 8 - Upload the firmware

Keep the 12 V supply disconnected.

1. Install the [Arduino IDE](https://www.arduino.cc/en/software) and the libraries listed in the
   [README](../README.md).
2. Open `codes/Arduino_reader_and_transmitter/Arduino_reader_and_transmitter.ino`, select the board and the port,
   then upload. You do not need to change the sketch.
3. Open the Serial Monitor at **115200 baud**.

The firmware adapts to the parts that it finds at power-up: it works without the missing ones and shows their
values as `--`. The monitor lists them, for example `INFO: LCD OK` or `INFO: INA3221 power monitor not found`. If you
add a part later, restart the unit.

**Check:** every part you connected is listed as `OK`, and so is `CC1101 connection`. The LCD shows `--.-` for the temperatures until you
give the sensors their roles.

## Step 9 - Build the gateway

1. Wire the second CC1101 to the ESP32:

   | CC1101 signal | ESP32 pin |
   | --- | --- |
   | VCC | **3.3 V** |
   | GND | GND |
   | CSN | GPIO 5 |
   | SCK | GPIO 18 |
   | SO (MISO) | GPIO 19 |
   | SI (MOSI) | GPIO 23 |

   ![Gateway wiring](images/wiring-gateway.svg)

2. Screw on the antenna.
3. Upload `codes/ESP32_receiver/ESP32_receiver.ino`.

TODO: photo of the gateway.

**Check:** the Serial Monitor at 115200 baud prints `INFO: ESP32-Gateway CC1101 connection OK`.
Close the Serial Monitor before you go on: only one program at a time can use the port.

## Step 10 - First power-up

1. Leave the lid open and connect the 12 V supply to the Arduino's power jack.
2. Check that the LCD turns on and that the first line reads `PID:OFF TX:RAD`, followed by `A`
   (auto) and the setpoint.
3. Connect the gateway to the computer, open `index.html` in Chrome or Edge and press **Connect Gateway**.
4. Wait for the first data: the unit sends one line every 10 seconds.

**If something smells or smokes, unplug the 12 V supply at once.**

## Step 11 - Give each sensor its role

All DS18B20 sensors look the same to the Arduino, so you tell it which is which from the dashboard. No programming.

1. In the dashboard press **Sensor setup**. The PID switches off and the list shows all the sensors found.
2. Before you start, wait until all of them show about the same temperature. Differences of a few tenths of a degree
   are normal. If one is far from the others, replace it.
3. Hold one sensor between your fingers. After a few seconds its row turns yellow.
4. In that row choose the role: T1, T2, T3 or T4 (Ambient only for a fifth DS18B20). Put a label with the same name on the cable.
5. Repeat for the other sensors, then press **Close setup**.
6. Mount the sensors on the samples, as described in [Step 5](#step-5---connect-the-sensors-and-heaters).

The unit stores the roles and keeps them after a restart. If you replace a sensor, repeat this step for the new one.

**Check:** T1, T2, T3 and T4 all have a sensor. With a DHT22 or an SHT31 the role Ambient stays empty.

## Step 12 - Test the heaters

The sensors and the heaters must already be on the samples.

1. Warm T3 and then T4 with your fingers and check that the right value rises. This confirms the sensors are
   not swapped.
2. Type a setpoint about 5 °C above room temperature and press **Set**.
3. Press **PID ON** and stay next to the unit. The power of both channels must rise, and T3 and T4 must climb
   to the setpoint. If a power value is negative, swap IN+ and IN- of that channel.
4. Press **PID OFF** and check that the power returns to about zero.
5. Press **Auto** to go back to the ambient setpoint, and enter the area of each sample in the dashboard to get
   the cooling power in W/m2.

**If something smells, smokes or goes more than 10 °C above the setpoint, unplug the 12 V supply at once.**

## Step 13 - Close the box

1. Switch off and unplug everything.
2. Fold the cables so that none of them crosses the edge of the box or presses on the radio shield.
3. Put on the lid with the antenna in its notch, then tighten the four screws a little at a time, crosswise.
4. Seal the openings if the unit goes outdoors.
5. Connect the 12 V supply and check the LCD and the dashboard once more.

## Power budget

The 12 V supply feeds the electronics and both heaters, so the total must stay below 1 A. With R the
resistance of one heater, each channel draws at most `12 V / R`:

| Heater resistance | Current, one heater | Current, both heaters | Power, one heater | 1 A supply |
| --- | --- | --- | --- | --- |
| 1 Ohm | 12 A | 24 A | 144 W | **Dangerous: do not connect** |
| 10 Ohm | 1.20 A | 2.40 A | 14.4 W | Not enough |
| 22 Ohm | 0.55 A | 1.09 A | 6.5 W | Not enough |
| 47 Ohm | 0.26 A | 0.51 A | 3.1 W | Fine |
| **100 Ohm (this build)** | 0.12 A | 0.24 A | 1.4 W | Fine |

PWM lowers the average current, not the peak: at every pulse the heater draws the full current in the table.
The INA3221 board, with its 0.1 Ohm shunts, measures up to about 1.6 A per channel.

When the 12 V comes from the Vin pin, the heater current also flows through the Arduino's power jack and its
protection diode, which are not made for large loads. Keep the total well below 1 A, or feed the MOSFET
modules straight from the supply.

## Troubleshooting

| Problem | What to check |
| --- | --- |
| LCD lit but empty | Turn the contrast trimmer. If nothing changes, check that the Serial Monitor prints `INFO: LCD OK` at power-up |
| `CC1101 connection error` | 3.3 V supply, the four SPI wires, the pin order of the module |
| Dashboard connects but shows no data | Antennas on both sides, `TX:RAD` on the LCD, unit powered |
| A temperature shows `--` | Its role in **Sensor setup**, its wiring |
| `Ambient sensor not found` | Wiring of the DHT22 (port D7) or SHT31 (I2C port), then restart the unit; until then use **Set** |
| A sensor is missing in **Sensor setup** | Its wiring on port D3; then close and open the setup again |
| Cooling power shows `--` | The note under the value gives the reason: PID off, sample not at the setpoint, area missing |
| All temperatures show `--` | Data line on D3, common ground, VCC |
| Heater stays cold with PID ON | 12 V supply, D5/D6 cable, T3/T4 reading and setpoint: without both, the heater stays off. It also stays off when the sample is already above the setpoint |
| Arduino restarts when the heaters turn on | Supply overloaded: see [Power budget](#power-budget) |
| **Connect Gateway** does nothing | Use Chrome or Edge on a computer and close the Serial Monitor |
