// ===================== Mode 4: Complete heart block (3rd degree AV block) =====================
// Button 4, red LED 3. Website "Mode 3", MedHat case 3 (Mode3_CompleteHeartBlock.ino).
// Case study: mode4-ecg/CaseStudy_Complete_Heart_block.pdf
// (Akbarzadeh MA et al. Pseudofusion in a dual chamber pacemaker. J Arrhythm 2015):
// 57-year-old woman, dizziness from complete heart block and bradycardia, narrow (junctional)
// QRS complexes, dual chamber pacemaker in DDDR (lower rate 60, sensed AV 150 ms, paced AV 180 ms).
//
// Kept SIMPLE on purpose (like Mode3_MobitzII.ino), one fixed, easy to read rhythm:
//   1. Atria: sinus P waves at a FIXED 70 BPM (P every 857 ms). The pots do not change it.
//   2. NO P wave ever reaches the ventricle (complete block): the P waves never make a QRS.
//   3. Ventricle: its own junctional ESCAPE rhythm, narrow QRS, FIXED 40 BPM (every 1500 ms).
//      Without the pacemaker: P P (P) QRS ... at their own rates, the PR changes every beat
//      (AV dissociation), more P waves than QRS complexes, P waves can land on the T wave.
//   4. Every ventricular beat (escape or paced) restarts the escape timer. So while the MedHat
//      paces at 70, the escape never comes (1500 ms is never reached): normal escape behaviour.
//
// When the ventricle moves (ventricle servo) - ONLY on a real ventricular beat:
//   * its own escape QRS, or
//   * a ventricular pace (GPIO22) that CAPTURES: the ventricle is not refractory
//     (300 ms or more after its last beat). A pace inside those 300 ms does nothing:
//     no QRS, no servo (logged as IGNORED). The MedHat never sends one there on purpose.
//   A P wave (own or paced) moves only the atrium servo.
//
// ECG of a paced beat: the MedHat adds its thin spike on the shared ECG line (summing node). Here
// we draw the captured beat right after it as a narrow, tall R and an upright T, with NO dip below
// the baseline (no Q, no S, no inverted T): after the spike the line only goes up, then back to
// the baseline. (The old wide paced QRS with a deep S and an inverted T looked like a downward
// swing caused by the pulse.)
//
// Pacing inputs (PacingInputs.ino, 1 ms timer sampling):
//   * Ventricular pace (GPIO22): rules above. The green LED blinks on every V pulse (wiring check).
//   * Atrial pace (GPIO21): captures if the atrium is not refractory (300 ms) -> paced P + atrium
//     servo, and the sinus node starts over from it. Never conducted (complete block).
//     Only happens when the MedHat's DDDR sensor rate goes above 70 (sweat, fever, low BP).
//   * Atrial sense output (GPIO14 -> MedHat GPIO16, AtrialSense.ino): 4 ms pulse at the onset of
//     every SINUS P wave, sent by a hardware timer so it is on time even while the loop is busy.
//
// Serial (115200), one line per event, to compare with the website strip:
//   [hb] 123456 P            sinus P wave          [hb] 123456 P (atrial pace)
//   [hb] 123456 ESCAPE QRS   her own narrow QRS    [hb] 123456 V pace CAPTURED / IGNORED (why)
// and every 5 s: [chb] sinus 70 BPM, escape 40 BPM, last ventricular beats: VVVVVEVV ...
//   (V = paced beat that captured, E = her own escape QRS, x = pace that did not capture)

const float HB_SINUS_BPM = 70.0f;                     // P wave rate, fixed
const float HB_ESCAPE_BPM = 40.0f;                    // junctional escape, fixed
const unsigned long HB_P_PERIOD = (unsigned long)(60000.0f / HB_SINUS_BPM + 0.5f);   //  857 ms
const unsigned long HB_J_PERIOD = (unsigned long)(60000.0f / HB_ESCAPE_BPM + 0.5f);  // 1500 ms
const float HB_QTC_MS = 430.0f;
const unsigned long HB_A_REFRACTORY_MS = 300;
const unsigned long HB_V_REFRACTORY_MS = 300;
const unsigned long HB_CROSSTALK_MS = 40;             // "A pace" this close to a V pace = the V pulse leaking onto GPIO21

const unsigned long HB_A_MOVE = 70;                   // each way -> 140 ms atrial contraction
const unsigned long HB_V_MOVE = 125;                  // each way -> 250 ms ventricular contraction

const bool HB_LOG = true;                             // [chb] summary every 5 s
const bool HB_LOG_EVENTS = true;                      // [hb] one line per event

// Rhythm state (main loop only)
bool hbInitialized = false;
unsigned long hbNextSinus = 0;                        // scheduled millis() of the next sinus P
unsigned long hbNextEscape = 0;                       // scheduled millis() of the next escape QRS
unsigned long hbLastAtrial = 0, hbLastVentricle = 0;  // last beat of each chamber (own or paced)
uint32_t hbCapturedV = 0, hbIgnoredV = 0, hbCapturedA = 0, hbEscapes = 0;
char hbLastV[17] = "";                                // last ventricular events for the log

// Shared with the ECG task (core 0): the last 2 beats of each chamber.
// A slot is marked invalid while it is rewritten, so the other core never reads half a beat.
// struct HbBeat is declared in Human.ino (before the prototypes Arduino generates).
volatile HbBeat hbA[2] = { { 0, 0, 0, false }, { 0, 0, 0, false } };
volatile HbBeat hbV[2] = { { 0, 0, 0, false }, { 0, 0, 0, false } };
volatile uint8_t hbANewest = 0, hbVNewest = 0;

void hbPushBeat(volatile HbBeat *slots, volatile uint8_t &newest, unsigned long t, uint16_t qt, uint8_t kind) {
  uint8_t i = newest ^ 1;                             // overwrite the older slot
  slots[i].valid = false;
  slots[i].t = t;
  slots[i].qtMs = qt;
  slots[i].kind = kind;
  slots[i].valid = true;
  newest = i;
}

void hbLogV(char c) {
  size_t n = strlen(hbLastV);
  if (n >= 16) { memmove(hbLastV, hbLastV + 1, 15); n = 15; }
  hbLastV[n] = c;
  hbLastV[n + 1] = 0;
}

void heartBlockReset() {
  hbInitialized = false;
  for (int i = 0; i < 2; i++) {
    hbA[i].valid = false;
    hbV[i].valid = false;
  }
  hbLastV[0] = 0;
  clearPacingInputs();
}

// ---- Beats ----
void hbAtrialBeat(unsigned long t, bool paced) {
  hbLastAtrial = t;
  hbPushBeat(hbA, hbANewest, t, 0, paced ? 1 : 0);
  hbNextSinus = t + HB_P_PERIOD;                      // a paced P resets the sinus node too
  atrialSensePulseAt(hbNextSinus);                    // MedHat's "atrial lead": exactly at the next sinus P
  if (HB_LOG_EVENTS) Serial.printf("[hb] %lu P%s\n", t, paced ? " (atrial pace)" : "");
}

void hbVentricularBeat(unsigned long t, bool paced) {
  unsigned long rr = t - hbLastVentricle;
  float qt = ecgQtMs(HB_QTC_MS, (float)constrain(rr, 300UL, 2000UL));
  hbLastVentricle = t;
  hbPushBeat(hbV, hbVNewest, t, (uint16_t)qt, paced ? 1 : 0);
  hbNextEscape = t + HB_J_PERIOD;                     // every ventricular beat restarts the escape timer
  hbLogV(paced ? 'V' : 'E');
}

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
    clearPacingInputs();
    hbLastAtrial = now - 5000;                        // "last" beats are long over
    hbLastVentricle = now - 5000;
    hbNextSinus = now + 20;
    hbNextEscape = now + 600;                         // first escape QRS a bit after the first P: dissociated
    atrialSensePulseAt(hbNextSinus);
  }

  vitalsUpdate();                                     // keep the pot values fresh (website vitals)
  pacingInputsDebug();                                // "[pace] ..." line every 5 s (PacingInputs.ino)

  // Wiring check: the green LED flashes on every ventricular pulse that reaches GPIO22
  static uint32_t seenV = 0;
  static unsigned long ledOffAt = 0;
  if (ventPaceCount() != seenV) {
    seenV = ventPaceCount();
    digitalWrite(GreenLED, HIGH);
    ledOffAt = now + 80;
  } else if (ledOffAt && (long)(now - ledOffAt) >= 0) {
    digitalWrite(GreenLED, LOW);
    ledOffAt = 0;
  }

  // Handle whatever is due, oldest first (sinus P, escape QRS, atrial pace, ventricular pace)
  for (int guard = 0; guard < 6; guard++) {
    unsigned long tA = 0, tV = 0;
    bool paceA = peekAtrialPace(tA);
    bool paceV = peekVentricularPace(tV);
    bool sinusDue = (long)(now - hbNextSinus) >= 0;
    bool escapeDue = (long)(now - hbNextEscape) >= 0;
    int pick = -1;                                    // 0 sinus, 1 escape, 2 A pace, 3 V pace
    unsigned long best = 0;
    if (sinusDue)                                    { pick = 0; best = hbNextSinus; }
    if (escapeDue && (pick < 0 || (long)(hbNextEscape - best) < 0)) { pick = 1; best = hbNextEscape; }
    if (paceA && (pick < 0 || (long)(tA - best) < 0)) { pick = 2; best = tA; }
    if (paceV && (pick < 0 || (long)(tV - best) < 0)) { pick = 3; best = tV; }
    if (pick < 0) break;

    if (pick == 0) {                                  // own sinus P (its sense pulse already went out)
      unsigned long t = hbNextSinus;
      if ((long)(now - t) > 200) t = now;             // fell far behind: restart from now, no burst
      hbAtrialBeat(t, false);
    } else if (pick == 1) {                           // own escape QRS
      unsigned long t = hbNextEscape;
      // Handled late (the loop was busy): the ECG draws a beat from its start time, so a QRS
      // published 20+ ms late would be partly over. Start it now.
      if ((long)(now - t) > 20) t = now;
      hbEscapes++;
      if (HB_LOG_EVENTS) Serial.printf("[hb] %lu ESCAPE QRS (no pace came for %lu ms)\n", t, HB_J_PERIOD);
      hbVentricularBeat(t, false);
    } else if (pick == 2) {                           // atrial pace
      clearAtrialPace();
      unsigned long lastV = lastVentPaceAt();
      if (ventPaceCount() > 0 && labs((long)(tA - lastV)) < (long)HB_CROSSTALK_MS) {
        if (HB_LOG_EVENTS) Serial.printf("[hb] %lu A pace IGNORED: %ld ms from a V pace (crosstalk?)\n", tA, (long)(tA - lastV));
      } else if ((long)(tA - hbLastAtrial) < (long)HB_A_REFRACTORY_MS) {
        if (HB_LOG_EVENTS) Serial.printf("[hb] %lu A pace IGNORED: %ld ms after the last P (refractory)\n", tA, (long)(tA - hbLastAtrial));
      } else {
        hbCapturedA++;
        hbAtrialBeat(tA, true);                       // paced P, sinus node starts over from it
      }
    } else {                                          // ventricular pace
      takeVentricularPace(tV);
      long since = (long)(tV - hbLastVentricle);
      if (since >= (long)HB_V_REFRACTORY_MS) {
        hbCapturedV++;
        if (HB_LOG_EVENTS) Serial.printf("[hb] %lu V pace CAPTURED: %ld ms after the last P\n", tV, (long)(tV - hbLastAtrial));
        hbVentricularBeat(tV, true);
      } else {
        hbIgnoredV++;                                 // refractory: no beat, no servo
        hbLogV('x');
        if (HB_LOG_EVENTS) Serial.printf("[hb] %lu V pace IGNORED: %ld ms after the last QRS (refractory)\n", tV, since);
      }
    }
  }

  // Summary every 5 s
  static unsigned long lastLog = 0;
  if (HB_LOG && now - lastLog >= 5000) {
    lastLog = now;
    Serial.printf("[chb] sinus %.0f BPM, escape %.0f BPM, V pace captured %lu / ignored %lu, escape QRS %lu, A pace captured %lu, last ventricular beats: %s\n",
                  HB_SINUS_BPM, HB_ESCAPE_BPM, (unsigned long)hbCapturedV, (unsigned long)hbIgnoredV,
                  (unsigned long)hbEscapes, (unsigned long)hbCapturedA, hbLastV);
  }

  // Update both servos about 100 times a second
  static unsigned long lastWrite = 0;
  if (now - lastWrite < 10) return;
  lastWrite = now;
  atriumServo.write(hbServoAngle((long)(now - hbLastAtrial), HB_A_MOVE));
  ventricleServo.write(hbServoAngle((long)(now - hbLastVentricle), HB_V_MOVE));
}

// ---- ECG ----
// P wave (own or paced, they look the same; an atrial pacing spike comes from the MedHat).
float hbP(float t) {
  return ecgFlatBump(t, 0.14f, 50.0f, 15.0f);
}

// Captured ventricular pace: the MedHat spike is at t = 0 on the shared ECG line. Then a narrow,
// tall R (peak 30 ms, over by ~60 ms) and an upright T. Nothing below the baseline: no Q, no S,
// no inverted T, so the spike is never followed by a downward swing.
float hbPacedQrsT(float t, float qtMs) {
  if (t < 0.0f) return 0.0f;
  float v = 0.0f;
  v += ecgFlatBump(t, 0.62f, 30.0f, 7.0f);               // R
  v += ecgFlatBump(t, 0.14f, qtMs - 110.0f, 40.0f);      // T (upright, same as her own beats)
  return v;
}

// Atria and ventricles are drawn separately and simply add up: a P lands anywhere,
// on the T wave or inside the QRS, with no link to it (that is the complete block).
float heartBlockEcg() {
  unsigned long now = millis();
  float v = ECG_BASELINE_LEVEL;
  for (int i = 0; i < 2; i++) {
    if (hbA[i].valid && (long)(now - hbA[i].t) >= 0) {
      v += hbP((float)(now - hbA[i].t));
    }
    if (hbV[i].valid && (long)(now - hbV[i].t) >= -10) {
      float t = (float)(long)(now - hbV[i].t);
      v += hbV[i].kind ? hbPacedQrsT(t, hbV[i].qtMs) : ecgNarrowQrsT(t, hbV[i].qtMs);
    }
  }
  return constrain(v, 0.0f, 1.0f);
}
