# Single-floor Arduino elevator

This Arduino Uno R3 project moves an empty tabletop model car between a lower and an upper landing. Press **UP** or **DOWN** once to send the car to the matching landing. The car stops when the destination limit switch opens. The physical **STOP** button disables the motor and latches a fault. Clear the cause, release STOP, and reset the Uno to resume operation.

<img title="" alt="" src="/img/duo.png">


| Version | Sketch | Controls and feedback |
| --- | --- | --- |
| Physical buttons | `SingleFloorElevator.ino` | UP, DOWN, and STOP buttons. The onboard LED stays lit on a fault, and Serial Monitor reports the cause. |
| Touchscreen | `TouchscreenElevator.ino` | The same physical buttons plus **TOP** and **BOTTOM** on the display. The display shows limit status, direction of travel, and faults. |

Use this project only for a small tabletop model. Use a guided lightweight car, physical end stops, a slow drive that mechanically holds the car with power off, and an accessible switch that cuts motor power. The motor driver releases the motor in standby, so the drive must hold the car mechanically.

## Parts

- Arduino Uno R3 and USB cable
- TB6612FNG motor driver breakout with an accessible STBY pin
- Small reversible DC gearmotor with a self-locking drive and a separate, current-limited motor supply. Match the supply voltage to the motor and verify that the motor’s stall current is within the breakout’s continuous rating.
- Two normally open (NO) momentary buttons for UP and DOWN, one normally closed (NC) momentary STOP button, and two lever limit switches with COM and NC contacts
- One 10 kΩ resistor, hookup wire, and a guided model car and frame
- For the touchscreen version, an **Adafruit 2.8-inch capacitive TFT breakout, product 2090**, configured for SPI and used in portrait orientation. The breakout uses an ILI9341 display and an FT6206-compatible touch controller. An optional fault LED uses a 330 Ω series resistor. [Breakout details](https://www.adafruit.com/product/2090) · [SPI wiring and jumper setup](https://learn.adafruit.com/adafruit-2-8-and-3-2-color-tft-touchscreen-breakout-v2/spi-wiring-and-test)

## Wiring

Disconnect power before wiring. Position each limit switch so it opens before the car reaches the physical end stop and stays open while the car is parked at that landing.

**When upgrading from the physical-button version to the touchscreen version, move STOP from D10 to A0 before connecting the display.** The display uses D10 for chip select.

| Uno pin | Physical-button version | Touchscreen version |
| --- | --- | --- |
| D2 | UP button, NO | UP button, NO |
| D3 | DOWN button, NO | DOWN button, NO |
| D4 | Bottom limit, NC | Bottom limit, NC |
| D5 | Driver PWMA | Driver PWMA |
| D6 | Driver AIN1 | Driver AIN1 |
| D7 | Driver AIN2 | Driver AIN2 |
| D8 | Driver STBY with a 10 kΩ resistor to GND | Driver STBY with a 10 kΩ resistor to GND |
| D9 | Top limit, NC | Top limit, NC |
| D10 | STOP button, NC | TFT CS |
| D11 | — | TFT MOSI |
| D12 | — | TFT MISO |
| D13 | — | TFT CLK |
| A0 | — | STOP button, NC |
| A1 | — | TFT D/C |
| A2 | — | Optional fault LED anode through 330 Ω, with cathode to GND |
| A4 / SDA | — | Touchscreen SDA |
| A5 / SCL | — | Touchscreen SCL |
| 5V | Driver VCC | Driver VCC and TFT VIN |
| GND | Driver GND, motor supply negative, and the common contact on all five switches | Same connections, plus TFT GND |

Power the Uno by USB. Connect the motor supply positive to the driver’s **VM** terminal and the motor leads to **AO1** and **AO2**, sometimes labeled **A01** and **A02**. Leave driver channel B unused. On the display breakout, leave IRQ and the microSD pins unused.

The physical-button sketch uses internal pull-ups. UP and DOWN read LOW when pressed. The limits read LOW away from the landings and HIGH when actuated. STOP reads LOW when released and HIGH when pressed. An open wire on a limit input is treated as an actuated limit, and an open STOP wire latches a fault. The touchscreen displays an open limit circuit as **Top limit** or **Bottom limit**. If the car is away from the indicated landing, check the switch and wiring before powering the model again.

## Upload

1. Open the sketch for your version in the Arduino IDE. The physical-button sketch uses the Arduino core. For the touchscreen sketch, install **Adafruit ILI9341** through Library Manager and accept its dependencies. Touch input uses the Uno’s built-in Wire library.
2. Select **Arduino Uno** and its USB port, then upload. Open Serial Monitor at **9600 baud** for diagnostics.

## Bench test

Keep the motor mechanically disconnected from the car for the first four checks.

1. Press UP or tap TOP and verify that the motor turns in the lift direction. Open the top limit by hand and verify that the motor stops. Repeat with DOWN or BOTTOM and the bottom limit. Switch off power before swapping the motor leads if the direction is reversed.
2. While the motor is turning, press STOP. Verify that the motor stops and that the fault appears in the display or Serial Monitor. On the physical-button version, the onboard LED should stay lit. Release STOP, clear the cause of the fault, and press the Uno’s RESET button.
3. Hold each destination limit open in turn and verify that a command toward that landing leaves the motor off. On the physical-button version, verify that power-up and reset cause no movement, even with a command held during reset. With the car between landings, release both buttons before selecting either direction. On the touchscreen version, hold a finger on the screen through arrival and verify that the controller waits for release and a new tap before starting another trip.
4. On the physical-button sketch, release both limit switches and issue a command without opening the destination limit. With the default settings, verify that the controller stops and reports a travel timeout after six seconds. Then hold only the departure limit open and command travel away from it. Verify a departure fault after one second.
5. Cut motor power and connect the drive to the empty model car. Check that the car stays in place with power off. Test both directions on the model and verify that each limit stops the car before its physical end stop.

Set `kTravelTimeoutMs` slightly above the measured end-to-end travel time and adjust `kDepartureTimeoutMs` to give the car enough time to clear its starting limit. In the physical-button sketch, `kMotorSpeed` sets the PWM duty cycle on a scale from 0 to 255.

## References

- [Arduino Uno R3 board and pinout](https://docs.arduino.cc/hardware/uno-rev3/)
- [Toshiba TB6612FNG datasheet](https://toshiba-semicon-storage.com/info/TB6612FNG_datasheet_en_20141001.pdf?did=10660&prodName=TB6612FNG)
- [Arduino IDE upload guide](https://docs.arduino.cc/software/ide-v2/tutorials/getting-started/ide-v2-uploading-a-sketch/)
