// Case 3: Complete heart block, 3rd degree AV block (Human Mode4_CompleteHeartBlock.ino).
// Dual chamber pacemaker, DDDR, with the case study's numbers
// mode4-ecg/CaseStudy_Complete_Heart_block.pdf
// (Akbarzadeh MA et al. Pseudofusion in a dual chamber pacemaker: Is this pacemaker working properly?
//  J Arrhythm 2015, doi:10.1016/j.joa.2015.09.003):
//   * 57-year-old woman, complete heart block with bradycardia, Medtronic Relia dual chamber pacemaker.
//   * DDDR, lower rate 60 BPM, sensed AV interval 150 ms, paced AV interval 180 ms.
//
// Kept SIMPLE on purpose (like Mode2_MobitzII.ino). The whole ventricular rule is:
//
//   After every atrial beat (her own P from the atrial lead, or our atrial pace) start the AV delay
//   (150 ms after her P, 180 ms after our atrial pace).
//     * Her own QRS sensed inside the AV delay -> NO ventricular pulse (the ventricle already beat).
//     * AV delay over and no QRS             -> ventricular pulse (VP, GPIO18 -> Human GPIO22).
//   In complete heart block no P wave is ever conducted, so in practice EVERY P gets a ventricular
//   pulse 150 ms later: P - spike - narrow QRS, at her own sinus rate (70 BPM). Her slow escape
//   (40 BPM) never gets a chance, because each paced beat restarts it on the Human side.
//   The pulse is held back only when her own escape QRS came first.
//
//   Two safety limits, both project defaults:
//     * A P wave less than 300 ms after a ventricular beat (PVARP) is not tracked: no AV delay,
//       no pulse for it (that P sits on the T wave of the beat that just happened).
//     * Never pace the ventricle less than 500 ms after the last ventricular beat (upper rate 120):
//       the pulse waits until then. So a pulse never lands in the ventricle's refractory period.
//
//   Atrium: no atrial beat for one pacing interval -> atrial pace (AP, GPIO19 -> Human GPIO21),
//   then the ventricle 180 ms later by the same rule. At rest the interval is 1000 ms (60 BPM) and
//   her sinus runs at 70, so this only happens when the DDDR sensor rate goes above 70:
//   sensor rate = 60 + D x (120 - 60), ramping +5 / -2 BPM per s (D: sweat, fever, low BP, like case 1).
//
// Removed (made the strip hard to read): the 60 / 65 lower rate switch, ventricular safety pacing,
// the 60 ms blanking and the pseudofusion beats. Spikes now land only where a QRS is missing.
//
// Pacing spike on the ECG: pmPulse() (Mode1_SickSinus.ino) puts the spike on GPIO25 and returns to
// PACE_IDLE_DAC on the next tick. The summing node is pure resistors (no capacitor), so the spike is
// a thin upward line with no undershoot after it.
// Ventricular spikes in this mode only (other modes keep PM_SPIKE_DAC_V = 60, ~0.5 mV):
//   * as tall as her R wave: DAC 185 -> 185/255 x 3.3 V / 2 (summing node) = ~1.2 V = ~1.6 mV on the
//     website (750 counts per mV), the same height as the R peaks on the strip;
//   * 2 samples (8 ms) instead of 1, so the website BPM (median of 3 samples, bpm.js) counts it as a
//     beat. Still thin: 1/5 of a small square. The paced QRS right after it (30 ms) falls in the
//     BPM's 250 ms refractory, so each paced beat is counted once.
//   MedHat's own R sensing ignores it (50 ms blanking + pmLastR after every pace), as before.
//
// Website settings (event "pacerConfig"): only {"chbOn":true|false}, pacemaker on/off
// (off = complete heart block with no help). Older keys (chbLrl, chbVsp) are ignored.
//
// Serial (PACER_LOG): besides the shared "[pacer] AS / AP / VS / VP at ..." lines, one line per
// ventricular decision:
//   [chb] 123456 VP: no QRS 150 ms after the P            -> pulse
//   [chb] 123456 NO VP: her own QRS 90 ms after the P      -> no pulse
//   [chb] 123456 escape QRS (no atrial beat waiting)       -> nothing to do
//   [chb] 123456 P in PVARP (120 ms after the QRS), not tracked
//   [chb] 123456 VP held for the upper rate
// and twice a second a "[chb] ..." summary.
//
// Shares with Mode1_SickSinus.ino: the ECG detector (pmDetected), pulse outputs (pmPulse /
// pmOutputsTick), the "pace" event queue, the counters, and the demand index (rrDemand ...).
// Shares with Mode2_MobitzII.ino: the atrial lead input (mbLeadPending / mbLeadAtMs).

const int CHB_CASE = 3;                          // website case "Complete heart block"

// ---------- Settings from the case study ----------
const uint32_t CHB_LRL_BPM      = 60;            // lower rate
const uint32_t CHB_SAV_MS       = 150;           // sensed AV interval (after her P)
const uint32_t CHB_PAV_MS       = 180;           // paced AV interval (after our atrial pace)

// ---------- Project defaults ----------
const uint32_t CHB_URL_BPM      = 120;           // upper tracking rate = upper sensor rate
const uint32_t CHB_PVARP_MS     = 300;           // P this soon after a ventricular beat: not tracked
const uint32_t CHB_A_REFRACT_MS = 300;           // no new atrial event this soon after the last one
const uint32_t CHB_LEAD_TIMEOUT_MS = 3000;       // no lead pulse for this long -> P waves from the ECG
const uint32_t CHB_LEAD_AP_MS   = 100;           // a lead pulse this soon after our AP is that paced P
const uint32_t CHB_ECG_P_AFTER_AP_MS = 150;      // ECG fallback: a "P" this soon after our AP is the paced P
const float    CHB_QTC_MS       = 430.0f;        // her beats (same as the Human model)
const uint32_t CHB_URI_MS       = 60000UL / CHB_URL_BPM;   // 500 ms
const uint8_t  CHB_SPIKE_DAC_V  = 185;           // ventricular spike height (~1.6 mV, like her R wave)

volatile bool  chbPacerOn = true;                // website switch

// ---------- State (ecgSampleTask only, except what loop() reads for the report) ----------
bool     chbActive = false;
bool     chbPacing = false;                      // chbActive && chbPacerOn when the tick last ran
float    chbRate = CHB_LRL_BPM;                  // pacing rate now (BPM), rate response
volatile uint32_t chbIntervalMs = 1000;
uint32_t chbNextAPace = 0;
uint32_t chbLastA = 0, chbLastV = 0;             // last atrial / ventricular event (own or paced)
uint32_t chbApAt = 0;                            // last atrial pace
bool     chbAvPending = false;                   // an atrial beat waits: pace the ventricle at chbAvDue
uint32_t chbAvStart = 0, chbAvDue = 0;
bool     chbAvAfterAp = false;               // the AV delay started from our atrial pace (180 ms)
bool     chbHeldLogged = false;
bool     chbSpikeHold = false;                   // keep the V spike up for a 2nd sample
bool     chbLeadActive = false;
uint32_t chbLeadLastSeen = 0;
uint32_t chbPrevA = 0, chbPrevV = 0;
bool     chbHavePrevA = false, chbHavePrevV = false;
volatile float chbAIntervalMs = 0.0f, chbVIntervalMs = 0.0f;
volatile uint32_t chbInhibited = 0;              // V pulses not sent: her own QRS came in the AV delay
volatile uint32_t chbEscapes = 0;                // her own QRS with no atrial beat waiting
volatile uint32_t chbPvarpAs = 0;                // P waves inside PVARP (not tracked)
volatile uint32_t chbHeldAtUtr = 0;              // V pulses delayed by the upper rate

// Decision log: written by the ECG task, printed by loop() (no Serial in the 4 ms task)
struct ChbLog { uint32_t t; uint32_t ms; char code; };
const int CHB_LOG_N = 16;
ChbLog chbLog[CHB_LOG_N];
volatile uint8_t chbLogHead = 0, chbLogTail = 0;
void chbNote(uint32_t t, char code, uint32_t ms) {
  uint8_t next = (chbLogHead + 1) % CHB_LOG_N;
  if (next == chbLogTail) return;                // full: drop (the counters still count it)
  chbLog[chbLogHead].t = t;
  chbLog[chbLogHead].ms = ms;
  chbLog[chbLogHead].code = code;
  chbLogHead = next;
}

float chbSmooth(float old, uint32_t iv) {
  if (iv < 250 || iv > 3000) return old;
  return old <= 0.0f ? (float)iv : 0.7f * old + 0.3f * iv;
}
void chbARate(uint32_t at) {
  if (chbHavePrevA) chbAIntervalMs = chbSmooth(chbAIntervalMs, at - chbPrevA);
  chbPrevA = at;
  chbHavePrevA = true;
}
void chbVRate(uint32_t at) {
  if (chbHavePrevV) chbVIntervalMs = chbSmooth(chbVIntervalMs, at - chbPrevV);
  chbPrevV = at;
  chbHavePrevV = true;
}

// ---------- Events ----------
// Her own P wave (atrial lead, or the ECG fallback) that started at 'at'
void chbOnAs(uint32_t now, uint32_t at) {
  if (at - chbLastA < CHB_A_REFRACT_MS) return;  // the same P twice
  chbARate(at);
  pmASensed++;
  pmSenseLed(now);
  pmEmitMode(at, "AS", chbPacing ? PM_DDD : PM_OFF);
  chbLastA = at;
  pmLastAEvent = at;
  if (!chbPacing) return;
  chbNextAPace = at + chbIntervalMs;
  if (at - chbLastV < CHB_PVARP_MS) {            // right after a ventricular beat: not tracked
    chbPvarpAs++;
    chbNote(at, 'P', at - chbLastV);
    return;
  }
  chbAvPending = true;
  chbAvStart = at;
  chbAvAfterAp = false;
  chbAvDue = at + CHB_SAV_MS;
  chbHeldLogged = false;
}

void chbPaceAtrium(uint32_t now) {
  pmPulse(now, true);
  chbLastA = now;
  chbApAt = now;
  pmLastAEvent = now;
  chbNextAPace = now + chbIntervalMs;
  chbAvPending = true;
  chbAvStart = now;
  chbAvAfterAp = true;
  chbAvDue = now + CHB_PAV_MS;
  chbHeldLogged = false;
  chbARate(now);
  pmAPaced++;
  pmEmitMode(now, "AP", PM_DDD);
}

void chbPaceVentricle(uint32_t now) {
  pmPulse(now, false);
  dacWrite(paceOutPin, CHB_SPIKE_DAC_V);         // taller than the shared V spike (see the top of this file)
  chbSpikeHold = true;
  chbNote(now, chbAvAfterAp ? 'A' : 'V', now - chbAvStart);
  chbLastV = now;
  pmLastVEvent = now;
  pmSetPWindow(now - pmLastR, true);
  pmLastR = now;                                 // its QRS is not a new own beat (detector refractory)
  chbAvPending = false;
  chbVRate(now);
  pmVPaced++;
  pmEmitMode(now, "VP", PM_DDD);
}

// Her own QRS (R wave seen on the ECG)
void chbOnVs(uint32_t now) {
  chbVRate(now);
  pmVSensed++;
  pmSenseLed(now);
  pmEmitMode(now, "VS", chbPacing ? PM_DDD : PM_OFF);
  chbLastV = now;
  pmLastVEvent = now;
  if (!chbPacing) return;
  if (chbAvPending) {                            // the ventricle beat by itself: no pulse for this P
    chbAvPending = false;
    chbInhibited++;
    chbNote(now, 'I', now - chbAvStart);
  } else {
    chbEscapes++;
    chbNote(now, 'E', 0);
  }
}

// ---------- Rate response (DDDR), every 200 ms of ECG time ----------
void chbRateTick(uint32_t now) {
  static uint32_t last = 0;
  if (now - last < 200) return;
  float dt = (now - last) / 1000.0f;
  last = now;
  float lrl = (float)CHB_LRL_BPM;
  float sensor = lrl + rrDemand * (CHB_URL_BPM - lrl);
  float step = sensor - chbRate;
  float up = RR_UP_BPM_PER_S * dt, down = RR_DOWN_BPM_PER_S * dt;
  chbRate += (step > up) ? up : (step < -down ? -down : step);
  chbRate = constrain(chbRate, lrl, (float)CHB_URL_BPM);
  chbIntervalMs = (uint32_t)(60000.0f / chbRate + 0.5f);
}

// ---------- Start / stop ----------
void chbOutputsOff() {
  chbSpikeHold = false;
  setHumanSignal1(false);
  setHumanSignal2(false);
  pmPulseA = pmPulseV = false;
  pmSpikeOn = false;
  dacWrite(paceOutPin, PACE_IDLE_DAC);
  digitalWrite(PaceLED, LOW);
  digitalWrite(SenseLED, LOW);
  pmPaceLedOn = pmSenseLedOn = false;
}

void chbStart(uint32_t now) {
  chbActive = true;
  pmPWinMinMs = CHB_PVARP_MS;                    // ECG P fallback: P waves can come soon after the T
  pmPWinQtcMs = CHB_QTC_MS;
  pmPWinExtraMs = 0.0f;
  pmPWindowAfterR = CHB_PVARP_MS;
  chbPacing = chbPacerOn;
  chbRate = (float)CHB_LRL_BPM;
  chbIntervalMs = 60000UL / CHB_LRL_BPM;
  chbLastA = now - 1000;
  chbLastV = now - 1000;
  chbApAt = now - 1000;
  pmLastAEvent = now;
  pmLastVEvent = now - CHB_URI_MS;
  pmLastR = now - PM_V_REFRACT_MS;
  chbNextAPace = now + chbIntervalMs;            // give the heart one full interval first
  chbAvPending = false;
  chbLeadActive = false;
  mbLeadPending = false;
  chbHavePrevA = chbHavePrevV = false;
  chbAIntervalMs = chbVIntervalMs = 0.0f;
  chbInhibited = chbEscapes = chbPvarpAs = chbHeldAtUtr = 0;
  pmASensed = pmAPaced = pmVSensed = pmVPaced = 0;
  pmEmitMode(now, "MD", chbPacerOn ? PM_DDD : PM_OFF);
}

void chbStop(uint32_t now) {
  chbActive = false;
  chbAvPending = false;
  chbOutputsOff();
  if (caseMode != PM_CASE && caseMode != MB_CASE) pmEmitMode(now, "MD", PM_OFF);
}

// ---------- Called for every ECG sample (every 4 ms) from caseTick, after pacemakerTick ----------
void completeHeartBlockTick(uint32_t now, uint16_t mv) {
  bool want = (caseMode == CHB_CASE);
  if (want && !chbActive) chbStart(now);
  if (!want && chbActive) chbStop(now);
  if (!chbActive) return;

  // 2nd sample of the ventricular spike: pmOutputsTick (in pacemakerTick, just before) took it down
  // after the 1st sample; put it up once more, it comes down again on the next tick.
  if (chbSpikeHold) {
    chbSpikeHold = false;
    if (chbPacing) {
      dacWrite(paceOutPin, CHB_SPIKE_DAC_V);
      pmSpikeOn = true;
    }
  }

  // Pacemaker switched on / off on the website (off: no pulses, only the rates are measured)
  if (chbPacing != chbPacerOn) {
    chbPacing = chbPacerOn;
    if (!chbPacing) chbOutputsOff();
    chbAvPending = false;
    chbNextAPace = now + chbIntervalMs;
    pmEmitMode(now, "MD", chbPacing ? PM_DDD : PM_OFF);
  }
  chbRateTick(now);

  // Ventricular channel: R waves from the ECG detector (her narrow escape QRS).
  // The detector ignores 300 ms after our own V pace (pmLastR), so a paced QRS is not "sensed".
  if (pmDetected == 1) chbOnVs(now);

  // Atrial channel: the lead pulse when it is wired, else the ECG P detector
  if (mbLeadPending) {
    mbLeadPending = false;
    uint32_t ago = millis() - mbLeadAtMs;        // usually 0..4 ms
    uint32_t at = now - min(ago, (uint32_t)20);
    chbLeadActive = true;
    chbLeadLastSeen = now;
    mbLeadCount++;
    if (at - chbApAt >= CHB_LEAD_AP_MS) chbOnAs(now, at);   // not the P we just paced
  }
  if (chbLeadActive && now - chbLeadLastSeen > CHB_LEAD_TIMEOUT_MS) chbLeadActive = false;
  if (pmDetected == 2 && !chbLeadActive && now - chbApAt > CHB_ECG_P_AFTER_AP_MS) chbOnAs(now, now - PM_P_DETECT_LAG);
  if (!chbPacing) return;

  // AV delay over and no QRS: pace the ventricle, but never within 500 ms of the last ventricular beat
  if (chbAvPending && (int32_t)(now - chbAvDue) >= 0 && !pmPulseA && !pmPulseV) {
    if (now - chbLastV >= CHB_URI_MS) {
      chbPaceVentricle(now);
    } else if (!chbHeldLogged) {
      chbHeldLogged = true;
      chbHeldAtUtr++;
      chbNote(now, 'H', now - chbLastV);
    }
  }

  // No atrial beat for one pacing interval: pace the atrium (then the ventricle 180 ms later)
  if ((int32_t)(now - chbNextAPace) >= 0 && !chbAvPending && !pmPulseA && !pmPulseV) chbPaceAtrium(now);
}

// ---------- Called from loop(): decision lines + status for the website twice a second ----------
//   event "pacer": {"case":3,"mode":"DDDR"|"OFF","lrl":60,"url":120,"sav":150,"pav":180,"on":0|1,"pvarp":300,
//                   "lead":0|1,"apPct":..,"vpPct":..,"aRate":..,"vRate":..,"rate":<pacing rate BPM>,
//                   "sensor":<BPM>,"interval":<ms>,"inhibited":n,"escapes":n,"held":n,"d":..,"dSweat":..,"dTemp":..,"dBp":..}
void chbPrintDecisions() {
  while (chbLogTail != chbLogHead) {
    ChbLog e = chbLog[chbLogTail];
    chbLogTail = (chbLogTail + 1) % CHB_LOG_N;
    if (!PACER_LOG) continue;
    switch (e.code) {
      case 'V': Serial.printf("[chb] %lu VP: no QRS %lu ms after the P\n", (unsigned long)e.t, (unsigned long)e.ms); break;
      case 'A': Serial.printf("[chb] %lu VP: no QRS %lu ms after our atrial pace\n", (unsigned long)e.t, (unsigned long)e.ms); break;
      case 'I': Serial.printf("[chb] %lu NO VP: her own QRS %lu ms after the atrial beat\n", (unsigned long)e.t, (unsigned long)e.ms); break;
      case 'E': Serial.printf("[chb] %lu escape QRS (no atrial beat waiting)\n", (unsigned long)e.t); break;
      case 'P': Serial.printf("[chb] %lu P in PVARP (%lu ms after the QRS), not tracked\n", (unsigned long)e.t, (unsigned long)e.ms); break;
      case 'H': Serial.printf("[chb] %lu VP held for the upper rate (%lu ms after the last QRS)\n", (unsigned long)e.t, (unsigned long)e.ms); break;
    }
  }
}

void chbReportUpdate() {
  chbPrintDecisions();
  static unsigned long lastStatus = 0;
  if (millis() - lastStatus < 500) return;
  lastStatus = millis();
  if (!chbActive) return;

  uint32_t aTotal = pmAPaced + pmASensed, vTotal = pmVPaced + pmVSensed;
  float apPct = aTotal ? 100.0f * pmAPaced / aTotal : 0.0f;
  float vpPct = vTotal ? 100.0f * pmVPaced / vTotal : 0.0f;
  float aI = chbAIntervalMs, vI = chbVIntervalMs;
  float aRate = aI > 0.0f ? 60000.0f / aI : 0.0f;
  float vRate = vI > 0.0f ? 60000.0f / vI : 0.0f;
  float lrl = (float)CHB_LRL_BPM;
  float sensor = lrl + rrDemand * (CHB_URL_BPM - lrl);
  char msg[420];
  int len = snprintf(msg, sizeof(msg),
                     "[\"pacer\",{\"case\":3,\"mode\":\"%s\",\"lrl\":%lu,\"url\":%lu,\"sav\":%lu,\"pav\":%lu,"
                     "\"on\":%d,\"pvarp\":%lu,\"lead\":%d,\"apPct\":%.1f,\"vpPct\":%.1f,\"aRate\":%.1f,\"vRate\":%.1f,"
                     "\"rate\":%.1f,\"sensor\":%.1f,\"interval\":%lu,\"inhibited\":%lu,\"escapes\":%lu,\"held\":%lu,"
                     "\"d\":%.3f,\"dSweat\":%.3f,\"dTemp\":%.3f,\"dBp\":%.3f}]",
                     chbPacerOn ? "DDDR" : "OFF", (unsigned long)CHB_LRL_BPM, (unsigned long)CHB_URL_BPM,
                     (unsigned long)CHB_SAV_MS, (unsigned long)CHB_PAV_MS,
                     chbPacerOn ? 1 : 0, (unsigned long)CHB_PVARP_MS, chbLeadActive ? 1 : 0,
                     apPct, vpPct, aRate, vRate, chbRate, sensor, (unsigned long)chbIntervalMs,
                     (unsigned long)chbInhibited, (unsigned long)chbEscapes, (unsigned long)chbHeldAtUtr,
                     rrDemand, rrSweatN, rrTempN, rrLowBpN);
  if (socketOnline()) socketIO.sendEVENT(msg, len);
  static unsigned long lastLine = 0;
  if (PACER_LOG && millis() - lastLine >= 5000) {
    lastLine = millis();
    Serial.printf("[chb] pacing %.0f BPM, A %.0f BPM, V %.0f BPM, A paced %.0f%%, V paced %.0f%%, "
                  "no VP (own QRS) %lu, escape QRS %lu, held %lu, %s\n",
                  chbRate, aRate, vRate, apPct, vpPct, (unsigned long)chbInhibited, (unsigned long)chbEscapes,
                  (unsigned long)chbHeldAtUtr, chbPacerOn ? "pacer on" : "pacer OFF");
  }
}

// ---------- Website switch: part of event "pacerConfig" ----------
//   {"chbOn":true|false} (Network.ino passes every pacerConfig here)
void chbOnConfigEvent(const char *json) {
  const char *o = strstr(json, "\"chbOn\":");
  if (!o) return;
  bool on = strncmp(o + 8, "true", 4) == 0;
  if (on == chbPacerOn) return;
  chbPacerOn = on;
  pmASensed = pmAPaced = pmVSensed = pmVPaced = 0;  // paced % starts over
  if (PACER_LOG) Serial.printf("[chb] pacemaker %s\n", chbPacerOn ? "on" : "off");
}
