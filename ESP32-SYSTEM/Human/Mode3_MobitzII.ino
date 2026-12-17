// ===================== Mode 3: Mobitz II (2nd degree AV block) =====================
// Button 3, red LED 2.
// Matches the case study (mode3-ecg/CaseStudy_Mobitz_type_II.pdf, Chemello et al. 2010):
//   * Intermittent Mobitz type II AV block on top of a 1st degree AV block, PR 250 ms.
//   * Figure 1: the first beat is a conducted sinus beat (long PR), then the baseline
//     is 2:1 conduction: every second P wave is blocked (P with no QRS after it).
//     On that strip the P rate is ~96 BPM, so the ventricle beats at ~48 BPM.
//   * Mobitz II, not Wenckebach: the PR stays 250 ms on every conducted beat,
//     before and after a dropped one. It never gets longer.
//   * Narrow QRS.
// The cycle repeats: a short run of 1:1 conduction, then a long run of 2:1 block.
// The pot sets the sinus (P wave) rate, limited to 60 .. 110 BPM so a conducted
// beat (PR + ventricle contraction) always fits before the next P.
// A pacemaker for this case (DDD, lower rate 60) should pace the dropped ventricular beats.

const int MB_CONDUCTED_RUN = 3;              // P waves conducted 1:1 in a row
const int MB_BLOCKED_RUN = 12;               // then this many P waves at 2:1 (6 blocked)
const int MB_MIN_BPM = 60;
const int MB_MAX_BPM = 110;

const uint16_t MB_PR_MS = 250;               // fixed PR, 1st degree AV block
const float MB_QTC_MS = 440.0f;

const unsigned long MB_A_MOVE = 90;          // each way -> 180 ms atrial contraction
const unsigned long MB_V_MOVE = 125;         // each way -> 250 ms ventricular contraction

// Rhythm state (main loop only)
bool mbInitialized = false;
unsigned long mbNextAtrial = 0;              // scheduled millis() of the next P wave
unsigned long mbLastConducted = 0;           // millis() of the last conducted P (for the RR -> QT)
int mbPos = 0;                               // position in the 1:1 + 2:1 cycle

// Shared with the ECG task (core 0): the current and the previous P wave
volatile EcgBeat mbBeat = { 0, 0, 0, false, false, ECG_PACE_NONE };
volatile EcgBeat mbPrevBeat = { 0, 0, 0, false, false, ECG_PACE_NONE };

void mobitzReset() {
  mbInitialized = false;
  mbBeat.valid = false;
  mbPrevBeat.valid = false;
}

// Is P wave number pos of the cycle conducted?
bool mbIsConducted(int pos) {
  if (pos < MB_CONDUCTED_RUN) return true;              // 1:1 run
  return ((pos - MB_CONDUCTED_RUN) % 2) == 1;           // 2:1: blocked, conducted, blocked, ...
}

// ---- Servos ----
void mobitzHeart() {
  if (!mbInitialized) {
    mbInitialized = true;
    mbNextAtrial = millis();
    mbLastConducted = mbNextAtrial - 60000UL / 96;
    mbPos = 0;
  }

  if ((long)(millis() - mbNextAtrial) < 0) return;  // wait for the next P wave

  int bpm = constrain(selectBpm(), MB_MIN_BPM, MB_MAX_BPM);
  unsigned long pAt = mbNextAtrial;
  bool conducted = mbIsConducted(mbPos);
  mbPos = (mbPos + 1) % (MB_CONDUCTED_RUN + MB_BLOCKED_RUN);

  unsigned long rr = pAt - mbLastConducted;
  if (conducted) mbLastConducted = pAt;
  ecgPublishBeat(mbBeat, mbPrevBeat, pAt, MB_PR_MS,
                 (uint16_t)ecgQtMs(MB_QTC_MS, (float)rr), conducted);
  mbNextAtrial = pAt + 60000UL / bpm;

  servoBeat(atriumServo, MB_A_MOVE);
  if (modeChanged || !conducted) return;           // blocked: P wave, no ventricular beat

  long wait = (long)(pAt + MB_PR_MS) - (long)millis();
  if (wait > 0) heartWait(wait);                   // rest of the 250 ms PR interval
  if (modeChanged) return;
  servoBeat(ventricleServo, MB_V_MOVE);
}

// ---- ECG ----
// Normal P wave on time every beat; narrow QRS + T only on conducted beats, always
// 250 ms after the P. A blocked P is a lone P wave (it can land on the end of the
// previous T wave, as on the case strip). There are more P waves than QRS complexes.
float mobitzEcg() {
  unsigned long now = millis();
  float v = ECG_BASELINE_LEVEL;
  v += ecgBeatLevel(mbPrevBeat, now, ecgNormalP);
  v += ecgBeatLevel(mbBeat, now, ecgNormalP);
  return constrain(v, 0.0f, 1.0f);
}
