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
float mobitzEcg() {
  unsigned long now = millis();
  float ecg = ECG_BASELINE;
  if (mbHasAtrial)    ecg += ecgPWave(now - mbLastAtrial);
  if (mbHasVentricle) ecg += ecgQrsT(now - mbLastVentricle);
  return ecgToLevel(ecg);
}
