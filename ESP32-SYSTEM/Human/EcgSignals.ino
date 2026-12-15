// ---------- ECG on ecgSignalPin (GPIO25): DAC1, real analog 0-3.3 V ----------
// Uses currentMode and ecgSignalPin, which are defined in the main file.
// The BPM comes from selectBpm() and reaches this file through ecgStartBeat().
// Every mode drives the DAC from ecgTask() below, so the waveform is sampled at
// ~1 kHz no matter how long the mode's servo code blocks.
//   mode 0  normal          -> ecgNormalSample()           (this file)
//   mode 1  low pressure    -> lbEcgLevel()                (lowHeartPressure.ino)
//   mode 2  V-fib           -> ecgVfibSample()             (this file)
//   mode 3  heart block     -> hbEcgLevel()                (CompleteHeartBlock.ino)
//   no mode selected        -> 0 V

volatile int  ecgBpm = 70;                         // BPM chosen by selectBpm()
volatile bool ecgBeatTrigger = false;              // set at the start of each servo beat

// One Gaussian bump. t, center and sigma are in ms; amp is a fraction of 3.3 V
static inline float ecgBump(float t, float amp, float center, float sigma) {
  float d = (t - center) / sigma;
  return amp * expf(-0.5f * d * d);
}

// Normal PQRST for one beat. t = ms since the beat started, period = ms per beat.
// Positions match normalHeartBeat(): the atrium moves during the first 2/8 of the
// beat, the ventricle contracts from 2/8 to 5/8.
float ecgNormalSample(float t, float period) {
  float rPos = 0.25f * period;                           // R peak as the ventricle starts
  float v = 0.25f;                                       // baseline (~0.8 V)
  v += ecgBump(t,  0.08f, 0.06f * period, 18.0f);        // P wave (atrial contraction)
  v += ecgBump(t, -0.06f, rPos - 18.0f,   8.0f);         // Q wave
  v += ecgBump(t,  0.60f, rPos,           9.0f);         // R wave (tall spike, ~2.8 V)
  v += ecgBump(t, -0.12f, rPos + 18.0f,   9.0f);         // S wave
  v += ecgBump(t,  0.15f, 0.50f * period, 0.05f * period); // T wave (repolarization)
  return v;
}

// Ventricular fibrillation: fast, irregular waves (~4-7 Hz) with no P, QRS or T.
// t = ms since the mode started. Returns 0.0 .. 1.0 around a 0.5 baseline.
float ecgVfibSample(float t) {
  float s = t / 1000.0f;
  float amp = 0.18f + 0.08f * sinf(2.0f * PI * 0.4f * s);   // amplitude slowly waxes and wanes
  float v = 0.5f;
  v += amp * sinf(2.0f * PI * 5.3f * s);
  v += 0.6f * amp * sinf(2.0f * PI * 6.9f * s + 1.3f);
  v += 0.4f * amp * sinf(2.0f * PI * 4.1f * s + 0.7f);
  return v;
}

void ecgWriteLevel(float level) {                        // level 0.0 .. 1.0 -> 0 .. 3.3 V
  if (level < 0.0f) level = 0.0f;
  if (level > 1.0f) level = 1.0f;
  dacWrite(ecgSignalPin, (uint8_t)(level * 255.0f));
}

// Runs on its own task so moveServo()'s blocking loops and delay() can't distort it
void ecgTask(void *param) {
  unsigned long beatStart = micros();
  unsigned long modeStart = micros();
  int lastMode = -2;
  for (;;) {
    int mode = currentMode;
    if (mode != lastMode) {                              // mode switched: restart the clocks
      lastMode = mode;
      modeStart = micros();
      beatStart = micros();
    }

    switch (mode) {
      case 0: {                                          // normal heartbeat
        if (ecgBeatTrigger) {
          ecgBeatTrigger = false;
          beatStart = micros();                          // restart in sync with the servos
        }
        float period  = 60000.0f / (float)ecgBpm;        // ms per beat
        float elapsed = (micros() - beatStart) / 1000.0f;
        if (elapsed > period) elapsed = period;          // sit on baseline until next beat
        ecgWriteLevel(ecgNormalSample(elapsed, period));
        break;
      }
      case 1: ecgWriteLevel(lbEcgLevel()); break;        // low blood pressure
      case 2: ecgWriteLevel(ecgVfibSample((micros() - modeStart) / 1000.0f)); break;
      case 3: ecgWriteLevel(hbEcgLevel()); break;        // complete heart block
      default: ecgWriteLevel(0.0f); break;               // no mode selected: flat 0 V
    }
    vTaskDelay(1);                                       // ~1 kHz sampling
  }
}

// Called from normalHeartBeat() right after selectBpm()
void ecgStartBeat(int bpm) {
  ecgBpm = bpm;
  ecgBeatTrigger = true;
}

// Call once from setup(). GPIO25 is DAC1: no PWM channel or RC filter needed.
void ecgSetup() {
  dacWrite(ecgSignalPin, 0);
  xTaskCreatePinnedToCore(ecgTask, "ecgTask", 4096, NULL, 1, NULL, 0);
}
