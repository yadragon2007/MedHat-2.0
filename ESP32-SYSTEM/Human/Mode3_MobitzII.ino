// ===================== Mode 3: Mobitz II (2nd degree AV block) =====================
// Button 3, red LED 2.
// Case study: mode3-ecg/CaseStudy_Mobitz_type_II.pdf (Chemello et al. 2010).
// Vitals: "Case 2: Mobitz II" in pacemaker_vitals_parameters.md.
//
// What stays from the case study (it is the same ECG at every demand level):
//   * 1st degree AV block underneath: PR 250 ms, the SAME on every conducted beat,
//     before and after a dropped one (Mobitz II, never Wenckebach).
//   * Narrow QRS on conducted beats.
//   * Some P waves are simply not conducted: a lone P wave with no QRS after it.
//
// What the vitals change (Vitals.ino; fixed resting values on the MedHat 2.5 Human board unless HUMAN_HAS_POTS;
// -> demand index D = 0.5*sweat + 0.3*tempNorm + 0.2*lowBP, 0..1):
//   1. The sinus node is healthy, so the atrial (P wave) rate follows D normally:
//        atrial BPM = 70 + 50 x D            (70 at rest .. 120 at D = 1)
//   2. The block is infranodal, so it gets worse as the rate rises:
//        D < 0.30          4:3  (every 4th P blocked)   rest
//        0.30 <= D < 0.60  3:2  (every 3rd P blocked)   moderate demand
//        D >= 0.60         2:1  (every 2nd P blocked)   high demand, = the case's baseline strip
//      Going back down needs D 0.05 lower (hysteresis), so the ratio doesn't flicker on a noisy pot.
//      The ratio only changes at the start of a new block cycle.
//   3. Because P waves are dropped, the ventricle never keeps up with the atrium:
//        ventricular BPM = atrial BPM x (N-1)/N
//        rest     D = 0    : 70 atrial, 4:3 -> 52.5 ventricular
//        low BP   BP 80    : D = 0.2 -> 80 atrial, 4:3 -> 60 ventricular
//        moderate D = 0.45 : 92.5 atrial, 3:2 -> ~62 ventricular
//        high     D = 0.8  : 110 atrial, 2:1 -> 55 ventricular
//        max      D = 1    : 120 atrial, 2:1 -> 60 ventricular
//      The ventricular rate stays ~50-60 whatever the body asks for: the pacemaker has to fill
//      the dropped beats.
//
// Pacing (the MedHat is his DDD pacemaker; in the case: lower rate 60, sensed AV 150 ms,
// paced AV 180 ms). Inputs from PacingInputs.ino:
//   * Ventricular pace (GPIO22): if it comes before the own QRS would start (more than 40 ms
//     before P + 250), it captures: wide paced QRS + ventricle servo, and the own conducted
//     QRS of that P does not come (the ventricle is refractory). On a BLOCKED P this restores
//     the dropped beat. If it comes within 40 ms of the own QRS or after it, it does nothing
//     (pseudofusion: the spike lands on a normal narrow QRS, as in the case's Figure 2).
//     No capture within 300 ms after the last QRS.
//   * Atrial pace (GPIO21): only happens if the sinus rate falls under the lower rate, which this
//     sinus node never does on its own (70+). If it comes, it is a paced P that resets the sinus
//     node and goes through the same block pattern and PR. No capture within 300 ms of a P.
//   * Atrial sense output (GPIO14 -> MedHat GPIO16, AtrialSense.ino): a 4 ms HIGH pulse at the onset
//     of every sinus P wave, conducted or blocked, so the MedHat can track P waves hidden in the T wave.

const float MB_REST_BPM = 70.0f;             // atrial rate at D = 0
const float MB_DEMAND_GAIN_BPM = 50.0f;      // + this at D = 1 (healthy sinus node)
const int MB_JITTER_BPM = 0;                 // +- BPM beat to beat (0: steady P-P, so the ECG is easy to read)
const float MB_MIN_BPM = 60.0f;
const float MB_MAX_BPM = 120.0f;             // a conducted beat (PR + ventricle) must fit before the next P

const float MB_D_TO_3_2 = 0.30f;             // D where 4:3 becomes 3:2
const float MB_D_TO_2_1 = 0.60f;             // D where 3:2 becomes 2:1
const float MB_D_HYST = 0.05f;

const uint16_t MB_PR_MS = 250;               // fixed PR, 1st degree AV block (case)
const float MB_QTC_MS = 440.0f;

// ECG drawing only (no effect on the servos): every P wave must stand on a flat baseline.
// The T wave of a beat is made to end at least this long before the next P wave starts, so a
// P (blocked or not) never hides in the T wave. Without this, at 2:1 the RR is two P-P long,
// Bazett gives a long QT and the blocked P landed right on the T peak: the strip looked like a
// normal rhythm with a slightly bigger T. Now it is P - flat gap (no QRS) - next P.
const float MB_T_GAP_MS = 30.0f;             // QT ends this long before the next P onset
const float MB_MIN_QT_MS = 220.0f;           // own narrow beat
const float MB_MIN_PACED_QT_MS = 300.0f;     // wide paced beat (its QRS alone is ~140 ms)

const unsigned long MB_FUSION_MS = 40;            // V pace this close before the own QRS: pseudofusion
const unsigned long MB_ATRIAL_REFRACTORY_MS = 300;
const unsigned long MB_VENT_REFRACTORY_MS = 300;

const unsigned long MB_A_MOVE = 90;          // each way -> 180 ms atrial contraction
const unsigned long MB_V_MOVE = 125;         // each way -> 250 ms ventricular contraction (less at high rates)

// Rhythm state (main loop only)
bool mbInitialized = false;
unsigned long mbNextAtrial = 0;              // scheduled millis() of the next sinus P wave
unsigned long mbLastAtrial = 0;              // last P wave, own or paced
unsigned long mbLastQrs = 0;                 // last ventricular beat, own or paced
unsigned long mbInterval = 857;              // P to P interval now (ms)
int mbRatio = 4;                             // N of N:(N-1) conduction: 4 = 4:3, 3 = 3:2, 2 = 2:1
int mbPos = 0;                               // P wave number in the cycle, 0 .. mbRatio-1 (the last is blocked)

// Shared with the ECG task (core 0): the current and the previous beat
volatile EcgBeat mbBeat = { 0, 0, 0, false, false, ECG_PACE_NONE };
volatile EcgBeat mbPrevBeat = { 0, 0, 0, false, false, ECG_PACE_NONE };

void mobitzReset() {
  mbInitialized = false;
  mbBeat.valid = false;
  mbPrevBeat.valid = false;
  clearPacingInputs();
}

// Block ratio for demand d, starting from the current one (hysteresis on the way down)
int mbRatioFor(float d, int cur) {
  if (d >= MB_D_TO_2_1) return 2;
  if (cur == 2 && d >= MB_D_TO_2_1 - MB_D_HYST) return 2;
  if (d >= MB_D_TO_3_2) return 3;
  if (cur <= 3 && d >= MB_D_TO_3_2 - MB_D_HYST) return 3;
  return 4;
}

// Atrial rate for demand d (BPM, with jitter)
float mbAtrialBpm(float d) {
  float bpm = MB_REST_BPM + MB_DEMAND_GAIN_BPM * d + random(-MB_JITTER_BPM, MB_JITTER_BPM + 1);
  return constrain(bpm, MB_MIN_BPM, MB_MAX_BPM);
}

// Ventricle servo time each way: shorter at high rates so it is back at rest before the next P
unsigned long mbVMove() {
  long room = ((long)mbInterval - (long)MB_PR_MS - 40) / 2;
  return (unsigned long)constrain(room, 80L, (long)MB_V_MOVE);
}

// QT to draw for a QRS that starts at qrsAt: Bazett, but short enough that the T wave is over
// before the next P wave (mbNextAtrial is already scheduled when a beat is published).
// Drawing only: the servo times are not touched.
float mbFitQt(float qt, unsigned long qrsAt, float minQt) {
  float room = (float)(long)(mbNextAtrial - qrsAt) - MB_T_GAP_MS;
  if (qt > room) qt = room;
  return qt < minQt ? minQt : qt;
}

// Wide paced QRS at t (the ventricle was paced)
void mbPacedVentricularBeat(unsigned long t) {
  unsigned long rr = t - mbLastQrs;
  mbBeat.conducted = false;                        // the P before it (if any) gets no own QRS now
  float qt = mbFitQt(ecgQtMs(MB_QTC_MS + 40.0f, (float)rr), t, MB_MIN_PACED_QT_MS);
  ecgPublishPacedBeat(mbBeat, mbPrevBeat, t, 0, (uint16_t)qt, false, ECG_PACE_VENT);
  mbLastQrs = t;
  servoBeat(ventricleServo, mbVMove());
}

// Ventricular pace waiting? Capture it if the ventricle is not refractory. true = it captured.
bool mbTakeVentPace() {
  unsigned long t;
  if (!takeVentricularPace(t)) return false;
  if ((long)(t - mbLastQrs) < (long)MB_VENT_REFRACTORY_MS) return false;   // no capture
  mbPacedVentricularBeat(t);
  return true;
}

// One P wave at pAt (own or paced). Conducted -> own narrow QRS at pAt + 250 ms,
// unless a ventricular pace gets there first.
void mbAtrialBeat(unsigned long pAt, bool paced) {
  if (mbPos == 0) mbRatio = mbRatioFor(vitalsUpdate().demand, mbRatio);   // new cycle
  bool conducted = mbPos < mbRatio - 1;            // the last P of the cycle is blocked
  mbPos = (mbPos + 1) % mbRatio;

  unsigned long qrsAt = pAt + MB_PR_MS;
  unsigned long rr = qrsAt - mbLastQrs;            // RR before this beat sets its QT
  float qt = mbFitQt(ecgQtMs(MB_QTC_MS, (float)rr), qrsAt, MB_MIN_QT_MS);
  ecgPublishPacedBeat(mbBeat, mbPrevBeat, pAt, MB_PR_MS, (uint16_t)qt, conducted,
                      paced ? ECG_PACE_ATRIAL : ECG_PACE_NONE);
  mbLastAtrial = pAt;

  servoBeat(atriumServo, MB_A_MOVE);               // 180 ms
  if (modeChanged || !conducted) return;           // blocked: P wave, no ventricular beat

  // Rest of the 250 ms PR. A ventricular pace that comes early enough captures instead.
  unsigned long t;
  while ((long)(millis() - qrsAt) < 0) {
    if (peekVentricularPace(t) && (long)(qrsAt - t) > (long)MB_FUSION_MS) {
      if (mbTakeVentPace()) return;                // paced QRS replaced the own one
    }
    pollButtons();
    if (modeChanged) return;
    ecgPlotTick();
    delay(1);
  }

  // Own narrow QRS. A pace that came this late (pseudofusion) or comes during it does nothing.
  if (peekVentricularPace(t)) takeVentricularPace(t);
  mbLastQrs = qrsAt;
  servoBeat(ventricleServo, mbVMove());
  if (peekVentricularPace(t) && (long)(t - qrsAt) < (long)MB_VENT_REFRACTORY_MS) takeVentricularPace(t);
}

// ---- Servos ----
void mobitzHeart() {
  if (!mbInitialized) {
    mbInitialized = true;
    float d = vitalsUpdate().demand;
    mbRatio = mbRatioFor(d, 4);
    mbPos = 0;
    mbInterval = (unsigned long)(60000.0f / mbAtrialBpm(d));
    mbNextAtrial = millis();
    atrialSensePulseAt(mbNextAtrial);              // the MedHat's "atrial lead": first P now
    mbLastAtrial = mbNextAtrial - mbInterval;
    mbLastQrs = mbLastAtrial + MB_PR_MS;
    clearPacingInputs();
  }

  float d = vitalsUpdate().demand;                 // keep the smoothed pot values fresh between beats
  pacingInputsDebug();                             // "[pace] ..." line every 5 s (PacingInputs.ino)

  // Wiring check: the green LED flashes on every ventricular pulse that reaches GPIO22
  static uint32_t seenV = 0;
  static unsigned long ledOffAt = 0;
  if (ventPaceCount() != seenV) {
    seenV = ventPaceCount();
    digitalWrite(GreenLED, HIGH);
    ledOffAt = millis() + 80;
  } else if (ledOffAt && (long)(millis() - ledOffAt) >= 0) {
    digitalWrite(GreenLED, LOW);
    ledOffAt = 0;
  }

  // A ventricular pace that came before the next P (fills a dropped beat)
  unsigned long paceV;
  if (peekVentricularPace(paceV) && (long)(paceV - mbNextAtrial) < 0) {
    mbTakeVentPace();
    return;
  }

  // Whatever came first: an atrial pace or the sinus node
  unsigned long paceAt;
  bool paceA = peekAtrialPace(paceAt);
  bool sinusDue = (long)(millis() - mbNextAtrial) >= 0;
  if (paceA && (!sinusDue || (long)(paceAt - mbNextAtrial) < 0)) {
    clearAtrialPace();
    if ((long)(paceAt - mbLastAtrial) < (long)MB_ATRIAL_REFRACTORY_MS) return;   // no capture
    mbInterval = (unsigned long)(60000.0f / mbAtrialBpm(d));
    mbNextAtrial = paceAt + mbInterval;            // sinus node reset by the paced P
    atrialSensePulseAt(mbNextAtrial);              // pulse exactly when the next sinus P starts
    mbAtrialBeat(paceAt, true);
    return;
  }
  if (sinusDue) {
    unsigned long pAt = mbNextAtrial;
    if ((long)(millis() - pAt) > 200) pAt = millis();   // fell far behind: restart from now, no burst
    mbInterval = (unsigned long)(60000.0f / mbAtrialBpm(d));
    mbNextAtrial = pAt + mbInterval;
    atrialSensePulseAt(mbNextAtrial);              // pulse exactly when the next sinus P starts
    if ((long)(pAt - mbLastAtrial) < (long)MB_ATRIAL_REFRACTORY_MS) return;     // right after a paced P
    mbAtrialBeat(pAt, false);
  }
}

// ---- ECG ----
// P wave about twice the normal one (~0.2 mV on the website), so it is easy to see. It always
// stands on a flat baseline now (mbFitQt ends the T wave before it); a blocked P is followed by
// nothing: a flat gap where the QRS would be.
float mbP(float t) {
  return ecgFlatBump(t, 0.16f, 50.0f, 15.0f);
}

// Narrow QRS + T of a conducted beat. Same QRS as ecgNarrowQrsT(); the T is narrower when the QT
// had to be shortened (mbFitQt) so it still ends at the QT and leaves the baseline flat before the
// next P. At a normal QT (sigma 40) it is exactly the shared shape (T peak 110 ms before the QT end).
float mbNarrowQrsT(float t, float qtMs) {
  if (t < -10.0f) return 0.0f;
  float s = constrain(0.1f * qtMs, 22.0f, 40.0f);
  float v = 0.0f;
  v += ecgFlatBump(t, -0.05f, 10.0f, 5.0f);              // Q
  v += ecgFlatBump(t,  0.60f, 25.0f, 7.0f);              // R
  v += ecgFlatBump(t, -0.12f, 40.0f, 5.0f);              // S
  v += ecgFlatBump(t,  0.14f, qtMs - 2.75f * s, s);      // T
  return v;
}

// Normal P wave on every atrial beat (own or paced; they look the same here, the pacing
// spike comes from the MedHat on the shared ECG line). Narrow QRS + T only on conducted
// beats, always 250 ms after the P. Wide paced QRS + discordant T on ventricular paces.
float mbBeatLevel(const volatile EcgBeat &b, unsigned long now) {
  if (!b.valid || (long)(now - b.pMs) < 0) return 0.0f;
  float t = (float)(now - b.pMs);
  if (b.pace == ECG_PACE_VENT) return ecgPacedQrsT(t, b.qtMs);
  float v = mbP(t);
  if (b.conducted) v += mbNarrowQrsT(t - b.prMs, b.qtMs);
  return v;
}

float mobitzEcg() {
  unsigned long now = millis();
  float v = ECG_BASELINE_LEVEL;
  v += mbBeatLevel(mbPrevBeat, now);               // T wave of the last beat may still be running
  v += mbBeatLevel(mbBeat, now);
  return constrain(v, 0.0f, 1.0f);
}
