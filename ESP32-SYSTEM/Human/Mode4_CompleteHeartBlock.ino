// ===================== Mode 4: Complete heart block =====================
// Button 4, red LED 3.
// Atrium and ventricle beat independently (no AV conduction).
// Atrium: rate from the pot. Ventricle: escape rhythm, fixed 40 BPM.
// A pacemaker set to this mode (VVI/DDD) should pace the ventricle at a safe rate.

const unsigned long HB_V_PERIOD = 60000UL / 40;  // 1500 ms
const unsigned long HB_A_MOVE = 90;              // each way -> 180 ms contraction
const unsigned long HB_V_MOVE = 125;             // each way -> 250 ms contraction

bool hbInitialized = false;
unsigned long hbNextAtrial = 0, hbNextVentricle = 0;

// Shared with the ECG task (core 0)
volatile bool hbHasAtrial = false, hbHasVentricle = false;
volatile unsigned long hbLastAtrial = 0, hbLastVentricle = 0;

void heartBlockReset() {
  hbInitialized = false;
  hbHasAtrial = false;
  hbHasVentricle = false;
}

// ---- Servos ----
void heartBlockHeart() {
  if (!hbInitialized) {
    hbInitialized = true;
    unsigned long now = millis();
    hbNextAtrial = now;
    hbNextVentricle = now + HB_V_PERIOD / 2;
  }

  // Atrium: independent rhythm set by the pot
  if ((long)(millis() - hbNextAtrial) >= 0) {
    int bpm = selectBpm();
    hbLastAtrial = millis();
    hbHasAtrial = true;
    hbNextAtrial = hbLastAtrial + 60000UL / bpm;
    servoBeat(atriumServo, HB_A_MOVE);
  }

  if (modeChanged) return;

  // Ventricle: independent escape rhythm (no signal from the atrium)
  if ((long)(millis() - hbNextVentricle) >= 0) {
    hbLastVentricle = millis();
    hbHasVentricle = true;
    hbNextVentricle += HB_V_PERIOD;  // fixed 40 BPM, no drift
    servoBeat(ventricleServo, HB_V_MOVE);
  }
}

// ---- ECG ----
// Drawn to match the 3rd degree AV block reference strip:
//   P waves: small and rounded, coming regularly at the atrial rate (pot),
//   QRS: sharp narrow upright complex (small Q dip, tall R spike, small S dip),
//   flat ST segment and a broad rounded T wave, at a slow regular 40 BPM.
//   The two rhythms are independent, so the PR interval keeps changing:
//   P waves march through the strip and sometimes land on the QRS or the T wave
//   (then they simply add on top). There are more P waves than QRS complexes.
// Same shape and voltage scale as Modes 2 and 3 (baseline 0.25 -> ~0.8 V, R peak ~2.8 V).

const float HB_ECG_BASELINE = 0.25f;

// One Gaussian bump, but exactly 0 outside +-4 sigma so the baseline stays flat
static inline float hbBump(float t, float amp, float center, float sigma) {
  float d = (t - center) / sigma;
  if (d < -4.0f || d > 4.0f) return 0.0f;
  return amp * expf(-0.5f * d * d);
}

// P wave. t = ms since the atrium started to contract (atrial servo takes 180 ms)
float hbPWave(float t) {
  return hbBump(t, 0.07f, 70.0f, 20.0f);          // ~80 ms wide, low and rounded
}

// QRS + T. t = ms since the ventricle started to contract
float hbQrsT(float t) {
  const float r = 30.0f;                          // R peak 30 ms after the ventricle starts
  float v = 0.0f;
  v += hbBump(t, -0.05f, r - 14.0f, 5.0f);        // Q: small dip
  v += hbBump(t,  0.60f, r,          7.0f);       // R: tall narrow spike
  v += hbBump(t, -0.12f, r + 14.0f, 5.0f);        // S: small dip back under the baseline
  v += hbBump(t,  0.15f, r + 260.0f, 50.0f);      // T: broad rounded hump after a flat ST
  return v;
}

float heartBlockEcg() {
  unsigned long now = millis();
  float v = HB_ECG_BASELINE;
  if (hbHasAtrial)    v += hbPWave((float)(now - hbLastAtrial));
  if (hbHasVentricle) v += hbQrsT((float)(now - hbLastVentricle));  // no link to the P waves
  return constrain(v, 0.0f, 1.0f);
}
