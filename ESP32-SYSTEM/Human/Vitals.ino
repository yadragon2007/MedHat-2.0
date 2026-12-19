// ---------- Vitals pots: temperature, sweat, blood pressure -> demand index D ----------
// NOTE: the MedHat 2.5 schematic has no pots on the Human board. Unless HUMAN_HAS_POTS
// (Human.ino) is true, fixed resting vitals are used instead of the pins below.
// The 3 pots on the Human ESP32 are a "virtual sensor" for how much cardiac output the
// body needs (see pacemaker_vitals_parameters.md). Same pot order as the MedHat board:
//   GPIO34  sweat        ->   0 .. 100  %      (sympathetic tone / exertion)
//   GPIO35  pressure     ->  70 .. 180  mmHg   (systolic)
//   GPIO32  temperature  ->  35.0 .. 40.5 degC
// Note: GPIO34 is also the rate pot of Mode 1 (normal) and the atrial rate of mode 4;
// each mode decides what the pot means. Modes 2 (sick sinus) and 3 (Mobitz II) use the vitals.
//
// Demand index, each part normalized 0..1:
//   D = 0.5 * sweat + 0.3 * tempNorm + 0.2 * lowBP
//   sweat    = sweat% / 100
//   tempNorm = 0 at 36.5 degC or less .. 1 at 39 degC or more
//   lowBP    = 0 at 110 mmHg or more  .. 1 at 80 mmHg or less (baroreflex; high BP adds nothing)

const float VIT_TEMP_MIN = 35.0f, VIT_TEMP_MAX = 40.5f;
const float VIT_SWEAT_MIN = 0.0f, VIT_SWEAT_MAX = 100.0f;
const float VIT_BP_MIN = 70.0f, VIT_BP_MAX = 180.0f;

const float VIT_TEMP_NORMAL = 36.5f, VIT_TEMP_HIGH = 39.0f;   // tempNorm 0 .. 1
const float VIT_BP_NORMAL = 110.0f, VIT_BP_LOW = 80.0f;       // lowBP 0 .. 1

const float VIT_W_SWEAT = 0.5f, VIT_W_TEMP = 0.3f, VIT_W_LOWBP = 0.2f;

const int VIT_SAMPLES = 8;                  // readings averaged per pot, cuts ADC noise
const float VIT_SMOOTH = 0.2f;              // 0..1, smaller = smoother but slower to follow the knob
const unsigned long VIT_READ_MS = 50;       // read the pots at most 20 times a second

// struct Vitals is declared in Human.ino (it must exist before the prototypes Arduino generates).
// Other files get the values from vitalsUpdate(), not from this global (it comes later in the sketch).
Vitals vitals = { 0.0f, 120.0f, 37.0f, 0.0f };
bool vitalsHaveValue = false;

float vitPotToRange(int pin, float minVal, float maxVal) {
  long sum = 0;
  for (int i = 0; i < VIT_SAMPLES; i++) sum += analogRead(pin);
  float raw = constrain(sum / (float)VIT_SAMPLES, 0.0f, 4095.0f);
  return minVal + (maxVal - minVal) * raw / 4095.0f;
}

// 0 at from, 1 at to (works both ways), clamped
float vitNorm(float x, float from, float to) {
  return constrain((x - from) / (to - from), 0.0f, 1.0f);
}

float vitDemand(const Vitals &v) {
  float sweatN = vitNorm(v.sweat, 0.0f, 100.0f);
  float tempN = vitNorm(v.temp, VIT_TEMP_NORMAL, VIT_TEMP_HIGH);
  float lowBp = vitNorm(v.pressure, VIT_BP_NORMAL, VIT_BP_LOW);
  return VIT_W_SWEAT * sweatN + VIT_W_TEMP * tempN + VIT_W_LOWBP * lowBp;
}

// Read the pots (rate limited, smoothed) and return the latest vitals + D
const Vitals &vitalsUpdate() {
  static unsigned long lastRead = 0;
  if (vitalsHaveValue && millis() - lastRead < VIT_READ_MS) return vitals;
  lastRead = millis();

#if HUMAN_HAS_POTS
  float sweat = vitPotToRange(sweatPotPin, VIT_SWEAT_MIN, VIT_SWEAT_MAX);
  float pressure = vitPotToRange(pressurePotPin, VIT_BP_MIN, VIT_BP_MAX);
  float temp = vitPotToRange(tempPotPin, VIT_TEMP_MIN, VIT_TEMP_MAX);
#else
  // MedHat 2.5 schematic: no pots on the Human board, use resting vitals (D close to 0)
  float sweat = 0.0f, pressure = 120.0f, temp = 37.0f;
#endif

  if (!vitalsHaveValue) {
    vitals.sweat = sweat;
    vitals.pressure = pressure;
    vitals.temp = temp;
    vitalsHaveValue = true;
  } else {
    vitals.sweat += VIT_SMOOTH * (sweat - vitals.sweat);
    vitals.pressure += VIT_SMOOTH * (pressure - vitals.pressure);
    vitals.temp += VIT_SMOOTH * (temp - vitals.temp);
  }
  vitals.demand = vitDemand(vitals);
  return vitals;
}
