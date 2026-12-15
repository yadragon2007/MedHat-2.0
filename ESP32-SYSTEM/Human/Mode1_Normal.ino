// ===================== Mode 1: Normal sinus rhythm =====================
// Button 1, green LED.
// Atrium then ventricle on every beat. The pot sets the rate (40 .. 150 BPM),
// so turning it down slows the heart.
// One beat = atrium 2/8 of the period, ventricle 6/8 of the period.

// Shared with the ECG task (core 0)
volatile int normalBpm = 70;
volatile unsigned long normalBeatStartUs = 0;  // micros() when the current beat started
volatile bool normalHasBeat = false;

void normalReset() {
  normalHasBeat = false;
}

// ---- Servos ----
void normalHeart() {
  int bpm = selectBpm();
  unsigned long periodMs = 60000UL / bpm;

  normalBpm = bpm;
  normalBeatStartUs = micros();   // ECG restarts in sync with the servos
  normalHasBeat = true;

  moveServo(atriumServo, SERVO_REST, SERVO_CONTRACT, periodMs / 8);
  moveServo(atriumServo, SERVO_CONTRACT, SERVO_REST, periodMs / 8);
  moveServo(ventricleServo, SERVO_REST, SERVO_CONTRACT, periodMs / 8 * 3);
  moveServo(ventricleServo, SERVO_CONTRACT, SERVO_REST, periodMs / 8 * 3);
}

// ---- ECG ----
// Normal PQRST for one beat. t = ms since the beat started, period = ms per beat.
// The atrium moves during the first 2/8 of the beat, the ventricle from 2/8 to 8/8.
float normalPqrst(float t, float period) {
  float rPos = 0.25f * period;                             // R peak as the ventricle starts
  float v = 0.25f;                                         // baseline (~0.8 V)
  v += ecgBump(t,  0.08f, 0.06f * period, 18.0f);          // P wave (atrial contraction)
  v += ecgBump(t, -0.06f, rPos - 18.0f,   8.0f);           // Q wave
  v += ecgBump(t,  0.60f, rPos,           9.0f);           // R wave (tall spike, ~2.8 V)
  v += ecgBump(t, -0.12f, rPos + 18.0f,   9.0f);           // S wave
  v += ecgBump(t,  0.15f, 0.50f * period, 0.05f * period); // T wave (repolarization)
  return v;
}

float normalEcg() {
  if (!normalHasBeat) return 0.25f;                        // baseline until the first beat
  float period  = 60000.0f / (float)normalBpm;             // ms per beat
  float elapsed = (micros() - normalBeatStartUs) / 1000.0f;
  if (elapsed > period) elapsed = period;                  // sit on baseline until next beat
  return normalPqrst(elapsed, period);
}
