// ===================== Mode 4: Complete heart block (3rd degree AV block) =====================
// Button 4, red LED 3. Website "Mode 3", MedHat case 3 (Mode3_CompleteHeartBlock.ino).
// Case study: mode4-ecg/CaseStudy_Complete_Heart_block.pdf
// (Akbarzadeh MA et al. Pseudofusion in a dual chamber pacemaker. J Arrhythm 2015).
//
// What the case gives:
//   * 57-year-old woman, dizziness from episodes of complete heart block and bradycardia.
//   * No AV conduction: the atria and the ventricles beat on their own, P waves have no link to QRS.
//   * Fig. 1: "narrow and similar QRS complexes ... intrinsic", "the baseline rhythm is therefore an
//     accelerated junctional rhythm", its rate close to the pacing rate (lower rate 60).
//     So spikes landed on her own QRS (pseudofusion), and the fix was lower rate 65.
//   * Some P waves sit in the ST-T segment (after R3, R7, R11, R15) or hide in the QRS.
//
// Project defaults (not numbers from the case):
//   * Junctional (escape) rhythm: narrow QRS at a FIXED 62 BPM. It never speeds up with demand,
//     never conducts, and is reset by every captured ventricular pace.
//   * Sinus (P waves): 58 BPM at rest (a little under the lower rate, so the pacemaker paces the
//     atrium at rest like in the case strip), + 50 BPM at D = 1 (healthy sinus node, like Mode 3).
//     No random jitter: steady P-P.
//   * Refractory: no capture within 300 ms of the last beat of the same chamber.
//
// Pacing inputs (PacingInputs.ino, 1 ms timer sampling, not edge interrupts):
//   * Ventricular pace (GPIO22): captures if the ventricle is not refractory -> wide paced QRS
//     (~160 ms, notched, inverted T) + ventricle servo, and the junctional timer starts over.
//     Inside 300 ms of her own QRS it does nothing: the spike sits on her QRS / ST (pseudofusion,
//     like the safety pace in the case's R2, R6, R10, R14). The green LED blinks on every V pulse.
//   * Atrial pace (GPIO21): captures if the atrium is not refractory -> paced P + atrium servo,
//     and the sinus node starts over from it. It never reaches the ventricle (complete block).
//   * Atrial sense output (GPIO14 -> MedHat GPIO16, AtrialSense.ino): 4 ms pulse at the onset of
//     every SINUS P wave, sent by a hardware timer so it is on time even while the loop is busy.
//
// Everything here is non-blocking: each chamber is a timer, both servos are driven from the time
// since their chamber's last beat, so the atrium and the ventricle can move at the same moment.

const float HB_SINUS_REST_BPM = 58.0f;                // P wave rate at D = 0
const float HB_SINUS_GAIN_BPM = 50.0f;                // + this at D = 1
const float HB_JUNCTION_BPM = 62.0f;                  // accelerated junctional escape, fixed
const unsigned long HB_J_PERIOD = (unsigned long)(60000.0f / HB_JUNCTION_BPM + 0.5f);   // 968 ms
const float HB_QTC_MS = 430.0f;
const unsigned long HB_A_REFRACTORY_MS = 300;
const unsigned long HB_V_REFRACTORY_MS = 300;

const unsigned long HB_A_MOVE = 90;                   // each way -> 180 ms contraction
const unsigned long HB_V_MOVE = 125;                  // each way -> 250 ms contraction

// Rhythm state (main loop only)
bool hbInitialized = false;
unsigned long hbNextSinus = 0;                        // scheduled millis() of the next sinus P
unsigned long hbNextJunction = 0;                     // scheduled millis() of the next junctional QRS
unsigned long hbLastAtrial = 0, hbLastVentricle = 0;  // last beat of each chamber (own or paced)
uint32_t hbCapturedV = 0, hbMissedV = 0, hbCapturedA = 0, hbOwnQrs = 0, hbLateQrs = 0;   // Serial diagnostics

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

void heartBlockReset() {
  hbInitialized = false;
  for (int i = 0; i < 2; i++) {
    hbA[i].valid = false;
    hbV[i].valid = false;
  }
  clearPacingInputs();
}

float hbSinusBpm(float d) {
  return constrain(HB_SINUS_REST_BPM + HB_SINUS_GAIN_BPM * d, 40.0f, 120.0f);
}

// ---- Beats ----
void hbAtrialBeat(unsigned long t, bool paced, float d) {
  hbLastAtrial = t;
  hbPushBeat(hbA, hbANewest, t, 0, paced ? 1 : 0);
  hbNextSinus = t + (unsigned long)(60000.0f / hbSinusBpm(d));
  atrialSensePulseAt(hbNextSinus);                    // MedHat's "atrial lead": exactly at the next sinus P
}

void hbVentricularBeat(unsigned long t, bool paced) {
  unsigned long rr = t - hbLastVentricle;
  float qt = ecgQtMs(HB_QTC_MS + (paced ? 40.0f : 0.0f), (float)constrain(rr, 300UL, 2000UL));
  hbLastVentricle = t;
  hbPushBeat(hbV, hbVNewest, t, (uint16_t)qt, paced ? 1 : 0);
  hbNextJunction = t + HB_J_PERIOD;                   // a captured pace resets the junctional focus too
}

// Servo angle t ms after a contraction started: REST -> CONTRACT in moveMs, back in moveMs
int hbServoAngle(long t, unsigned long moveMs) {
  if (t < 0 || t >= (long)(2 * moveMs)) return SERVO_REST;
  if (t < (long)moveMs) return SERVO_REST + (SERVO_CONTRACT - SERVO_REST) * t / (long)moveMs;
  return SERVO_REST + (SERVO_CONTRACT - SERVO_REST) * (long)(2 * moveMs - t) / (long)moveMs;
}

void heartBlockHeart() {
  unsigned long now = millis();
  float d = vitalsUpdate().demand;
  if (!hbInitialized) {
    hbInitialized = true;
    clearPacingInputs();
    hbLastAtrial = now - 5000;                        // "last" beats are long over
    hbLastVentricle = now - 5000;
    hbNextSinus = now + 20;
    hbNextJunction = now + HB_J_PERIOD / 2;           // QRS half a beat after the first P: dissociated from the start
    atrialSensePulseAt(hbNextSinus);
  }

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

  // Handle whatever is due, oldest first (sinus P, junctional QRS, atrial pace, ventricular pace)
  for (int guard = 0; guard < 6; guard++) {
    unsigned long tA = 0, tV = 0;
    bool paceA = peekAtrialPace(tA);
    bool paceV = peekVentricularPace(tV);
    bool sinusDue = (long)(now - hbNextSinus) >= 0;
    bool juncDue = (long)(now - hbNextJunction) >= 0;
    // pick the earliest event that has happened
    int pick = -1;                                    // 0 sinus, 1 junction, 2 A pace, 3 V pace
    unsigned long best = 0;
    if (sinusDue)                                    { pick = 0; best = hbNextSinus; }
    if (juncDue && (pick < 0 || (long)(hbNextJunction - best) < 0)) { pick = 1; best = hbNextJunction; }
    if (paceA && (pick < 0 || (long)(tA - best) < 0)) { pick = 2; best = tA; }
    if (paceV && (pick < 0 || (long)(tV - best) < 0)) { pick = 3; best = tV; }
    if (pick < 0) break;

    if (pick == 0) {                                  // own sinus P (its sense pulse already went out)
      unsigned long t = hbNextSinus;
      if ((long)(now - t) > 200) t = now;             // fell far behind: restart from now, no burst
      hbAtrialBeat(t, false, d);
    } else if (pick == 1) {                           // own junctional QRS
      unsigned long t = hbNextJunction;
      // Handled late (the loop was busy): the ECG draws a beat from its start time, so a QRS
      // published 40+ ms late would be already over and only its T wave would show. Start it now.
      if ((long)(now - t) > 20) { t = now; hbLateQrs++; }
      hbOwnQrs++;
      hbVentricularBeat(t, false);
    } else if (pick == 2) {                           // atrial pace
      clearAtrialPace();
      if ((long)(tA - hbLastAtrial) >= (long)HB_A_REFRACTORY_MS) {
        hbCapturedA++;
        hbAtrialBeat(tA, true, d);                    // paced P, sinus node starts over from it
      }
    } else {                                          // ventricular pace
      takeVentricularPace(tV);
      if ((long)(tV - hbLastVentricle) >= (long)HB_V_REFRACTORY_MS) {
        hbCapturedV++;
        hbVentricularBeat(tV, true);                  // wide paced beat
      } else {
        hbMissedV++;                                  // refractory: spike on her own QRS / ST, no beat
      }
    }
  }

  // Diagnostics every 5 s
  static unsigned long lastLog = 0;
  if (now - lastLog >= 5000) {
    lastLog = now;
    Serial.printf("[chb] sinus %.0f BPM, junction %.0f BPM, own QRS %lu (late %lu), V pace captured %lu / no capture %lu, A pace captured %lu\n",
                  hbSinusBpm(d), HB_JUNCTION_BPM, (unsigned long)hbOwnQrs, (unsigned long)hbLateQrs, (unsigned long)hbCapturedV,
                  (unsigned long)hbMissedV, (unsigned long)hbCapturedA);
  }

  // Update both servos about 100 times a second
  static unsigned long lastWrite = 0;
  if (now - lastWrite < 10) return;
  lastWrite = now;
  atriumServo.write(hbServoAngle((long)(now - hbLastAtrial), HB_A_MOVE));
  ventricleServo.write(hbServoAngle((long)(now - hbLastVentricle), HB_V_MOVE));
}

// ---- ECG ----
// P waves at the sinus (or paced) rate: amplitude 0.10 = ~0.22 mV on the website (normal is under
// 0.25 mV), still clearly seen when it lands on a T wave.
// Narrow QRS + T for junctional beats, wide notched QRS + inverted T for paced beats.
// Atria and ventricles are drawn separately and simply add up: a P lands anywhere,
// in the ST-T or inside the QRS, with no link to it.
float heartBlockEcg() {
  unsigned long now = millis();
  float v = ECG_BASELINE_LEVEL;
  for (int i = 0; i < 2; i++) {
    if (hbA[i].valid && (long)(now - hbA[i].t) >= 0) {
      v += ecgFlatBump((float)(now - hbA[i].t), 0.10f, 50.0f, 15.0f);
    }
    if (hbV[i].valid && (long)(now - hbV[i].t) >= -10) {
      float t = (float)(long)(now - hbV[i].t);
      v += hbV[i].kind ? ecgPacedQrsT(t, hbV[i].qtMs) : ecgNarrowQrsT(t, hbV[i].qtMs);
    }
  }
  return constrain(v, 0.0f, 1.0f);
}
