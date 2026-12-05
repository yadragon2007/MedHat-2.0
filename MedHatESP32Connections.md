# ESP32 (30-pin) Connection Guide (MedHatESP32)

Project: **pacemaker ESP32. Reads the ECG from the Human ESP32, paces missed beats, measures temperature and sweat, and streams data to the website over WiFi**

> **Code pin** is the GPIO number you write in code, for example `pinMode(17, INPUT_PULLUP)`.
> **Physical pin** is the position (1 to 30) on the board diagram. You never use it in code.

> **(assumed)** `MedHat.ino` is still empty, so the parts below are a proposal based on the open work in the project notes. Every part marked **(assumed)** is a guess. Change the part or the pin here **and** in the code together.

---

## 1. Pin summary

| Part | Qty | Code pins |
|---|---|---|
| ECG input from Human ESP32 | 1 | **34** |
| Sweat sensor (GSR, analog out) **(assumed)** | 1 | **35** |
| Pacing-rate potentiometer (middle leg) **(assumed)** | 1 | **32** |
| Temperature sensor (DS18B20 data) **(assumed)** | 1 | **4** |
| Pacing output signal | 1 | **25** |
| LEDs (through resistors) | 3 | **26** (pace), **27** (sense), **23** (status) |
| Push button (pacemaker on/off) **(assumed)** | 1 | **17** |

---

## 2. Pins in code

```cpp
// Inputs
const int ecgInPin   = 34;  // ECG from Human ESP32 (ADC1, input only)
const int sweatPin   = 35;  // GSR sweat sensor     (ADC1, input only)
const int ratePot    = 32;  // pacing lower-rate pot (ADC1)
const int tempPin    = 4;   // DS18B20 one-wire data (digital)
const int btnPacer   = 17;  // pacemaker on/off, INPUT_PULLUP

// Outputs
const int paceOutPin = 25;  // pacing pulse (digital, or DAC1 for an analog spike)
const int PaceLED    = 26;  // flashes on every paced beat
const int SenseLED   = 27;  // flashes on every natural (sensed) beat
const int StatusLED  = 23;  // WiFi / pacer status
const int LEDs[3]    = { PaceLED, SenseLED, StatusLED };
```

---

## 3. Full connection table

| Part | Name | Code pin | Physical pin | Side of board | Type |
|---|---|---|---|---|---|
| ECG input | from Human ESP32 GPIO13 (after RC filter) | **34** | 4 | Left | ADC1, input only |
| Sweat sensor **(assumed)** | SIG / analog out | **35** | 5 | Left | ADC1, input only |
| Rate pot **(assumed)** | middle leg | **32** | 6 | Left | ADC1 input |
| Temperature sensor **(assumed)** | DS18B20 data (yellow) | **4** | 20 | Right | Digital, one-wire |
| Pacing output | pulse to Human ESP32 / scope | **25** | 8 | Left | Digital output or DAC1 |
| Pace LED (red) | resistor side | **26** | 9 | Left | Digital output |
| Sense LED (green) | resistor side | **27** | 10 | Left | Digital output |
| Status LED (blue) **(assumed)** | resistor side | **23** | 30 | Right | Digital output |
| Button **(assumed)** | one leg | **17** | 22 | Right | Digital input, pull-up |

### Power pins

| Pin | Physical pin | Use |
|---|---|---|
| **3V3** | 16 | Power for the sweat sensor, temperature sensor and pot |
| **5V (VIN)** | 15 | Not needed by any part here (board is powered over USB) |
| **GND** | 14 (left), 17 (right) | Common ground for everything, **including the Human ESP32** |

---

## 4. Wiring details

### ECG input from the Human ESP32

```
Human ESP32                         MedHat ESP32
-----------                         ------------
GPIO13 -> RC low-pass filter  --->  GPIO34
GND    ---------------------------  GND        (must be shared)
```

- The Human board makes the ECG as PWM on GPIO13. Take the signal **after** its RC filter, so MedHat reads a smooth 0 to 3.3V waveform (0 to 4095).
- **Connect the two boards' GND together**, otherwise the reading is garbage.
- GPIO34 is **ADC1**, so it keeps working when WiFi is on.
- Today the Human board only outputs the ECG on GPIO13 in **mode 0 (normal)**. In mode 3 (complete heart block) GPIO13 is flat and the ECG goes to Serial only. For the pacemaker to detect the heart block, the Human firmware must also put the mode 3 ECG on GPIO13.

### Pacing output

```
MedHat GPIO25 -> 1k ohm resistor -> Human ESP32 GPIO36 (free input-only pin)   (assumed)
                                 -> or an oscilloscope / LED for the demo
```

- **(assumed)** link to the Human board: the pacing pulse goes to a free input on the Human ESP32 (GPIO36, physical pin 2) so the heart model can beat when paced. The Human firmware does not read this pin yet.
- GPIO25 is also **DAC1**. Use `dacWrite(25, value)` if you want a real analog pacing spike instead of a digital pulse. DAC output works with WiFi on (only ADC2 *reading* is blocked).
- The 1k resistor protects both pins if one board is unpowered.

### Sweat sensor (x1) **(assumed: Grove-style GSR module with analog output)**

```
Sensor pin   Connect to
----------   ----------------------
SIG          GPIO35
VCC          3V3  (never 5V, the output would go above 3.3V)
GND          GND
```

- If your sensor only works at 5V, put a voltage divider (for example 10k / 20k) on SIG so GPIO35 never sees more than 3.3V.

### Temperature sensor (x1) **(assumed: DS18B20, waterproof probe)**

```
Sensor wire   Connect to
-----------   ----------------------
Red (VCC)     3V3
Black (GND)   GND
Yellow (DATA) GPIO4  + 4.7k ohm resistor from GPIO4 to 3V3
```

- The 4.7k pull-up is **required**.
- Libraries: `OneWire` and `DallasTemperature`.
- Digital sensor, so it doesn't care about ADC1/ADC2 or WiFi.
- If you use an **analog** sensor instead (LM35, NTC thermistor), move it to a free ADC1 pin: **36**, **39** or **33**. Not GPIO4.

### Pacing-rate potentiometer (x1) **(assumed)**

```
Pot leg      Connect to
----------   ----------------------
Left leg     GND
Middle leg   GPIO32
Right leg    3V3  (never 5V)
```

- Sets the pacemaker's lower rate limit (for example 40 to 100 BPM). Drop it if you hard-code the rate.

### Push button (x1) **(assumed)**

```
Button leg A  ->  GPIO17
Button leg B  ->  GND
```

- Use `pinMode(17, INPUT_PULLUP)`. Released reads **HIGH**, pressed reads **LOW**.
- Toggles the pacemaker on/off so you can show the heart with and without pacing.

### LEDs (x3)

```
GPIO -> 220 to 330 ohm resistor -> LED long leg (+) -> LED short leg (-) -> GND
```

- **Pace LED (GPIO26)**: flashes when the pacemaker fires.
- **Sense LED (GPIO27)**: flashes when a natural beat is detected on the ECG.
- **Status LED (GPIO23)** **(assumed)**: on when WiFi is connected, blinks while connecting.

---

## 5. Wiring diagram (text)

```
                 ESP32 30-pin
                +-------------+
  ECG in ------ | 34      23  | -------- Status LED
  Sweat ------- | 35      19  |
  Rate pot ---- | 32      18  |
                | 33      17  | -------- Button (pacer on/off)
  Pace out ---- | 25      16  |
  Pace LED ---- | 26       4  | -------- DS18B20 data (+4.7k to 3V3)
  Sense LED --- | 27      GND | -------- common GND (+ Human ESP32 GND)
  3V3 --------- | 3V3         |
                +-------------+
```

This is a simplified layout. Check the real pin positions against your pinout diagram.

---

## 6. Free (unused) pins

| Code pin | Digital read | Digital write | Analog read | PWM | Notes |
|---|---|---|---|---|---|
| **36** | Yes | No | ADC1 (WiFi on or off) | No | Input only, no pull-up. Spare analog input |
| **39** | Yes | No | ADC1 (WiFi on or off) | No | Input only, no pull-up. Spare analog input |
| **33** | Yes | Yes | ADC1 (WiFi on or off) | Yes | Best spare pin, analog or digital |
| **16** | Yes | Yes | No | Yes | Spare digital pin |
| **18** | Yes | Yes | No | Yes | Spare digital pin |
| **19** | Yes | Yes | No | Yes | Spare digital pin |
| **13** | Yes | Yes | ADC2 (WiFi off only) | Yes | Digital only once WiFi is on |
| **14** | Yes | Yes | ADC2 (WiFi off only) | Yes | Outputs PWM at boot |
| **21** | Yes | Yes | No | Yes | I2C SDA, keep for an OLED or I2C sensor |
| **22** | Yes | Yes | No | Yes | I2C SCL, keep for an OLED or I2C sensor |
| **5** | Yes | Yes | No | Yes | Strapping pin, PWM at boot |
| **15** | Yes | Yes | ADC2 (WiFi off only) | Yes | Strapping pin, PWM at boot |
| **12** | Yes | Yes | ADC2 (WiFi off only) | Yes | Strapping pin, must be LOW at boot |
| **2** | Yes | Yes | ADC2 (WiFi off only) | Yes | Strapping pin, onboard LED |
| **1** | Yes | Yes | No | Yes | TX0, USB serial, avoid |
| **3** | Yes | Yes | No | Yes | RX0, USB serial, avoid |

---

## 7. Important notes

- **This board runs WiFi** (WebSocket to the website), so **every analog read is on ADC1** (32, 34, 35). ADC2 pins (2, 4, 12, 13, 14, 15, 25, 26, 27) cannot do `analogRead()` while WiFi is on. In this plan they are only used as digital pins or DAC output, which is fine.
- **GPIO34, 35, 36, 39 are input only.** Never use them for LEDs or the pacing output.
- **Strapping pins (2, 5, 12, 15)** are read at boot. None of them are used in this plan.
- **GPIO1 and GPIO3** are used by USB serial. Avoid them if you use `Serial` or upload code.
- **Never feed more than 3.3V** into any GPIO, including the ECG line from the Human board and the sweat sensor output.
- **Always share one common GND** between both ESP32 boards and all sensors.
- Educational simulation only. This is not a medical device.
