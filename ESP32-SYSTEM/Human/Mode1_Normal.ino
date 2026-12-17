// ===================== Mode 1: Normal sinus rhythm =====================
// Button 1, green LED.
// Atrium then ventricle on every beat. The pot sets the rate (40 .. 150 BPM),
// so turning it down slows the heart.
// The PR interval is a normal, fixed 160 ms at every rate (it used to stretch
// with the period, which looked like 1st degree AV block at slow rates):
//   atrium contracts for 160 ms, then the ventricle fills the rest of the beat.
// QT follows the rate (Bazett, QTc ~400 ms), like a real heart.

const unsigned long NORMAL_PR_MS = 160;       // P onset -> QRS onset
const unsigned long NORMAL_A_MOVE = NORMAL_PR_MS / 2;   // each way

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
  unsigned long vMove = (periodMs - NORMAL_PR_MS) / 2;  // ventricle fills the rest

  normalBpm = bpm;
  normalBeatStartUs = micros();   // ECG restarts in sync with the servos
  normalHasBeat = true;

  servoBeat(atriumServo, NORMAL_A_MOVE);
  if (modeChanged) return;
  servoBeat(ventricleServo, vMove);
}

// ---- ECG ----
// Normal PQRST for one beat. t = ms since the beat started, period = ms per beat.
//   P   ~100 ms wide, small and rounded, starts with the beat
//   PR  160 ms (P onset -> QRS onset), the same at every rate
//   QRS narrow (~80 ms): small Q, tall R, small S
//   T   rounded, its position follows QT = 400 ms x sqrt(RR in s)
float normalPqrst(float t, float period) {
  const float qrsOnset = (float)NORMAL_PR_MS;
  const float rPos = qrsOnset + 25.0f;                     // R peak
  float qt = 400.0f * sqrtf(period / 1000.0f);             // ms, from QRS onset
  float v = 0.25f;                                         // baseline (~0.8 V)
  v += ecgBump(t,  0.08f, 50.0f,         17.0f);           // P wave (atrial contraction)
  v += ecgBump(t, -0.06f, rPos - 15.0f,   6.0f);           // Q wave
  v += ecgBump(t,  0.60f, rPos,           8.0f);           // R wave (tall spike, ~2.8 V)
  v += ecgBump(t, -0.12f, rPos + 16.0f,   7.0f);           // S wave
  v += ecgBump(t,  0.15f, qrsOnset + qt - 90.0f, 40.0f);   // T wave (repolarization)
  return v;
}

float normalEcg() {
  if (!normalHasBeat) return 0.25f;                        // baseline until the first beat
  float period  = 60000.0f / (float)normalBpm;             // ms per beat
  float elapsed = (micros() - normalBeatStartUs) / 1000.0f;
  if (elapsed > period) elapsed = period;                  // sit on baseline until next beat
  return normalPqrst(elapsed, period);
}
