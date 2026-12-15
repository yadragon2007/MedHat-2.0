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
float sickSinusEcg() {
  unsigned long now = millis();
  float ecg = ECG_BASELINE;
  if (ssHasAtrial)    ecg += ecgPWave(now - ssLastAtrial);
  if (ssHasVentricle) ecg += ecgQrsT(now - ssLastVentricle);
  return ecgToLevel(ecg);
}
