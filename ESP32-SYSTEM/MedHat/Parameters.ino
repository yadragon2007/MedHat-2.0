// ===================== Parameters (potentiometers) =====================
// Every function that reads a potentiometer lives here.
// Each pot gives 0..4095 (12-bit ADC) and is turned into a real value
// inside a fixed range, so the website always gets numbers that make sense.
//
//   Pot 1  GPIO34  sweat        ->   0 .. 100  %
//   Pot 2  GPIO35  pressure     ->  60 .. 200  mmHg (systolic)
//   Pot 3  GPIO32  temperature  ->  35 .. 42   degC
//
// The pins themselves are declared in MedHat.ino (sweatPot, pressurePot, tempPot).

// ---------- Ranges: edit these ----------
const float TEMP_MIN     = 35.0;   // degC
const float TEMP_MAX     = 42.0;
const float PRESSURE_MIN = 60.0;   // mmHg, systolic
const float PRESSURE_MAX = 200.0;
const float SWEAT_MIN    = 0.0;    // %
const float SWEAT_MAX    = 100.0;

// ---------- Reading settings ----------
const int   POT_ADC_MAX  = 4095;   // 12-bit ADC (analogReadResolution(12) in setup)
const int   POT_SAMPLES  = 8;      // readings averaged per call, cuts ADC noise
const float POT_SMOOTH   = 0.2;    // 0..1, smaller = smoother but slower to follow the knob

// Average a few raw readings of one pot: 0..4095
int readPotRaw(int pin) {
  long sum = 0;
  for (int i = 0; i < POT_SAMPLES; i++) sum += analogRead(pin);
  return sum / POT_SAMPLES;
}

// Map a raw 0..4095 reading onto [minVal, maxVal], clamped to the range
float potToRange(int raw, float minVal, float maxVal) {
  raw = constrain(raw, 0, POT_ADC_MAX);
  return minVal + (maxVal - minVal) * raw / (float)POT_ADC_MAX;
}

// Light smoothing: the value moves part of the way toward the new reading each call.
// 'state' keeps the last value per parameter; NAN means "no value yet".
float smoothValue(float &state, float newValue) {
  if (isnan(state)) state = newValue;
  else              state += POT_SMOOTH * (newValue - state);
  return state;
}

// ---------- One function per parameter ----------
float readTemperature() {             // 35.0 .. 42.0 degC
  static float value = NAN;
  return smoothValue(value, potToRange(readPotRaw(tempPot), TEMP_MIN, TEMP_MAX));
}

float readPressure() {                // 60 .. 200 mmHg
  static float value = NAN;
  return smoothValue(value, potToRange(readPotRaw(pressurePot), PRESSURE_MIN, PRESSURE_MAX));
}

float readSweat() {                   // 0 .. 100 %
  static float value = NAN;
  return smoothValue(value, potToRange(readPotRaw(sweatPot), SWEAT_MIN, SWEAT_MAX));
}
