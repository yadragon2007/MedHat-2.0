// ===================== Mode 4: Complete heart block (3rd degree AV block) =====================
// Button 4, red LED 3.
// Matches the case study (mode4-ecg/CaseStudy_Complete_Heart_block.pdf, Akbarzadeh et al. 2015):
//   * Episodes of complete heart block with bradycardia (the patient was dizzy).
//   * No AV conduction at all: the sinus P waves and the ventricle beat independently.
//   * The ventricle is driven by a junctional escape rhythm, so the QRS complexes are
//     NARROW and all look the same (Fig. 1: "narrow and similar QRS complexes ... intrinsic").
//   * Dissociated P waves march through the strip and land anywhere, also inside the
//     ST-T segment (Fig. 1, after R3, R7, R11, R15) or hidden in the QRS.
// Atrium: sinus rate from the pot. Ventricle: fixed junctional escape at 45 BPM.
// (The case's own strip is recorded after the pacemaker went in, where the junctional
//  rhythm is accelerated to ~100 BPM. Before the implant it was slow, which is what the
//  Human shows, because this is the heart with no pacemaker.)
// A pacemaker for this case (DDD, lower rate 60) should pace the ventricle after each P.

const int HB_ESCAPE_BPM = 45;                         // junctional escape, bradycardic
const unsigned long HB_V_PERIOD = 60000UL / HB_ESCAPE_BPM;
const float HB_QTC_MS = 430.0f;

const unsigned long HB_A_MOVE = 90;                   // each way -> 180 ms contraction
const unsigned long HB_V_MOVE = 125;                  // each way -> 250 ms contraction

bool hbInitialized = false;

// Shared with the ECG task (core 0). The ECG is drawn from the SCHEDULED times
// (last and next beat of each chamber), not from when the servo got to move:
// while one servo is busy the other chamber's wave still appears exactly on time.
volatile bool hbHasAtrial = false, hbHasVentricle = false;
volatile unsigned long hbLastAtrial = 0, hbLastVentricle = 0;
volatile unsigned long hbNextAtrial = 0, hbNextVentricle = 0;

void heartBlockReset() {
  hbInitialized = false;
  hbHasAtrial = false;
  hbHasVentricle = false;
}

// ---- Servos ----
// Non-blocking: each servo's angle is computed from the time since its chamber's
// scheduled beat, the same times the ECG uses. So the atrium and the ventricle can
// move at the same moment and each one is exactly in step with its wave on the ECG
// (atrium with the P wave, ventricle with the QRS).

// Servo angle t ms after a contraction started: REST -> CONTRACT in moveMs, back in moveMs
int hbServoAngle(long t, unsigned long moveMs) {
  if (t < 0 || t >= (long)(2 * moveMs)) return SERVO_REST;
  if (t < (long)moveMs) return SERVO_REST + (SERVO_CONTRACT - SERVO_REST) * t / (long)moveMs;
  return SERVO_REST + (SERVO_CONTRACT - SERVO_REST) * (long)(2 * moveMs - t) / (long)moveMs;
}

void heartBlockHeart() {
  unsigned long now = millis();
  if (!hbInitialized) {
    hbInitialized = true;
    hbNextAtrial = now + 20;
    hbNextVentricle = now + HB_V_PERIOD / 2;
    hbLastAtrial = now - 5000;                        // "last" beats are long over:
    hbLastVentricle = now - 5000;                     // wait for the next ones
    hbHasAtrial = true;
    hbHasVentricle = true;
  }

  // Atrium: independent sinus rhythm set by the pot
  if ((long)(now - hbNextAtrial) >= 0) {
    hbLastAtrial = hbNextAtrial;                      // write "last" before "next" (ECG task reads both)
    hbNextAtrial = hbLastAtrial + 60000UL / selectBpm();
  }

  // Ventricle: independent junctional escape rhythm (no signal from the atrium)
  if ((long)(now - hbNextVentricle) >= 0) {
    hbLastVentricle = hbNextVentricle;
    hbNextVentricle = hbLastVentricle + HB_V_PERIOD;  // fixed rate, no drift
  }

  // Update both servos about 100 times a second
  static unsigned long lastWrite = 0;
  if (now - lastWrite < 10) return;
  lastWrite = now;
  atriumServo.write(hbServoAngle((long)(now - hbLastAtrial), HB_A_MOVE));
  ventricleServo.write(hbServoAngle((long)(now - hbLastVentricle), HB_V_MOVE));
}

// ---- ECG ----
// Normal small P waves at the sinus rate, narrow QRS + T at 45 BPM, no link between
// them: the PR interval keeps changing and P waves add on top of the QRS or T when
// they land there. More P waves than QRS complexes.
float heartBlockEcg() {
  static const uint16_t qt = (uint16_t)ecgQtMs(HB_QTC_MS, (float)HB_V_PERIOD);
  if (!hbHasAtrial || !hbHasVentricle) return ECG_BASELINE_LEVEL;
  unsigned long now = millis();
  unsigned long a = hbNextAtrial, v0 = hbNextVentricle;      // the main loop may be late
  unsigned long tA = ((long)(now - a) >= 0) ? a : hbLastAtrial;   // to move these on
  unsigned long tV = ((long)(now - v0) >= 0) ? v0 : hbLastVentricle;
  float v = ECG_BASELINE_LEVEL;
  v += ecgNormalP((float)(now - tA));
  v += ecgNarrowQrsT((float)(now - tV), qt);
  return constrain(v, 0.0f, 1.0f);
}
