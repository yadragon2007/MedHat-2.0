// ===================== Mode 2: Sick sinus syndrome (sinus node dysfunction) =====================
// Button 2, red LED 1.
// Based on the case study (mode2-ecg/CaseStudy_Mode_2.pdf, Tan et al. 2023) and the
// "Case 1: Sick sinus syndrome" row of pacemaker_vitals_parameters.md:
//   * At rest: slow sinus rhythm 35 .. 45 BPM with pauses, 1st degree AV block, PR 230 ms.
//   * The P wave is low, fragmented (notched) and prolonged (~158 ms): atrial myopathy.
//   * Episodes: the sinus rate slows down step by step (41 -> 39 -> 37 -> 35 BPM at rest,
//     the case showed 72 -> 46 -> 37 BPM, Figure 3 A-C)
//     and then the sinus node stops completely: sinus arrest, no P and no QRS,
//     for 3.7 s (event monitor, Figure 2A) up to 8 s (telemetry, Figure 3).
//   * Every P wave that comes is conducted (narrow QRS), AV conduction is just slow.
// The cycle repeats: normal run -> slowing -> arrest -> normal run ...
//
// Vitals (Vitals.ino; no pots on the MedHat 2.5 Human board, so fixed resting values unless HUMAN_HAS_POTS) give the demand
// index D (0..1). A healthy sinus node would speed up by SS_NORMAL_GAIN_BPM x D. This one has
// chronotropic incompetence: it only gets SS_CHRONO_FRACTION (20%) of that, so even at D = 1
// it rises by just 16 BPM (rest 41 -> ~57 BPM) and the pauses keep coming. The MedHat's sensor
// rate (up to 120) has to do the work the sinus node cannot.
//   sinus BPM = episode BPM + 0.2 x 80 x D
//
// Pacing (the MedHat ESP32 is his pacemaker: AAI <-> DDD, lower rate 60, see MedHat/Pacemaker.ino):
//   * Atrial pace (GPIO21): the atrium beats right away with a paced P wave, which in the case is
//     "fragmented, low-amplitude and prolonged" (168 ms, Figure 4B), then the same 230 ms PR.
//     The pace also resets the sinus node, and uses up one beat of the episode, so during the
//     slowing the paced rate (60) takes over from the slow sinus rate.
//     During a sinus arrest the arrest keeps its length; when it would end within one pacing
//     interval after a pace, the sinus node takes over again from that pace.
//   * No capture while the atrium is still refractory (400 ms after its last beat).
//   * Ventricular pace (GPIO22): wide paced QRS, ventricle servo only (ignored for 300 ms after a QRS).

const int SS_SINUS_BPM = 41;                   // resting sinus rate (35 .. 45 BPM with the jitter and slowing)
const int SS_SINUS_JITTER = 3;                 // +- BPM, so the rhythm is not robotic
const int SS_MIN_SINUS_BEATS = 8;              // normal beats before an episode
const int SS_MAX_SINUS_BEATS = 12;
const int SS_SLOWING_BPM[] = { 39, 37, 35 };   // rate slowing before the arrest (at rest)
const int SS_SLOWING_STEPS = sizeof(SS_SLOWING_BPM) / sizeof(SS_SLOWING_BPM[0]);
const unsigned long SS_MIN_ARREST_MS = 3700;   // P to P, shortest pause in the case
const unsigned long SS_MAX_ARREST_MS = 8000;   // longest pause in the case

// Response to the vitals pots (demand index D, Vitals.ino)
const float SS_NORMAL_GAIN_BPM = 80.0f;        // a healthy sinus node: +80 BPM at D = 1
const float SS_CHRONO_FRACTION = 0.2f;         // sick sinus node: only 20% of that (chronotropic incompetence)

const uint16_t SS_PR_MS = 230;                 // 1st degree AV block
const float SS_QTC_MS = 470.0f;                // QTc 461 .. 473 ms on the telemetry strips

const unsigned long SS_A_MOVE = 80;            // each way -> 160 ms atrial contraction (= P duration)
const unsigned long SS_V_MOVE = 125;           // each way -> 250 ms ventricular contraction

const unsigned long SS_ATRIAL_REFRACTORY_MS = 400;   // a pace this soon after an atrial beat does nothing
const unsigned long SS_VENT_REFRACTORY_MS = 300;
const unsigned long SS_ARREST_TAKEOVER_MS = 1000;    // arrest ends within this after a pace -> sinus restarts from the pace

// Rhythm state (main loop only)
bool ssInitialized = false;
unsigned long ssNextBeat = 0;                  // scheduled millis() of the next P wave
unsigned long ssLastBeat = 0;                  // last atrial beat, own or paced
unsigned long ssLastQrs = 0;                   // last ventricular beat
bool ssInArrest = false;                       // the interval running now is a sinus arrest
int ssSinusLeft = 0;                           // normal beats left before the next episode
int ssSlowStep = -1;                           // -1 = normal run, 0.. = index in SS_SLOWING_BPM

// Shared with the ECG task (core 0): the current and the previous beat
volatile EcgBeat ssBeat = { 0, 0, 0, false, false, ECG_PACE_NONE };
volatile EcgBeat ssPrevBeat = { 0, 0, 0, false, false, ECG_PACE_NONE };

void sickSinusReset() {
  ssInitialized = false;
  ssBeat.valid = false;
  ssPrevBeat.valid = false;
  clearPacingInputs();
}

int ssSinusBpm() {
  return SS_SINUS_BPM + random(-SS_SINUS_JITTER, SS_SINUS_JITTER + 1);
}

// BPM the sinus node adds on top of the episode rate for the current vitals (0 .. 16)
float ssDemandBpm() {
  return SS_CHRONO_FRACTION * SS_NORMAL_GAIN_BPM * vitalsUpdate().demand;
}

// P to P interval for an episode rate, with the blunted vitals response added
unsigned long ssIntervalMs(int episodeBpm) {
  return (unsigned long)(60000.0f / ((float)episodeBpm + ssDemandBpm()));
}

// Time from this P wave to the next one, and move the episode forward
unsigned long ssNextInterval() {
  ssInArrest = false;
  if (ssSlowStep < 0) {                                  // normal run
    if (--ssSinusLeft > 0) return ssIntervalMs(ssSinusBpm());
    ssSlowStep = 0;                                      // start slowing down
    return ssIntervalMs(SS_SLOWING_BPM[0]);
  }
  ssSlowStep++;
  if (ssSlowStep < SS_SLOWING_STEPS) return ssIntervalMs(SS_SLOWING_BPM[ssSlowStep]);

  // Sinus arrest, then back to a normal run
  ssSlowStep = -1;
  ssSinusLeft = random(SS_MIN_SINUS_BEATS, SS_MAX_SINUS_BEATS + 1);
  ssInArrest = true;
  return random(SS_MIN_ARREST_MS, SS_MAX_ARREST_MS + 1);
}

// ---- Servos ----
// One atrial beat at pAt (own or paced), conducted to the ventricle after the 230 ms PR
void ssAtrialBeat(unsigned long pAt, bool paced) {
  unsigned long rr = pAt - ssLastBeat;             // RR before this beat sets its QT
  ecgPublishPacedBeat(ssBeat, ssPrevBeat, pAt, SS_PR_MS,
                      (uint16_t)ecgQtMs(SS_QTC_MS, (float)rr), true,
                      paced ? ECG_PACE_ATRIAL : ECG_PACE_NONE);
  ssLastBeat = pAt;
  ssLastQrs = pAt + SS_PR_MS;

  // Atrium, slow AV conduction, then the ventricle
  servoBeat(atriumServo, SS_A_MOVE);               // 160 ms
  if (modeChanged) return;
  long wait = (long)(pAt + SS_PR_MS) - (long)millis();
  if (wait > 0) heartWait(wait);                   // rest of the 230 ms PR interval
  if (modeChanged) return;
  servoBeat(ventricleServo, SS_V_MOVE);
}

// The sinus node fires (its scheduled time has come)
void ssSinusBeat() {
  unsigned long pAt = ssNextBeat;
  ssNextBeat = pAt + ssNextInterval();
  if ((long)(pAt - ssLastBeat) < (long)SS_ATRIAL_REFRACTORY_MS) return;  // atrium still refractory after a paced beat
  ssAtrialBeat(pAt, false);
}

// The pacemaker paced the atrium at t
void ssPacedAtrialBeat(unsigned long t) {
  if ((long)(t - ssLastBeat) < (long)SS_ATRIAL_REFRACTORY_MS) return;    // no capture
  if (!ssInArrest || (long)(ssNextBeat - t) < (long)SS_ARREST_TAKEOVER_MS) {
    ssNextBeat = t + ssNextInterval();             // sinus node reset by the paced beat
  }                                                // else: the arrest goes on, keep pacing through it
  ssAtrialBeat(t, true);
}

// The pacemaker paced the ventricle at t
void ssPacedVentricularBeat(unsigned long t) {
  if ((long)(t - ssLastQrs) < (long)SS_VENT_REFRACTORY_MS) return;      // no capture
  unsigned long rr = t - ssLastQrs;
  ecgPublishPacedBeat(ssBeat, ssPrevBeat, t, 0,
                      (uint16_t)ecgQtMs(SS_QTC_MS + 40.0f, (float)rr), false, ECG_PACE_VENT);
  ssLastQrs = t;
  servoBeat(ventricleServo, SS_V_MOVE);
}

void sickSinusHeart() {
  if (!ssInitialized) {
    ssInitialized = true;
    ssNextBeat = millis();
    ssLastBeat = ssNextBeat - 60000UL / SS_SINUS_BPM;
    ssLastQrs = ssLastBeat + SS_PR_MS;
    ssSinusLeft = random(SS_MIN_SINUS_BEATS, SS_MAX_SINUS_BEATS + 1);
    ssSlowStep = -1;
    ssInArrest = false;
    clearPacingInputs();
  }

  vitalsUpdate();                                  // keep the smoothed pot values fresh between beats

  // Whatever came first: an atrial pace or the sinus node
  unsigned long paceAt;
  bool paceA = peekAtrialPace(paceAt);
  bool sinusDue = (long)(millis() - ssNextBeat) >= 0;
  if (paceA && (!sinusDue || (long)(paceAt - ssNextBeat) < 0)) {
    clearAtrialPace();
    ssPacedAtrialBeat(paceAt);
    return;
  }
  if (sinusDue) {
    ssSinusBeat();
    return;
  }

  unsigned long paceV;
  if (takeVentricularPace(paceV)) ssPacedVentricularBeat(paceV);
}

// ---- ECG ----
// Sick sinus P wave: notched (two humps), ~160 ms long, as tall as a normal P (0.08). t = ms since P onset
float ssPWave(float t) {
  return ecgFlatBump(t, 0.080f, 45.0f, 18.0f)      // first hump (right atrium)
       + ecgFlatBump(t, 0.072f, 112.0f, 18.0f);    // second hump (delayed left atrium)
}

// Paced P wave (Figure 4B): more fragmented and longer, ~168 ms, about as tall as the own P
float ssPacedPWave(float t) {
  return ecgFlatBump(t, 0.075f, 40.0f, 16.0f)
       + ecgFlatBump(t, 0.055f, 85.0f, 14.0f)
       + ecgFlatBump(t, 0.070f, 128.0f, 16.0f);
}

// One beat of this mode at time now: own, atrial paced or ventricular paced.
// The pacing spike itself comes from the MedHat on the shared ECG line.
float ssBeatLevel(const volatile EcgBeat &b, unsigned long now) {
  if (!b.valid || (long)(now - b.pMs) < 0) return 0.0f;
  float t = (float)(now - b.pMs);
  if (b.pace == ECG_PACE_VENT) return ecgPacedQrsT(t, b.qtMs);
  float v = (b.pace == ECG_PACE_ATRIAL) ? ssPacedPWave(t) : ssPWave(t);
  if (b.conducted) v += ecgNarrowQrsT(t - b.prMs, b.qtMs);
  return v;
}

float sickSinusEcg() {
  unsigned long now = millis();
  float v = ECG_BASELINE_LEVEL;
  v += ssBeatLevel(ssPrevBeat, now);               // T wave of the last beat may still be running
  v += ssBeatLevel(ssBeat, now);
  return constrain(v, 0.0f, 1.0f);
}
