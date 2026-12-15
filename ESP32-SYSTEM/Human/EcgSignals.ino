// ---------- ECG on ecgSignalPin (GPIO25): DAC1, real analog 0-3.3 V ----------
// Shared by every mode. Each mode only has to return its ECG level from <mode>Ecg();
// this file writes it to the DAC from its own task (~1 kHz on core 0), so the
// waveform stays smooth however long the mode's servo code blocks.
//   Mode 1  normal          -> normalEcg()      (Mode1_Normal.ino)
//   Mode 2  sick sinus      -> sickSinusEcg()   (Mode2_SickSinus.ino)
//   Mode 3  Mobitz II       -> mobitzEcg()      (Mode3_MobitzII.ino)
//   Mode 4  heart block     -> heartBlockEcg()  (Mode4_CompleteHeartBlock.ino)
//   no mode selected        -> 0 V

const unsigned long ECG_PLOT_INTERVAL = 5;  // ms between Serial Plotter samples

// ---- Waveform helpers the mode files can use ----

// One Gaussian bump. t, center and sigma are in ms; amp is a fraction of 3.3 V
static inline float ecgBump(float t, float amp, float center, float sigma) {
  float d = (t - center) / sigma;
  return amp * expf(-0.5f * d * d);
}

// 0 -> 1 -> 0 over [start, end), otherwise 0
float ecgTriangle(unsigned long t, unsigned long start, unsigned long end) {
  if (t < start || t >= end) return 0.0f;
  float p = (float)(t - start) / (end - start);
  return p < 0.5f ? p * 2 : 2 - p * 2;
}

// ECG in ADC-style units (0..4095, baseline 2048) used by modes 2, 3 and 4.
const float ECG_BASELINE = 2048;

// P wave. t = ms since the atrium started to contract
float ecgPWave(unsigned long t) {
  return 260 * ecgTriangle(t, 70, 160);
}

// QRS + T wave. t = ms since the ventricle started to contract
float ecgQrsT(unsigned long t) {
  return -850 * ecgTriangle(t, 15, 80)     // QRS
         + 350 * ecgTriangle(t, 180, 330);  // T wave
}

// ADC-style units -> 0.0 .. 1.0 DAC level
float ecgToLevel(float ecg) {
  return constrain(ecg, 0.0f, 4095.0f) / 4095.0f;
}

// ---- Output ----

// ECG level 0.0 .. 1.0 of the mode that is running now
float ecgCurrentLevel() {
  switch (currentMode) {
    case MODE_NORMAL:      return normalEcg();
    case MODE_SICK_SINUS:  return sickSinusEcg();
    case MODE_MOBITZ_II:   return mobitzEcg();
    case MODE_HEART_BLOCK: return heartBlockEcg();
    default:               return 0.0f;    // no mode selected: flat 0 V
  }
}

void ecgWriteLevel(float level) {                        // level 0.0 .. 1.0 -> 0 .. 3.3 V
  if (level < 0.0f) level = 0.0f;
  if (level > 1.0f) level = 1.0f;
  dacWrite(ecgSignalPin, (uint8_t)(level * 255.0f));
}

// Runs on its own task so moveServo()'s blocking loops and delay() can't distort it
void ecgTask(void *param) {
  for (;;) {
    ecgWriteLevel(ecgCurrentLevel());
    vTaskDelay(1);                                       // ~1 kHz sampling
  }
}

// ECG sample for the Serial Plotter (0..4095). Called from loop() and moveServo().
void ecgPlotTick() {
  static unsigned long lastPlot = 0;
  if (currentMode == MODE_NONE) return;
  unsigned long now = millis();
  if (now - lastPlot < ECG_PLOT_INTERVAL) return;
  lastPlot = now;
  Serial.println((int)(ecgCurrentLevel() * 4095.0f));
}

// Call once from setup(). GPIO25 is DAC1: no PWM channel or RC filter needed.
void ecgSetup() {
  dacWrite(ecgSignalPin, 0);
  xTaskCreatePinnedToCore(ecgTask, "ecgTask", 4096, NULL, 1, NULL, 0);
}
