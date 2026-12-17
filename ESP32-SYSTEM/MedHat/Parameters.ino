// The 3 potentiometers, each turned into a real value inside a fixed range
// (ranges from pacemaker_vitals_parameters.md):
//   Pot 1  GPIO32  sweat        ->   0 .. 100  %
//   Pot 2  GPIO35  pressure     ->  70 .. 180  mmHg (systolic)
//   Pot 3  GPIO34  temperature  ->  35 .. 40.5 degC
// Sent to the website on their own event:
//   event "vitals", payload: {"t":<ms>,"sweat":<%>,"pressure":<mmHg>,"temp":<degC>}

const float TEMP_MIN     = 35.0;
const float TEMP_MAX     = 40.5;
const float PRESSURE_MIN = 70.0;
const float PRESSURE_MAX = 180.0;
const float SWEAT_MIN    = 0.0;
const float SWEAT_MAX    = 100.0;

const int   POT_ADC_MAX  = 4095;   // 12-bit ADC
const int   POT_SAMPLES  = 8;      // readings averaged per call, cuts ADC noise
const float POT_SMOOTH   = 0.2;    // 0..1, smaller = smoother but slower to follow the knob

const unsigned long VITALS_MS = 200;  // 5 "vitals" events per second

int readPotRaw(int pin) {
  long sum = 0;
  // One pot at a time, with the ADC locked so the ECG sampling task never reads in the middle
  xSemaphoreTake(adcMutex, portMAX_DELAY);
  for (int i = 0; i < POT_SAMPLES; i++) sum += analogRead(pin);
  xSemaphoreGive(adcMutex);
  return sum / POT_SAMPLES;
}

float potToRange(int raw, float minVal, float maxVal) {
  raw = constrain(raw, 0, POT_ADC_MAX);
  return minVal + (maxVal - minVal) * raw / (float)POT_ADC_MAX;
}

// Moves part of the way toward the new reading each call. NAN state = no value yet.
float smoothValue(float &state, float newValue) {
  if (isnan(state)) state = newValue;
  else              state += POT_SMOOTH * (newValue - state);
  return state;
}

float readTemperature() {
  static float value = NAN;
  return smoothValue(value, potToRange(readPotRaw(tempPot), TEMP_MIN, TEMP_MAX));
}

float readPressure() {
  static float value = NAN;
  return smoothValue(value, potToRange(readPotRaw(pressurePot), PRESSURE_MIN, PRESSURE_MAX));
}

float readSweat() {
  static float value = NAN;
  return smoothValue(value, potToRange(readPotRaw(sweatPot), SWEAT_MIN, SWEAT_MAX));
}

void vitalsUpdate() {
  static unsigned long lastSend = 0;
  if (millis() - lastSend < VITALS_MS) return;
  lastSend = millis();

  float sweat    = readSweat();
  float pressure = readPressure();
  float temp     = readTemperature();
  vitalSweat    = sweat;      // shared with the pacemaker rate response (see MedHat.ino)
  vitalPressure = pressure;
  vitalTemp     = temp;

  char msg[120];
  int len = snprintf(msg, sizeof(msg),
                     "[\"vitals\",{\"t\":%lu,\"sweat\":%.0f,\"pressure\":%.0f,\"temp\":%.1f}]",
                     millis(), sweat, pressure, temp);
  if (socketOnline()) socketIO.sendEVENT(msg, len);
}
