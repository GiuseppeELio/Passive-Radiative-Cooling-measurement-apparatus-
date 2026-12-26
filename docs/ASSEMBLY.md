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

### FRESCO-Core

| Qty | Part | Notes |
| --- | --- | --- |
| 1 | Arduino Uno | |
| 1 | Grove Base Shield | Plugs onto the Arduino |
| 1 | SparkFun microSD Shield | Carries the radio; the firmware does not use the SD slot |
| 1 | CC1101 module, 433 MHz, SMA connector | Marked "433M V2.0" |
| 1 | 433 MHz antenna, SMA | Make sure it is not a 2.4 GHz antenna: they look alike |
| 2 | Dual-MOSFET switch module | One per heater channel. TODO: exact model |
| 1 | INA3221 3-channel monitor board | R100 shunt resistors |
| 1 | 20x4 LCD (2004A) with I2C backpack | Address `0x3F` in the firmware |
| 4 | DS18B20 temperature sensor on a small board | Each board carries its own 4.7 kOhm pull-up resistor |
| 1 | Ambient temperature sensor | A fifth DS18B20, or a DHT22 |
| 1 | BH1750 light sensor | Address `0x23` |
| 1 | MLX90614 infrared thermometer | Address `0x5A` |
| 2 | Heating resistor, 100 Ohm, 10 W, aluminium case | CGS THS10 100R |
| 1 | Plastic box with lid, IP55 | TODO: size and model |
| 1 | 12 V 1 A supply, barrel plug | See [Power budget](#power-budget) |
| 4 | PRC samples: two of material 1, two of material 2 | Same size within each pair. TODO: size |
| | Grove cables, wire, screws, heat-shrink tubing, hot glue | |

### Gateway

| Qty | Part | Notes |
| --- | --- | --- |
| 1 | ESP32 development board | TODO: exact model |
| 1 | CC1101 module, 433 MHz, with antenna | Same type as above |
| 1 | USB data cable | |

### Tools

Soldering iron, small screwdrivers, wire stripper, drill, cutter or rotary tool, hot-glue gun, multimeter.

## Wiring at a glance

| Signal | Arduino pin | Where it connects |
| --- | --- | --- |
| DS18B20 data (all sensors) | D3 | Grove port **D3** |
| DHT22 data (only if used for ambient) | D7 | Grove port **D7** |
| Heater 1 PWM | D5 | Grove port **D5**, yellow wire |
| Heater 2 PWM | D6 | Grove port **D5**, white wire |
| LCD, INA3221, BH1750, MLX90614 | SDA / SCL | Grove **I2C** ports |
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
2. Run +12 V through the INA3221 so that it measures each heater separately:

   ```
   +12 V --> INA3221 CH1 --> MOSFET module 1 input (+)     module 1 output --> heater 1
   +12 V --> INA3221 CH2 --> MOSFET module 2 input (+)     module 2 output --> heater 2
   GND   --> input (-) of both modules
   ```

3. Measure each heating resistor with the multimeter and check that it reads about
   100 Ohm. A much lower value can overload the supply: see [Power budget](#power-budget).
4. Join the 12 V ground, the MOSFET grounds and the Arduino GND.
5. Connect the Grove cable from port **D5** to the control inputs: yellow to module 1, white to module 2,
   black to the ground of both. The red wire is not used.
6. Connect the INA3221 to a Grove **I2C** port.
7. Prepare a red/black pair for +12 V and GND. It plugs onto the **Vin** and **GND** pins in step 7.

![MOSFET modules, INA3221 and wiring](images/04-power-wiring.jpg)

TODO: draw the full schematic and confirm the IN+ / IN- side of each INA3221 channel.

**Check:** with the multimeter, make sure there is no short between +12 V and GND.

## Step 5 - Connect the sensors and heaters

1. Pass the cables through the hole in the side of the box.
2. Wire the four DS18B20 in parallel to Grove port **D3**. The 4.7 kOhm pull-up resistor is
   already on each sensor board, so you do not need to add one.
3. Connect the board with the BH1750 and the MLX90614 to a Grove **I2C** port.
4. Connect heater 1 to the output of MOSFET module 1 and heater 2 to the output of module 2.
5. Attach the sensors to the back of the samples:

   | Sensor | Sample | Heater | Cable colour |
   | --- | --- | --- | --- |
   | T1 | Material 1, free | None | Green |
   | T3 | Material 1, heated twin | Heater 1 | Yellow |
   | T2 | Material 2, free | None | Blue |
   | T4 | Material 2, heated twin | Heater 2 | Orange |

6. Fix heater 1 to the sample with T3 and heater 2 to the sample with T4. If the two are swapped, each loop
   reads the wrong sample and neither temperature is under control.
7. Mount the two samples of each pair in the same way: same insulation, same view of the sky.
8. Add the ambient sensor. Place it in the shade, in moving air, away from the samples and the box.
   - **Fifth DS18B20 (default):** wire it in parallel with the others on port **D3**. The firmware finds it at
     power-up; you do not need its address. Use one without a pull-up resistor, or remove the resistor from
     its board: five 4.7 kOhm resistors in parallel draw more current than a DS18B20 is specified to sink.
   - **DHT22:** connect it to port **D7** and set `TAMB_CON_DHT22` to `1` at the top of the sketch.

TODO: photos of the samples, the sensors and the heaters.

**Check:** pull each cable gently; nothing should move inside the box.

## Step 6 - Mount the LCD in the lid

1. Place the LCD behind the window, with the display facing out.
2. Fix it with hot glue around the edges. Keep the glue off the display and off the contrast trimmer (the
   small blue component).
3. Connect the backpack (GND, VCC, SDA, SCL) to a Grove cable and secure the joint.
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
   | CSN | D10, through a divider |
   | SI (MOSI) | D11, through a divider |
   | SO (MISO) | D12 |
   | SCK | D13, through a divider |

   GDO0 and GDO2 stay unconnected.
4. Plug in the CC1101 and screw on the antenna.
5. Press the shield onto the Grove Base Shield.
6. Plug the red/black pair from step 4 onto **Vin** (red) and **GND** (black).

![Radio shield with the CC1101](images/06-radio-shield.jpg)

**Signal levels.** Powering the module from 3.3 V is not enough: the Arduino Uno drives D10, D11 and D13 at 5 V,
while the CC1101 inputs must stay below 3.6 V when it is powered from 3.3 V. The level shifter on the microSD
Shield serves the SD slot, not the header you wired. Add a voltage divider to each of the three lines:

```
D10 / D11 / D13 ---[ 1 kOhm ]---+--- CSN / SI / SCK of the CC1101
                                |
                            [ 2 kOhm ]
                                |
                               GND
```

A 74HC4050 powered from 3.3 V does the same job. D12 (SO) goes straight to the Arduino, because there the
CC1101 is the one that drives the line. The ESP32 works at 3.3 V, so the gateway needs none of this.

**Check:** with the multimeter, make sure there is no short between 3.3 V and GND.

![Everything connected, before closing](images/07-everything-connected.jpg)

## Step 8 - Upload the firmware

Keep the 12 V supply disconnected.

1. Install the [Arduino IDE](https://www.arduino.cc/en/software) and the libraries listed in the
   [README](../README.md).
2. Find the address of each DS18B20: connect one sensor at a time, run the example
   *OneWire > DS18x20_Temperature* with the pin changed to `3`, and write down the address it prints.
3. Open `codes/Arduino_reader_and_transmitter/Arduino_reader_and_transmitter.ino` and put your four addresses
   in `INDIRIZZI_DS`, in the order T1, T2, T3, T4. Leave out the ambient sensor.
4. Select the board and the port, then upload.
5. Open the Serial Monitor at **115200 baud**.

**Check:** the monitor prints `INFO: Sensore ambiente OK` (ambient sensor found) and
`INFO: CC1101 Connection OK`. After about 10 seconds the LCD shows the
temperatures.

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

2. Screw on the antenna.
3. Upload `codes/ESP32_receiver/ESP32_receiver.ino`.

TODO: photo of the gateway.

**Check:** the Serial Monitor at 115200 baud prints `INFO: ESP32-Gateway CC1101 Connection OK`.
Close the Serial Monitor before you go on: only one program at a time can use the port.

## Step 10 - First power-up

1. Leave the lid open and connect the 12 V supply to the Arduino's power jack.
2. Check that the LCD turns on and that the first line reads `PID:OFF TX:RAD`, followed by `A`
   (auto) and the setpoint.
3. Connect the gateway to the computer, open `index.html` in Chrome or Edge and press **Connect Gateway**.
4. Wait for the first data: the unit sends one line every 10 seconds.
5. Warm T3 and then T4 with your fingers and check that the right value rises. This confirms the sensors are
   not swapped.
6. Type a setpoint about 5 °C above room temperature and press **Set**.
7. Press **PID ON** and stay next to the unit. The power of both channels must rise, and T3 and T4 must climb
   to the setpoint.
8. Press **PID OFF** and check that the power returns to about zero.
9. Press **Auto** to go back to the ambient setpoint, and enter the area of each sample in the dashboard to get
   the cooling power in W/m2.

**If something smells, smokes or goes more than 10 °C above the setpoint, unplug the 12 V supply at once.**

## Step 11 - Close the box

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
| LCD lit but empty | Turn the contrast trimmer. If nothing changes, try address `0x27` in the sketch |
| `CC1101 Connection Error` | 3.3 V supply, the four SPI wires, the pin order of the module |
| Dashboard connects but shows no data | Antennas on both sides, `TX:RAD` on the LCD, unit powered |
| A temperature shows `--` | Sensor address in the sketch, its wiring |
| `Sensore ambiente non trovato` | All four sample sensors and the ambient one must be connected at power-up; until then use **Set** |
| Cooling power shows `--` | The note under the value gives the reason: PID off, sample not at the setpoint, area missing |
| All temperatures show `--` | Data line on D3, common ground, VCC |
| Heater stays cold with PID ON | 12 V supply, D5/D6 cable, T3/T4 reading and setpoint: without both, the heater stays off. It also stays off when the sample is already above the setpoint |
| Arduino restarts when the heaters turn on | Supply overloaded: see [Power budget](#power-budget) |
| **Connect Gateway** does nothing | Use Chrome or Edge on a computer and close the Serial Monitor |
