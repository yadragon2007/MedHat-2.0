# Human ESP32 Connection Guide (MedHat 2.5 schematic)

Board: **Human** (the patient). **2 servos (atrium and ventricle), 4 LEDs, 4 push buttons, 1 ECG output (DAC), 3 wires to the MedHat ESP32.** No potentiometers on this board.

> Source of truth: the EasyEDA schematic **MedHat 2.5** (`docs/schematic.png`). If you change a wire, change the schematic, this file and `ESP32-SYSTEM/Human/Human.ino` together.
>
> **Code pin** is the GPIO number used in code. **Sch. pin** is the pin number on the ESP32 symbol in the schematic (1 to 38).

---

## 1. Pin summary

| Part | Qty | Code pins |
|---|---|---|
| Servos (signal) | 2 | **18** (servo1, atrium), **19** (servo2, ventricle) |
| Push buttons SW1 to SW4 | 4 | **33, 4, 16, 17** |
| LEDs U2 to U5 (through 1K) | 4 | **23, 27, 26, 13** |
| ECG output (DAC1, to the summing node) | 1 | **25** |
| Pace inputs from MedHat | 2 | **21** (atrium), **22** (ventricle) |
| Atrial sense output to MedHat | 1 | **14** |
| Potentiometers | 0 | none (all pots are on the MedHat board) |

---

## 2. Pins in code (`Human.ino`)

```cpp
const int atriumServoPin    = 18;   // servo1
const int ventricleServoPin = 19;   // servo2

const int GreenLED = 23;   // U2 (R6)
const int RedLED1  = 27;   // U3 (R7)
const int RedLED2  = 26;   // U4 (R8)
const int RedLED3  = 13;   // U5 (R9)

const int btn1 = 33;       // SW1 -> mode 0 Normal
const int btn2 = 4;        // SW2 -> mode 1 Sick sinus
const int btn3 = 16;       // SW3 -> mode 2 Mobitz II
const int btn4 = 17;       // SW4 -> mode 3 Complete heart block

const int ecgSignalPin      = 25;   // DAC1 -> R4 10K -> summing node
const int paceAtrialInPin   = 21;   // <- MedHat GPIO19
const int paceVentInPin     = 22;   // <- MedHat GPIO18
const int atrialSenseOutPin = 14;   // -> MedHat GPIO16

#define HUMAN_HAS_POTS false        // no pots on this board in 2.5
const int HUMAN_FIXED_BPM = 72;     // mode 0 rate without a pot
```

---

## 3. Full connection table

| Part | Connects to | Code pin | Sch. pin | Type |
|---|---|---|---|---|
| servo1 (atrium) | pin 1 signal; pin 2 GND; pin 3 +5V | **18** | 28 | PWM output |
| servo2 (ventricle) | pin 1 signal; pin 2 GND; pin 3 +5V | **19** | 27 | PWM output |
| SW1 (button 1) | other leg to GND | **33** | 8 | Input, pull-up |
| SW2 (button 2) | other leg to GND | **4** | 32 | Input, pull-up |
| SW3 (button 3) | other leg to GND | **16** | 31 | Input, pull-up |
| SW4 (button 4) | other leg to GND | **17** | 30 | Input, pull-up |
| U2 LED (green, mode 0) | R6 1K, LED cathode to GND | **23** | 21 | Output |
| U3 LED (red 1, mode 1) | R7 1K, LED cathode to GND | **27** | 11 | Output |
| U4 LED (red 2, mode 2) | R8 1K, LED cathode to GND | **26** | 10 | Output |
| U5 LED (red 3, mode 3) | R9 1K, LED cathode to GND | **13** | 15 | Output |
| ECG out | R4 10K to the summing node (node goes to MedHat GPIO33) | **25** | 9 | DAC1 output |
| Pace atrium in | MedHat GPIO19 | **21** | 25 | Input |
| Pace ventricle in | MedHat GPIO18 | **22** | 22 | Input |
| Atrial sense out | MedHat GPIO16 | **14** | 12 | Output |

### Power pins

| Pin | Sch. pin | Connects to |
|---|---|---|
| **5V** | 19 | +5V (same +5V net as the servos and the MedHat 5V pin) |
| **GND** | 20 | GND (shared with the MedHat board, LEDs, buttons, servos) |
| **3V3** | 1 | not connected |

---

## 4. Wiring details

### Servos

```
servo pin 1 (signal)  -> GPIO18 (servo1) / GPIO19 (servo2)
servo pin 2           -> GND
servo pin 3           -> +5V
```

- Two servos together can reset the ESP32 on USB power. Use a 5 V supply that can give enough current, with GND shared.

### Buttons SW1 to SW4

```
SW leg 1 -> GND        SW leg 2 -> GPIO33 / 4 / 16 / 17
```

- No external resistor. `pinMode(pin, INPUT_PULLUP)`: released = HIGH, pressed = LOW.

### LEDs U2 to U5

```
GPIO -> 1K (R6..R9) -> LED anode, LED cathode -> GND      (HIGH = on)
```

### ECG summing node (shared with MedHat)

```
Human GPIO25 (ECG DAC) ── R4 10K ──┬── R5 10K ── MedHat GPIO25 (pace DAC)
                                   │
                                   └── MedHat GPIO33 (ECG in, ADC1)
```

---

## 5. Wiring diagram (text)

```
                 Human ESP32
                +-------------+
  SW1 --------- | 33      23  | -- R6 -- U2 green
  R4 (ECG) ---- | 25      22  | <------- MedHat GPIO18 (pace V)
  U4 -- R8 ---- | 26      21  | <------- MedHat GPIO19 (pace A)
  U3 -- R7 ---- | 27      19  | -------- servo2 signal
  MedHat 16 <-- | 14      18  | -------- servo1 signal
  U5 -- R9 ---- | 13      17  | -------- SW4
  +5V --------- | 5V      16  | -------- SW3
                |          4  | -------- SW2
                |        GND  | -------- GND
                +-------------+
```

---

## 6. Free pins on this board

32, 34, 35, 36 (VP), 39 (VN), 5, 12, 15, 2, 0. GPIO34, 35, 36, 39 are input only. GPIO0, 2, 5, 12 and 15 are strapping pins.

---

## 7. Notes

- The schematic has **no pots on the Human board**. The firmware therefore does not read GPIO34 / 35 / 32: mode 0 runs at a fixed 72 bpm and modes 1 to 3 use resting vitals (D about 0). Set `HUMAN_HAS_POTS true` only if you wire pots back on those pins.
- GPIO 25, 26, 27, 4, 13, 14 are ADC2, which is fine: they are only used as digital pins or DAC here.
- Never feed more than 3.3 V into any GPIO. Always share GND between the two boards.
- Educational simulation only, not a medical device.
