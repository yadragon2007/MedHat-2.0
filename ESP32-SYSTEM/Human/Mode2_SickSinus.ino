// ===================== Mode 2: Sick sinus syndrome =====================
// Button 2, red LED 1.
// The sinus node is slow (35 .. 45 BPM, a bit irregular) and every 8 .. 10 beats
// it stops: about 3 s with no beat at all. During the pause the servos stay at
// rest and the ECG is a flat line. Every beat that happens is conducted normally
// (P wave, then QRS + T).
// A pacemaker set to this mode (AAI) should fill the pauses.

const int SS_MIN_BPM = 35;
const int SS_MAX_BPM = 45;
const unsigned long SS_PAUSE_MS = 3000;       // time from the last beat to the next one
const int SS_MIN_BEATS_BEFORE_PAUSE = 8;
const int SS_MAX_BEATS_BEFORE_PAUSE = 10;

const unsigned long SS_A_MOVE = 90;           // each way -> 180 ms atrial contraction
const unsigned long SS_V_MOVE = 125;          // each way -> 250 ms ventricular contraction

bool ssInitialized = false;
unsigned long ssNextBeat = 0;
int ssBeatsLeft = 0;                          // beats until the next pause

// Shared with the ECG task (core 0)
volatile bool ssHasAtrial = false, ssHasVentricle = false;
volatile unsigned long ssLastAtrial = 0, ssLastVentricle = 0;

void sickSinusReset() {
  ssInitialized = false;
  ssHasAtrial = false;
  ssHasVentricle = false;
}

// ---- Servos ----
void sickSinusHeart() {
  if (!ssInitialized) {
    ssInitialized = true;
    ssNextBeat = millis();
    ssBeatsLeft = random(SS_MIN_BEATS_BEFORE_PAUSE, SS_MAX_BEATS_BEFORE_PAUSE + 1);
  }

  if ((long)(millis() - ssNextBeat) < 0) return;  // waiting (normal gap or sinus pause)

  // Schedule the next beat before moving, so the rate does not drift
  unsigned long start = millis();
  int bpm = random(SS_MIN_BPM, SS_MAX_BPM + 1);
  ssNextBeat = start + 60000UL / bpm;

  ssBeatsLeft--;
  if (ssBeatsLeft <= 0) {                         // sinus pause after this beat
    ssNextBeat = start + SS_PAUSE_MS;
    ssBeatsLeft = random(SS_MIN_BEATS_BEFORE_PAUSE, SS_MAX_BEATS_BEFORE_PAUSE + 1);
  }

  // Atrium, then the ventricle follows (normal AV conduction)
  ssLastAtrial = start;
  ssHasAtrial = true;
  servoBeat(atriumServo, SS_A_MOVE);
  if (modeChanged) return;

  ssLastVentricle = millis();
  ssHasVentricle = true;
  servoBeat(ventricleServo, SS_V_MOVE);
}

// ---- ECG ----
// Drawn to match a real sinus arrest / sinus exit block strip:
//   small rounded P wave, then a short flat PR segment,
//   a sharp narrow upright QRS (small Q dip, tall R spike, small S dip),
//   a flat ST segment and a broad rounded T wave,
//   then a dead flat baseline until the next beat (and during the pause: no P, no QRS).
// Same voltage scale as Mode 1 (baseline 0.25 -> ~0.8 V, R peak ~2.8 V).

const float SS_ECG_BASELINE = 0.25f;

// One Gaussian bump, but exactly 0 outside +-4 sigma so the baseline stays flat
static inline float ssBump(float t, float amp, float center, float sigma) {
  float d = (t - center) / sigma;
  if (d < -4.0f || d > 4.0f) return 0.0f;
  return amp * expf(-0.5f * d * d);
}

// P wave. t = ms since the atrium started to contract (atrial servo takes 180 ms)
float ssPWave(float t) {
  return ssBump(t, 0.07f, 70.0f, 20.0f);          // ~80 ms wide, low and rounded
}

// QRS + T. t = ms since the ventricle started to contract
float ssQrsT(float t) {
  const float r = 30.0f;                          // R peak 30 ms after the ventricle starts
  float v = 0.0f;
  v += ssBump(t, -0.05f, r - 14.0f, 5.0f);        // Q: small dip
  v += ssBump(t,  0.60f, r,          7.0f);       // R: tall narrow spike
  v += ssBump(t, -0.12f, r + 14.0f, 5.0f);        // S: small dip back under the baseline
  v += ssBump(t,  0.13f, r + 260.0f, 45.0f);      // T: broad rounded hump after a flat ST
  return v;
}

float sickSinusEcg() {
  unsigned long now = millis();
  float v = SS_ECG_BASELINE;
  if (ssHasAtrial)    v += ssPWave((float)(now - ssLastAtrial));
  if (ssHasVentricle) v += ssQrsT((float)(now - ssLastVentricle));
  return constrain(v, 0.0f, 1.0f);
}
