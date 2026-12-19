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
// false = no ECG numbers on Serial, so the [mb] / [mobitz] / [pace] debug lines are easy to read.
// Set back to true for the Serial Plotter.
const bool ECG_SERIAL_PLOT = false;

// ---- Waveform helpers the mode files can use ----

// One Gaussian bump. t, center and sigma are in ms; amp is a fraction of 3.3 V
static inline float ecgBump(float t, float amp, float center, float sigma) {
  float d = (t - center) / sigma;
  return amp * expf(-0.5f * d * d);
}

// Same bump, but exactly 0 outside +-4 sigma so the baseline between beats stays flat
static inline float ecgFlatBump(float t, float amp, float center, float sigma) {
  float d = (t - center) / sigma;
  if (d < -4.0f || d > 4.0f) return 0.0f;
  return amp * expf(-0.5f * d * d);
}

// All modes share one voltage scale: baseline 0.25 (~0.8 V), R peak ~0.85 (~2.8 V).
const float ECG_BASELINE_LEVEL = 0.25f;

// QT interval (ms, QRS onset -> end of T) for a given RR interval, Bazett: QT = QTc x sqrt(RR in s)
float ecgQtMs(float qtcMs, float rrMs) {
  float qt = qtcMs * sqrtf(rrMs / 1000.0f);
  return constrain(qt, 280.0f, 560.0f);
}

// Normal P wave (~100 ms, small and rounded). t = ms since P onset
float ecgNormalP(float t) {
  return ecgFlatBump(t, 0.08f, 50.0f, 15.0f);
}

// Narrow QRS + T (supraventricular / junctional beat). t = ms since QRS onset.
//   QRS ~80 ms: small Q dip, tall narrow R, small S dip; flat ST; broad rounded T ending at QT.
float ecgNarrowQrsT(float t, float qtMs) {
  if (t < -10.0f) return 0.0f;
  float v = 0.0f;
  v += ecgFlatBump(t, -0.05f, 10.0f, 5.0f);              // Q
  v += ecgFlatBump(t,  0.60f, 25.0f, 7.0f);              // R
  v += ecgFlatBump(t, -0.12f, 40.0f, 5.0f);              // S
  v += ecgFlatBump(t,  0.14f, qtMs - 110.0f, 40.0f);     // T (peak ~110 ms before the end of QT)
  return v;
}

// EcgBeat (one P wave + maybe a QRS) is declared in Human.ino so every file can use it.
// Start a new beat: the current one becomes the previous one (its T wave can
// still be running), then the new one is filled in. valid is cleared while the
// fields change so the ECG task on the other core never reads half a beat.
void ecgPublishPacedBeat(volatile EcgBeat &cur, volatile EcgBeat &prev,
                         unsigned long pMs, uint16_t prMs, uint16_t qtMs, bool conducted, uint8_t pace) {
  prev.valid = false;
  prev.pMs = cur.pMs;
  prev.prMs = cur.prMs;
  prev.qtMs = cur.qtMs;
  prev.conducted = cur.conducted;
  prev.pace = cur.pace;
  prev.valid = cur.valid;

  cur.valid = false;
  cur.pMs = pMs;
  cur.prMs = prMs;
  cur.qtMs = qtMs;
  cur.conducted = conducted;
  cur.pace = pace;
  cur.valid = true;
}

// Own (not paced) beat
void ecgPublishBeat(volatile EcgBeat &cur, volatile EcgBeat &prev,
                    unsigned long pMs, uint16_t prMs, uint16_t qtMs, bool conducted) {
  ecgPublishPacedBeat(cur, prev, pMs, prMs, qtMs, conducted, ECG_PACE_NONE);
}

// Wide QRS + T of a beat paced from the right ventricle (LBBB-like). t = ms since the pace.
// ONE broad deflection, about as tall as a normal R: a single peak ~50 ms after the spike, a slow
// slurred downstroke (no second peak: the old notched shape looked like two beats side by side
// on the board), a small S, QRS over at ~140 ms. Then a discordant (inverted) T.
// The thin pacing spike in front of it comes from the MedHat DAC, not from here.
float ecgPacedQrsT(float t, float qtMs) {
  if (t < 0.0f) return 0.0f;
  float v = 0.0f;
  v += ecgFlatBump(t,  0.56f,  48.0f, 17.0f);            // broad R, single peak
  v += ecgFlatBump(t,  0.22f,  88.0f, 16.0f);            // slurred downstroke (shoulder, not a second peak)
  v += ecgFlatBump(t, -0.10f, 128.0f, 10.0f);            // small S, QRS ends ~140 ms
  v += ecgFlatBump(t, -0.15f, qtMs - 110.0f, 45.0f);     // discordant T
  return v;
}

// Level contributed by one beat at time now (0 if it has not started / is over)
float ecgBeatLevel(const volatile EcgBeat &b, unsigned long now, float (*pWave)(float)) {
  if (!b.valid || (long)(now - b.pMs) < 0) return 0.0f;
  float t = (float)(now - b.pMs);
  float v = pWave(t);
  if (b.conducted) v += ecgNarrowQrsT(t - b.prMs, b.qtMs);
  return v;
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
  if (!ECG_SERIAL_PLOT || currentMode == MODE_NONE) return;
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
