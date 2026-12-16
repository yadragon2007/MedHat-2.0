// ===================== Mode 3: Mobitz II (2nd degree AV block) =====================
// Button 3, red LED 2.
// The atrium beats regularly (rate from the pot). The ventricle follows each
// atrial beat with a fixed delay, but every few beats the signal is blocked:
// the atrium contracts and the ventricle does not. On the ECG that is a P wave
// with no QRS after it.
// MB_CONDUCTED_BEATS = 2 -> 3:2 block (3 P waves, 2 QRS)
// MB_CONDUCTED_BEATS = 3 -> 4:3 block (4 P waves, 3 QRS)
// A pacemaker set to this mode (VVI/DDD) should pace the dropped ventricular beat.

const int MB_CONDUCTED_BEATS = 2;

const unsigned long MB_A_MOVE = 90;           // each way -> 180 ms atrial contraction
const unsigned long MB_V_MOVE = 125;          // each way -> 250 ms ventricular contraction

bool mbInitialized = false;
unsigned long mbNextAtrial = 0;
int mbConducted = 0;                          // conducted beats since the last dropped one

// Shared with the ECG task (core 0)
volatile bool mbHasAtrial = false, mbHasVentricle = false;
volatile unsigned long mbLastAtrial = 0, mbLastVentricle = 0;

void mobitzReset() {
  mbInitialized = false;
  mbHasAtrial = false;
  mbHasVentricle = false;
}

// ---- Servos ----
void mobitzHeart() {
  if (!mbInitialized) {
    mbInitialized = true;
    mbNextAtrial = millis();
    mbConducted = 0;
  }

  if ((long)(millis() - mbNextAtrial) < 0) return;  // wait for the next atrial beat

  int bpm = selectBpm();
  mbLastAtrial = millis();
  mbHasAtrial = true;
  mbNextAtrial = mbLastAtrial + 60000UL / bpm;
  servoBeat(atriumServo, MB_A_MOVE);
  if (modeChanged) return;

  if (mbConducted >= MB_CONDUCTED_BEATS) {          // blocked: P wave with no QRS
    mbConducted = 0;
    return;
  }
  mbConducted++;

  mbLastVentricle = millis();
  mbHasVentricle = true;
  servoBeat(ventricleServo, MB_V_MOVE);
}

// ---- ECG ----
// Drawn to match the Mobitz II reference strip:
//   conducted beat: small rounded P, short flat PR segment (the same every beat),
//   sharp narrow upright QRS (small Q dip, tall R spike, small S dip),
//   flat ST segment and a broad rounded T wave;
//   dropped beat: the P wave comes on time but nothing follows it, the line stays flat
//   until the next P. So the rhythm is irregular and there are more P waves than QRS.
// Same shape and voltage scale as Mode 2 (baseline 0.25 -> ~0.8 V, R peak ~2.8 V).

const float MB_ECG_BASELINE = 0.25f;

// One Gaussian bump, but exactly 0 outside +-4 sigma so the baseline stays flat
static inline float mbBump(float t, float amp, float center, float sigma) {
  float d = (t - center) / sigma;
  if (d < -4.0f || d > 4.0f) return 0.0f;
  return amp * expf(-0.5f * d * d);
}

// P wave. t = ms since the atrium started to contract (atrial servo takes 180 ms)
float mbPWave(float t) {
  return mbBump(t, 0.07f, 70.0f, 20.0f);          // ~80 ms wide, low and rounded
}

// QRS + T. t = ms since the ventricle started to contract
float mbQrsT(float t) {
  const float r = 30.0f;                          // R peak 30 ms after the ventricle starts
  float v = 0.0f;
  v += mbBump(t, -0.05f, r - 14.0f, 5.0f);        // Q: small dip
  v += mbBump(t,  0.60f, r,          7.0f);       // R: tall narrow spike
  v += mbBump(t, -0.12f, r + 14.0f, 5.0f);        // S: small dip back under the baseline
  v += mbBump(t,  0.15f, r + 240.0f, 45.0f);      // T: broad rounded hump after a flat ST
  return v;
}

float mobitzEcg() {
  unsigned long now = millis();
  float v = MB_ECG_BASELINE;
  if (mbHasAtrial)    v += mbPWave((float)(now - mbLastAtrial));
  if (mbHasVentricle) v += mbQrsT((float)(now - mbLastVentricle));  // stays 0 after a dropped beat
  return constrain(v, 0.0f, 1.0f);
}
