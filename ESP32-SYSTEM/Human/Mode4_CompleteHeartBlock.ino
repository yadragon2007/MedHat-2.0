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
float heartBlockEcg() {
  unsigned long now = millis();
  float ecg = ECG_BASELINE;
  if (hbHasAtrial)    ecg += ecgPWave(now - hbLastAtrial);
  if (hbHasVentricle) ecg += ecgQrsT(now - hbLastVentricle);
  return ecgToLevel(ecg);
}
