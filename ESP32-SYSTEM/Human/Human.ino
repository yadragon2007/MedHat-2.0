// ===================== Human ESP32 (the patient) =====================
// Moves the servo heart model and outputs an analog ECG on GPIO25 (DAC).
//
// Code layout (one file per job, Arduino joins them into one sketch):
//   Human.ino                     pins, shared globals, setup(), loop()
//   HeartModeMenu.ino             buttons + LEDs, picks the mode, calls it
//   HeartMovement.ino             shared servo helpers (selectBpm, moveServo, servoBeat)
//   EcgSignals.ino                shared ECG task: writes the active mode's ECG to the DAC
//   Mode1_Normal.ino              Mode 1  Normal sinus rhythm
//   Mode2_SickSinus.ino           Mode 2  Sick sinus syndrome
//   Mode3_MobitzII.ino            Mode 3  Mobitz II (2nd degree AV block)
//   Mode4_CompleteHeartBlock.ino  Mode 4  Complete heart block
//   PacingInputs.ino              pacing pulses from the MedHat ESP32 on GPIO21 / GPIO22
//   Vitals.ino                    sweat / pressure / temperature pots -> demand index D
//   AtrialSense.ino               atrial sense pulse to the MedHat ESP32 on GPIO14 (modes 3 and 4)
//
// Every mode file has the same 3 functions (replace <mode> with the prefix):
//   <mode>Heart()  called again and again from loop(): moves the servos
//   <mode>Ecg()    called ~1000 times/s by the ECG task: returns the ECG level 0.0 .. 1.0
//   <mode>Reset()  called once when the user switches to another mode

#include <ESP32Servo.h>
Servo atriumServo;
Servo ventricleServo;

const int atriumServoPin = 18;      // servo1 signal (servo power +5V, GND)
const int ventricleServoPin = 19;   // servo2 signal (servo power +5V, GND)

// Servo angles shared by every mode (never more than 25 degrees)
const int SERVO_REST = 0;
const int SERVO_CONTRACT = 25;

// Pins follow the MedHat 2.5 schematic. Each LED has a 1K resistor to GND (HIGH = on).
const int GreenLED = 23;   // U2 (R6)
const int RedLED1 = 27;    // U3 (R7)
const int RedLED2 = 26;    // U4 (R8)
const int RedLED3 = 13;    // U5 (R9)
const int LEDs[4] = { GreenLED, RedLED1, RedLED2, RedLED3 };

// Buttons switch to GND (INPUT_PULLUP, pressed = LOW)
const int btn1 = 33;       // SW1
const int btn2 = 4;        // SW2
const int btn3 = 16;       // SW3
const int btn4 = 17;       // SW4
const int BTNs[4] = { btn1, btn2, btn3, btn4 };

// Mode numbers (button 1 = index 0 ... button 4 = index 3)
const int MODE_NONE = -1;
const int MODE_NORMAL = 0;         // button 1, green LED
const int MODE_SICK_SINUS = 1;     // button 2, red LED 1
const int MODE_MOBITZ_II = 2;      // button 3, red LED 2
const int MODE_HEART_BLOCK = 3;    // button 4, red LED 3

const int NUM_MODES = 4;
volatile int currentMode = MODE_NONE;  // volatile: also read by the ECG task on core 0
bool lastState[4] = { HIGH, HIGH, HIGH, HIGH };

const int ecgSignalPin = 25;         // DAC1 -> R4 10K -> summing node -> MedHat GPIO33

// The MedHat 2.5 schematic has NO pots on the Human board (R1..R3 are on the MedHat board),
// so GPIO34 / 35 / 32 are not connected here. With HUMAN_HAS_POTS false the Human uses fixed
// values instead of reading floating pins: HUMAN_FIXED_BPM for the rate of Mode 1 and
// resting vitals (see Vitals.ino) for modes 2, 3 and 4. Set it to true only if pots are
// wired to these pins again.
#define HUMAN_HAS_POTS false
const int HUMAN_FIXED_BPM = 72;
const int bpmPotentiometerPin = 34;   // only read when HUMAN_HAS_POTS is true
const int sweatPotPin = 34;          //   0 .. 100 %          (only when HUMAN_HAS_POTS)
const int pressurePotPin = 35;       //  70 .. 180 mmHg       (only when HUMAN_HAS_POTS)
const int tempPotPin = 32;           //  35.0 .. 40.5 degC    (only when HUMAN_HAS_POTS)

// Pacing pulses from the MedHat ESP32 (MedHat drives them, an 8 ms HIGH pulse = one paced beat)
const int paceAtrialInPin = 21;      // <- MedHat GPIO19: pace the atrium
const int paceVentInPin = 22;        // <- MedHat GPIO18: pace the ventricle

// "Atrial lead" to the MedHat ESP32 (AtrialSense.ino): a 4 ms HIGH pulse at the onset of every sinus
// P wave in Mode 3 and Mode 4, so the MedHat sees blocked P waves hidden in the T wave. LOW the rest of the time.
const int atrialSenseOutPin = 14;    // -> MedHat GPIO16

// State of one pace input line, sampled every 1 ms (PacingInputs.ino). Declared here so it
// exists before the prototypes Arduino generates.
struct PaceLine {
  int highRun;        // HIGH samples in the pulse so far
  int lowRun;         // LOW samples in a row
  bool tooLong;       // the line stayed HIGH > 30 ms: wait until it goes LOW
};

volatile bool modeChanged = false;  // set by pollButtons(), cleared by HeartMode()

// Declared here (not in EcgSignals.ino) so it exists before the prototypes Arduino generates.
// One sinus beat as the ECG task sees it (used by modes 2 and 3):
// a P wave at pMs and, only if it was conducted, a QRS + T at pMs + prMs.
struct EcgBeat {
  unsigned long pMs;     // millis() of the P wave onset (the scheduled time, not when the servo got to it)
  uint16_t prMs;         // P onset -> QRS onset
  uint16_t qtMs;         // QRS onset -> end of T
  bool conducted;        // false = blocked P wave, nothing follows it
  bool valid;
  uint8_t pace;          // ECG_PACE_NONE own beat, ECG_PACE_ATRIAL paced P, ECG_PACE_VENT paced QRS
};
const uint8_t ECG_PACE_NONE = 0;
const uint8_t ECG_PACE_ATRIAL = 1;     // the MedHat paced the atrium: paced P, then conducted QRS
const uint8_t ECG_PACE_VENT = 2;       // the MedHat paced the ventricle: wide QRS at pMs, no P

// One beat of one chamber in Mode 4 (complete heart block), as the ECG task sees it.
// Declared here for the same reason as EcgBeat.
struct HbBeat {
  unsigned long t;     // millis() of the P onset / QRS onset (the scheduled time)
  uint16_t qtMs;       // ventricle: QRS onset -> end of T
  uint8_t kind;        // atrium: 0 own P, 1 paced P. Ventricle: 0 own narrow QRS, 1 paced wide QRS
  bool valid;
};

// The 3 vitals pots as real values, plus the demand index D (filled in by Vitals.ino).
// Declared here for the same reason as EcgBeat.
struct Vitals {
  float sweat;      // %
  float pressure;   // mmHg systolic
  float temp;       // degC
  float demand;     // D = 0.5*sweat + 0.3*tempNorm + 0.2*lowBP, 0..1
};


void setup() {
  atriumServo.attach(atriumServoPin, 500, 2500);
  ventricleServo.attach(ventricleServoPin, 500, 2500);
  atriumServo.write(SERVO_REST);
  ventricleServo.write(SERVO_REST);

  for (int i = 0; i < NUM_MODES; i++) {
    pinMode(BTNs[i], INPUT_PULLUP);
    pinMode(LEDs[i], OUTPUT);
    digitalWrite(LEDs[i], LOW);
  }

  Serial.begin(115200);
  Serial.println("ESP32 Serial Monitor ready");

  analogReadResolution(12);
  randomSeed(esp_random());

  // ECG signal on the DAC (starts its own task)
  ecgSetup();

  // Pacing inputs from the MedHat ESP32 (interrupts)
  pacingInputsSetup();

  // Atrial sense pulses to the MedHat ESP32 (starts LOW)
  atrialSenseSetup();
}

void loop() {
  HeartMode();
}
