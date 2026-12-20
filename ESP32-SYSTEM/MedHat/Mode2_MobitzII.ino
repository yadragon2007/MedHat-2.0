// Case 2: Mobitz type II, 2nd degree AV block (Human Mode3_MobitzII.ino).
// Dual chamber pacemaker in DDD mode: it senses every P wave and paces the ventricle when
// no QRS follows within the AV delay, so the blocked P waves get a ventricular beat too.
//
// Settings from the case study mode3-ecg/CaseStudy_Mobitz_type_II.pdf
// (Chemello D et al. Cyclic pseudo-fusion in a dual chamber pacemaker. Rev HCPA 2010;30(2):161-162):
//   * 80-year-old man, intermittent Mobitz II AV block, baseline 2:1 conduction (Figure 1),
//     underlying 1st degree AV block, PR 250 ms.
//   * Dual chamber pacemaker (St. Jude XL DR 5826) programmed DDD,
//     lower rate 60 BPM, paced AV delay 180 ms, sensed AV delay 150 ms.
//   * VIP (Ventricular Intrinsic Preference) was on: it extended the sensed AV delay by
//     100 ms for 3 beats every 30 s to look for his own conduction. With his 250 ms PR the
//     own QRS and the pace then came together (pseudo-fusion), so VIP was turned off.
//     VIP can be switched on and off from the website (see "Two settings" below).
//
// Two settings, picked on the website (event "pacerConfig", {"exact":true|false,"vip":true|false}):
//   * BLOCKED ONLY (exact = false, THE DEFAULT): after every sensed P wave, wait his PR (160 ms)
//     + 100 ms. If his own QRS came, do nothing (conducted beats stay narrow, no pulse). If no QRS
//     came, that P was blocked: pace the ventricle. So the pulse comes ONLY after the P wave
//     that has no QRS after it (the 4th P of his 4:3 block).
//   * CASE (exact = true, switch on the website): exactly what the case programmed. Sensed AV 150 ms,
//     paced AV 180 ms, lower rate 60. His PR is 250 ms, so EVERY P wave gets a ventricular pace
//     150 ms later (blocked and conducted ones): all beats are wide paced beats, evenly spaced,
//     V paced ~100 %. With VIP on, every 30 s the sensed AV becomes 250 ms for 3 beats: the pace
//     then lands right on his own QRS (PR 250) = 3 pseudo-fusion beats every 30 s (case Figure 2).
// Not in the paper, project defaults (the website card shows the same numbers):
//   * Upper tracking rate 120 BPM (the paper gives none; pacemaker_vitals_parameters.md).
//   * P waves are sensed only after the T wave of the last beat, never sooner than 250 ms
//     after a QRS (our post-ventricular atrial refractory period). The surface ECG shows the
//     T wave, a real atrial lead would not.
//   * Pulse outputs, sensing thresholds: the same as case 1 (Mode1_SickSinus.ino).
//
// Atrial sensing ("atrial lead"): a real DDD pacemaker senses P waves through a lead inside the
// atrium, which sees every P wave clearly and not the T wave. The surface ECG cannot do that:
// in 2:1 block the blocked P waves land on the T wave or right next to the QRS, and the
// ECG detector cannot tell them apart (tested on the board, those P waves got no pace).
// So the Human ESP32 sends a short HIGH pulse at every P wave onset, conducted or blocked
// (Human GPIO14 -> MedHat GPIO16), and MedHat uses it as its atrial channel.
// Without that wire (no pulse for 3 s) MedHat falls back to P waves found on the ECG,
// which misses the P waves hidden in the T wave.
//
// What it does (only while caseMode == MB_CASE):
//   P wave sensed (AS)     -> start the sensed AV delay (case: 150 ms; blocked-only: 160 + 100 ms).
//   No P for 1000 ms       -> pace the atrium (AP, GPIO19 -> Human GPIO21), start the paced AV delay (180 ms).
//   QRS sensed (VS) inside the AV delay -> nothing to do, his own conduction worked.
//   AV delay over, no QRS  -> pace the ventricle (VP, GPIO18 -> Human GPIO22),
//                             but never sooner than 500 ms after the last ventricular beat
//                             (upper tracking rate 120): above it the pace waits.
// The case programmed a 150 ms sensed AV delay. His PR (250 ms) is longer than that, so every
// P wave (conducted ones too) was paced. We use his PR (160 ms) plus 100 ms to see his QRS: his own
// conducted QRS inhibits the pulse and only the blocked P waves get a ventricular pace.
// Rate: the pacemaker follows his own sinus rate (P waves), which the Human ESP32 raises with
// sweat, fever and low blood pressure. DDD has no rate sensor, so the demand index D is only
// reported (it is the same D as in case 1), it does not change the pacing.
//
// Shares with Mode1_SickSinus.ino: the ECG detector (pmDetect, run in pacemakerTick, result
// in pmDetected), the pulse outputs (pmPulse / pmOutputsTick), the event queue sent as
// "pace" events, the paced/sensed counters, and the rate response values (rrDemand ...).

const int MB_CASE = 2;                          // website case "Mobitz II"

// ---------- Settings from the case study ----------
const uint32_t MB_LOWER_RATE_BPM = 60;
const uint32_t MB_PAV_MS         = 180;         // paced AV delay (after an atrial pace)
const uint32_t MB_SAV_CASE_MS    = 150;         // sensed AV delay programmed in the case
const uint32_t MB_PR_MS          = 160;         // his own PR on conducted beats (normal; the case had 250 ms)
volatile bool  mbCaseExact       = false;       // website switch: case settings (true) or blocked-only (false, default)
volatile bool  mbVipOn           = true;        // website switch: VIP (was on in the case, then turned off)
const uint32_t MB_VIP_EXTRA_MS   = 100;         // VIP: +100 ms on the sensed AV delay ...
const int      MB_VIP_BEATS      = 3;           // ... for 3 beats ...
const uint32_t MB_VIP_EVERY_MS   = 30000;       // ... every 30 s

// ---------- Project defaults (not in the paper) ----------
const uint32_t MB_UPPER_TRACK_BPM = 120;
const uint32_t MB_PVARP_MS        = 250;        // no P sensing this soon after a QRS
const float    MB_QTC_MS          = 440.0f;     // his narrow beats (same as the Human model)
// Sensed AV delay = his own PR (160 ms) instead of the case's 150 ms, so a P wave that
// conducts gets its own QRS and NO pulse, and a blocked P gets its paced QRS where the dropped
// QRS would have been, so the rhythm stays regular. (With 150 ms every P was paced; with
// 300 ms the paced beats came late and the rhythm went long-short.)
const uint32_t MB_SAV_MS          = MB_PR_MS;
// P wave on the T wave: it lands while the ventricle is still refractory (inside the T of the
// last beat), so it can never be conducted. No need to wait for his PR: pace as soon as that
// T wave is over. "On the T" = more than MB_ON_T_MARGIN_MS before the T ends, so a P near the
// end of the T (which can still conduct) keeps the normal rule.
// Off now: the Human draws every T wave so it ends before the next P (fixed 4:3, no P on the T),
// and this rule (QT guessed with Bazett) could pace a conducted P too early. Only "AV delay over,
// no QRS" paces, so the pulse comes only after a blocked P.
const bool     MB_PACE_ON_T       = false;
const uint32_t MB_ON_T_MARGIN_MS  = 100;
const uint32_t MB_AFTER_T_MS      = 20;         // pace this long after the end of the T wave
const float    MB_PACED_QTC_MS    = 480.0f;     // paced (wide) beats have a longer QT (Human model: +40)
// Our R detection comes ~25-35 ms after the QRS starts (median + 4-sample average, then half the
// R height). 40 ms extra was too tight on the board: conducted beats still got a pulse when the
// R was seen a little late. 100 ms leaves room; a blocked P is then paced at P + 260 ms.
const uint32_t MB_R_SENSE_LAG_MS  = 100;
const uint32_t MB_LEAD_AP_MS      = 100;        // ... and this soon after our atrial pace (that is the paced P itself)
const uint32_t MB_LEAD_TIMEOUT_MS = 3000;
const uint32_t MB_LEAD_DOUBLE_MS  = 150;        // a second lead pulse this soon is the same P (sent twice)       // no lead pulse for this long -> use P waves from the ECG

const uint32_t MB_T_SENSE_BLOCK_MS = 550;       // case settings: no ventricular sensing this soon after a V beat
volatile uint32_t mbTWaveIgnored = 0;           // "R" detections dropped as T waves (Serial log)

const uint32_t MB_LRI_MS = 60000UL / MB_LOWER_RATE_BPM;    // 1000 ms

// ---------- Rate from the 3 vitals pots (same mechanism as Mode3_CompleteHeartBlock.ino) ----------
// His sinus node (Human) is fixed at 70 BPM. The MedHat pots (sweat, temperature, blood pressure,
// demand index D = rrDemand, the same D as cases 1 and 3) set a sensor rate:
//     sensor rate = 70 + D x (100 - 70)        70 at rest .. 100 at D = 1
// ramping +5 / -2 BPM per s like the other cases. Above 70 MedHat paces the ATRIUM at that rate:
// the paced P goes through his same 4:3 block (P-QRS-T x 3, then P alone), the same PR 160 and the
// same rule for the ventricle (pulse only after the P with no QRS). At rest (70) no atrial pace:
// his own sinus P waves come first. Max 100: at 600 ms per P, a blocked P's pulse (P + 280) and
// the ventricle servo (250 ms) are over before the next P.
const float    MB_RR_MIN_BPM = 70.0f;
const float    MB_RR_MAX_BPM = 100.0f;
float          mbRate = MB_RR_MIN_BPM;                     // rate now (BPM)
volatile uint32_t mbIntervalMs = MB_LRI_MS;                // atrial escape interval now

// Every 200 ms of ECG time: ramp the rate toward the sensor rate. At 70 the escape interval
// stays at the lower rate (1000 ms), so we never race his own 70 BPM sinus P waves.
void mbRateTick(uint32_t now) {
  static uint32_t last = 0;
  if (now - last < 200) return;
  float dt = (now - last) / 1000.0f;
  last = now;
  float sensor = MB_RR_MIN_BPM + rrDemand * (MB_RR_MAX_BPM - MB_RR_MIN_BPM);
  float step = sensor - mbRate;
  float up = RR_UP_BPM_PER_S * dt, down = RR_DOWN_BPM_PER_S * dt;
  mbRate += (step > up) ? up : (step < -down ? -down : step);
  mbRate = constrain(mbRate, MB_RR_MIN_BPM, MB_RR_MAX_BPM);
  mbIntervalMs = (mbRate < MB_RR_MIN_BPM + 1.0f) ? MB_LRI_MS : (uint32_t)(60000.0f / mbRate + 0.5f);
}
const uint32_t MB_URI_MS = 60000UL / MB_UPPER_TRACK_BPM;   //  500 ms

// ---------- State (ecgSampleTask only, except what loop() reads for the report) ----------
bool     mbActive = false;
uint32_t mbNextAPace = 0;         // atrial pace due (lower rate)
bool     mbAvPending = false;     // an atrial beat waits for its QRS
uint32_t mbAvDue = 0;             // when the AV delay of that beat is over
volatile uint32_t mbAvNowMs = MB_SAV_MS;   // AV delay used for the last atrial beat (for the report)
int      mbVipLeft = 0;           // VIP beats still to extend
uint32_t mbNextVip = 0;
uint32_t mbPrevA = 0, mbPrevV = 0;           // last atrial / ventricular beat, for the rates
bool     mbHavePrevA = false, mbHavePrevV = false;
volatile float mbAIntervalMs = 0.0f;         // smoothed P-P and V-V intervals (0 = not known yet)
volatile float mbVIntervalMs = 0.0f;
volatile uint32_t mbHeldAtUtr = 0;           // ventricular paces held back by the upper tracking rate

// ---------- Atrial lead input (Human GPIO14 -> GPIO16) ----------
volatile uint32_t mbLeadAtMs = 0;            // millis() of the last rising edge
volatile bool     mbLeadPending = false;
bool     mbLeadActive = false;               // pulses are arriving: ECG P detection is not used
uint32_t mbLeadLastSeen = 0;                 // ECG time of the last lead pulse
uint32_t mbLastAPace = 0;
volatile uint32_t mbLeadCount = 0;

void IRAM_ATTR atrialLeadIsr() {
  mbLeadAtMs = millis();
  mbLeadPending = true;
}

void atrialLeadSetup() {
  pinMode(atrialLeadInPin, INPUT_PULLDOWN);  // unplugged = LOW = no P waves from the lead
  attachInterrupt(digitalPinToInterrupt(atrialLeadInPin), atrialLeadIsr, RISING);
}

float mbSmooth(float old, uint32_t iv) {
  if (iv < 250 || iv > 3000) return old;     // not a real beat-to-beat interval
  return old <= 0.0f ? (float)iv : 0.7f * old + 0.3f * iv;
}

void mbAtrialRate(uint32_t at) {
  if (mbHavePrevA) mbAIntervalMs = mbSmooth(mbAIntervalMs, at - mbPrevA);
  mbPrevA = at;
  mbHavePrevA = true;
}

void mbVentRate(uint32_t at) {
  if (mbHavePrevV) mbVIntervalMs = mbSmooth(mbVIntervalMs, at - mbPrevV);
  mbPrevV = at;
  mbHavePrevV = true;
}

// Sensed AV delay for the next P (VIP: +100 ms for 3 beats in the case setting)
uint32_t mbSensedAv(uint32_t now) {
  uint32_t base = mbCaseExact ? MB_SAV_CASE_MS : MB_SAV_MS;
  if (!mbCaseExact || !mbVipOn) return base;
  if (mbVipLeft == 0 && (int32_t)(now - mbNextVip) >= 0) {
    mbVipLeft = MB_VIP_BEATS;
    mbNextVip = now + MB_VIP_EVERY_MS;
  }
  if (mbVipLeft > 0) {
    mbVipLeft--;
    return base + MB_VIP_EXTRA_MS;
  }
  return base;
}

// ---------- Events ----------
// Last ventricular beat: QRS onset and its QT (ms), to know where its T wave ends
bool     mbHaveV = false;
uint32_t mbVOnset = 0;
uint32_t mbVQtMs = 0;
volatile uint32_t mbOnTPaced = 0;            // P waves on the T wave paced at the end of the T

void mbVentBeat(uint32_t onset, bool paced) {
  float rr = mbHaveV ? (float)(onset - mbVOnset) : 1000.0f;
  rr = constrain(rr, 300.0f, 2000.0f);
  float qt = (paced ? MB_PACED_QTC_MS : MB_QTC_MS) * sqrtf(rr / 1000.0f);   // Bazett, like the Human model
  mbVQtMs = (uint32_t)constrain(qt, 280.0f, 560.0f);
  mbVOnset = onset;
  mbHaveV = true;
}

void mbAtrialBeat(uint32_t at, uint32_t avMs) {
  pmLastAEvent = at;                         // also closes the detector's P window (atrial refractory)
  mbNextAPace = at + mbIntervalMs;
  mbAvPending = true;
  // Blocked-only: wait a bit longer, so a QRS that started inside the AV delay is still seen in time.
  // Case settings: pace exactly at the programmed AV delay, like the real device (that is what
  // makes the VIP beats pseudo-fusion: the pace comes while his own QRS is starting).
  mbAvDue = at + avMs + (mbCaseExact ? 0 : MB_R_SENSE_LAG_MS);
  mbAvNowMs = avMs;
  // P wave on the T wave of the last beat: blocked for sure, pace right after that T ends
  if (MB_PACE_ON_T && !mbCaseExact && avMs != MB_PAV_MS && mbHaveV) {
    uint32_t tEnd = mbVOnset + mbVQtMs;
    if ((int32_t)(at - (tEnd - MB_ON_T_MARGIN_MS)) < 0 && (int32_t)(at - mbVOnset) > 0) {
      mbAvDue = tEnd + MB_AFTER_T_MS;
      mbAvNowMs = mbAvDue - at;
      mbOnTPaced++;
    }
  }
  mbAtrialRate(at);
}

void mbOnPSensed(uint32_t now) {
  mbOnPAt(now, now - PM_P_DETECT_LAG);       // where the P started
}

// A P wave that started at 'at' (ECG time)
void mbOnPAt(uint32_t now, uint32_t at) {
  mbAtrialBeat(at, mbSensedAv(now));
  pmASensed++;
  pmSenseLed(now);
  pmEmitMode(at, "AS", PM_DDD);
}

void mbPaceAtrium(uint32_t now) {
  pmPulse(now, true);
  mbLastAPace = now;
  mbAtrialBeat(now, MB_PAV_MS);
  pmAPaced++;
  pmEmitMode(now, "AP", PM_DDD);
}

void mbPaceVentricle(uint32_t now) {
  pmPulse(now, false);
  pmLastVEvent = now;
  pmSetPWindow(now - pmLastR, true);         // wide paced beat, later T wave
  pmLastR = now;                             // its QRS is not a new own beat
  mbAvPending = false;
  mbVentBeat(now, true);
  mbVentRate(now);
  pmVPaced++;
  pmEmitMode(now, "VP", PM_DDD);
}

void mbOnRSensed(uint32_t now) {
  pmLastVEvent = now;
  mbVentBeat(now - PM_R_PEAK_MS, false);     // QRS started ~25 ms before we saw the R
  mbVentRate(now);
  pmVSensed++;
  pmSenseLed(now);
  pmEmitMode(now, "VS", PM_DDD);

  if (mbAvPending) {                         // his own conduction came in time
    mbAvPending = false;
    return;
  }
  // A QRS with no atrial beat before it: we missed its P wave. Place it one PR earlier
  // and restart the lower rate timer from there (no atrial pace in the middle of his sinus rhythm).
  uint32_t at = now - (MB_PR_MS + PM_R_PEAK_MS);
  if ((int32_t)(at - pmLastAEvent) > (int32_t)PM_A_REFRACT_MS) {
    pmLastAEvent = at;
    mbNextAPace = at + mbIntervalMs;
    mbAtrialRate(at);
    pmASensed++;
    pmEmitMode(at, "AS", PM_DDD);
  }
}

// ---------- Start / stop ----------
void mbStart(uint32_t now) {
  mbActive = true;
  pmPWinMinMs = MB_PVARP_MS;                 // P waves can come soon after the T wave here
  pmPWinQtcMs = MB_QTC_MS;
  pmPWinExtraMs = 0.0f;
  pmPWindowAfterR = MB_PVARP_MS;
  pmLastAEvent = now;
  mbRate = MB_RR_MIN_BPM;
  mbIntervalMs = MB_LRI_MS;
  mbNextAPace = now + MB_LRI_MS;             // give the heart one full interval first
  pmLastVEvent = now - MB_URI_MS;
  pmLastR = now - PM_V_REFRACT_MS;
  mbAvPending = false;
  mbVipLeft = 0;
  mbNextVip = now + MB_VIP_EVERY_MS;
  mbHavePrevA = mbHavePrevV = false;
  mbHaveV = false;
  mbOnTPaced = 0;
  mbVipLeft = 0;
  mbAIntervalMs = mbVIntervalMs = 0.0f;
  mbHeldAtUtr = 0;
  mbLeadPending = false;
  mbLeadActive = false;
  mbLastAPace = now - 1000;
  pmASensed = pmAPaced = pmVSensed = pmVPaced = 0;
  pmEmitMode(now, "MD", PM_DDD);
}

void mbStop(uint32_t now) {
  mbActive = false;
  mbAvPending = false;
  setHumanSignal1(false);
  setHumanSignal2(false);
  pmPulseA = pmPulseV = false;
  pmSpikeOn = false;
  dacWrite(paceOutPin, PACE_IDLE_DAC);
  digitalWrite(PaceLED, LOW);
  digitalWrite(SenseLED, LOW);
  pmPaceLedOn = pmSenseLedOn = false;
  if (caseMode != PM_CASE) pmEmitMode(now, "MD", PM_OFF);   // case 1 reports its own mode
}

// ---------- Called for every ECG sample (every 4 ms) from caseTick, after pacemakerTick ----------
void mobitzIITick(uint32_t now, uint16_t mv) {
  bool want = (caseMode == MB_CASE);
  if (want && !mbActive) mbStart(now);
  if (!want && mbActive) mbStop(now);
  if (!mbActive) return;

  // Case settings: every beat is paced 150 ms after its P, so no real QRS can come sooner than
  // ~600 ms after the last ventricular beat. An "R" this soon is the T wave of that beat (or of
  // his own QRS if the pace did not capture) and must not cancel the next P's ventricular pace
  // (on the board it did: every second P lost its pulse). Blocked-only keeps the old rule.
  if (pmDetected == 1) {
    if (mbCaseExact && now - pmLastVEvent < MB_T_SENSE_BLOCK_MS) mbTWaveIgnored++;
    else mbOnRSensed(now);
  }

  // Atrial channel: the lead pulse when it is wired, else the ECG P detector
  if (mbLeadPending) {
    mbLeadPending = false;
    uint32_t ago = millis() - mbLeadAtMs;    // usually 0..4 ms
    uint32_t at = now - min(ago, (uint32_t)20);
    mbLeadActive = true;
    mbLeadLastSeen = now;
    mbLeadCount++;
    bool ownAPace = at - mbLastAPace < MB_LEAD_AP_MS;          // the P we just paced
    bool doubled = mbLeadCount > 1 && at - pmLastAEvent < MB_LEAD_DOUBLE_MS;
    if (doubled) ownAPace = true;
    if (!ownAPace) mbOnPAt(now, at);         // a digital line has no pace artifact: no blanking needed
  }
  if (mbLeadActive && now - mbLeadLastSeen > MB_LEAD_TIMEOUT_MS) mbLeadActive = false;
  if (pmDetected == 2 && !mbLeadActive) mbOnPSensed(now);

  // AV delay over and no QRS: pace the ventricle, unless that would beat the upper tracking rate
  if (mbAvPending && (int32_t)(now - mbAvDue) >= 0 && !pmPulseA && !pmPulseV) {
    if (now - pmLastVEvent >= MB_URI_MS) {
      mbPaceVentricle(now);
    } else if (now - mbAvDue < ECG_SAMPLE_MS) {
      mbHeldAtUtr++;                         // counted once per held beat
    }
  }

  // No atrial beat for one interval (1000 ms at rest, shorter when the pots raise the rate): pace the atrium
  mbRateTick(now);
  if ((int32_t)(now - mbNextAPace) >= 0 && !mbAvPending && !pmPulseA && !pmPulseV) mbPaceAtrium(now);
}

// ---------- Called from loop(): status for the website twice a second ----------
//   event "pacer": {"case":2,"mode":"DDD","lrl":60,"url":120,"sav":250,"pav":180,"av":<AV used last>,
//                   "vip":0|1,"pvarp":250,"lead":0|1 (atrial lead pulses arriving),"apPct":..,"vpPct":..,"aRate":<BPM>,"vRate":<BPM>,"held":<n>,
//                   "d":..,"dSweat":..,"dTemp":..,"dBp":..}
// The pacing events themselves ("pace": AS / AP / VS / VP / MD) go out in pacemakerReportUpdate().
void mobitzReportUpdate() {
  static unsigned long lastStatus = 0;
  if (millis() - lastStatus < 500) return;
  lastStatus = millis();
  if (!mbActive) return;

  uint32_t aTotal = pmAPaced + pmASensed, vTotal = pmVPaced + pmVSensed;
  float apPct = aTotal ? 100.0f * pmAPaced / aTotal : 0.0f;
  float vpPct = vTotal ? 100.0f * pmVPaced / vTotal : 0.0f;
  float aI = mbAIntervalMs, vI = mbVIntervalMs;
  float aRate = aI > 0.0f ? 60000.0f / aI : 0.0f;
  float vRate = vI > 0.0f ? 60000.0f / vI : 0.0f;
  char msg[520];
  int len = snprintf(msg, sizeof(msg),
                     "[\"pacer\",{\"case\":2,\"exact\":%d,\"mode\":\"DDD\",\"lrl\":%lu,\"url\":%lu,\"sav\":%lu,\"pav\":%lu,\"av\":%lu,"
                     "\"vip\":%d,\"pvarp\":%lu,\"lead\":%d,\"apPct\":%.1f,\"vpPct\":%.1f,\"aRate\":%.1f,\"vRate\":%.1f,\"held\":%lu,"
                     "\"rate\":%.1f,\"sensor\":%.1f,\"interval\":%lu,"
                     "\"d\":%.3f,\"dSweat\":%.3f,\"dTemp\":%.3f,\"dBp\":%.3f}]",
                     mbCaseExact ? 1 : 0,
                     (unsigned long)MB_LOWER_RATE_BPM, (unsigned long)MB_UPPER_TRACK_BPM,
                     (unsigned long)(mbCaseExact ? MB_SAV_CASE_MS : MB_SAV_MS), (unsigned long)MB_PAV_MS, (unsigned long)mbAvNowMs,
                     mbCaseExact && mbVipOn ? 1 : 0, (unsigned long)MB_PVARP_MS, mbLeadActive ? 1 : 0, apPct, vpPct, aRate, vRate,
                     (unsigned long)mbHeldAtUtr, mbRate, MB_RR_MIN_BPM + rrDemand * (MB_RR_MAX_BPM - MB_RR_MIN_BPM),
                     (unsigned long)mbIntervalMs, rrDemand, rrSweatN, rrTempN, rrLowBpN);
  if (socketOnline()) socketIO.sendEVENT(msg, len);
  // Every 5 s (PACER_LOG): the vitals and the rate they ask for
  static unsigned long lastRateLog = 0;
  if (PACER_LOG && millis() - lastRateLog >= 5000) {
    lastRateLog = millis();
    Serial.printf("[mb] vitals: sweat %.0f %%, temp %.1f C, BP %.0f mmHg -> D %.2f -> rate %.0f BPM (target %.0f), A %.0f / V %.0f BPM, V paced %.0f%%\n",
                  vitalSweat, vitalTemp, vitalPressure, rrDemand, mbRate,
                  MB_RR_MIN_BPM + rrDemand * (MB_RR_MAX_BPM - MB_RR_MIN_BPM), aRate, vRate, vpPct);
  }
  if (PACER_LOG && !ECG_SERIAL_PLOT) {
    Serial.printf("[ddd] A %.0f BPM, V %.0f BPM, AV %lu ms, A paced %.0f%%, V paced %.0f%%, T waves ignored %lu\n",
                  aRate, vRate, (unsigned long)mbAvNowMs, apPct, vpPct, (unsigned long)mbTWaveIgnored);
  }
}

// ---------- Website switch: event "pacerConfig", payload {"exact":true|false,"vip":true|false} ----------
void onPacerConfigEvent(const char *json) {
  const char *e = strstr(json, "\"exact\":");
  if (e) mbCaseExact = (strncmp(e + 8, "true", 4) == 0);
  const char *v = strstr(json, "\"vip\":");
  if (v) mbVipOn = (strncmp(v + 6, "true", 4) == 0);
  pmASensed = pmAPaced = pmVSensed = pmVPaced = 0;  // paced % starts over for the new setting
  if (PACER_LOG || !ECG_SERIAL_PLOT) {
    Serial.printf("[ddd] settings: %s, VIP %s\n", mbCaseExact ? "case (SAV 150)" : "blocked only (SAV 160+100)",
                  mbVipOn ? "on" : "off");
  }
}
