// Case 3: Complete heart block, 3rd degree AV block (Human Mode4_CompleteHeartBlock.ino).
// Dual chamber pacemaker in DDDR mode, settings from the case study
// mode4-ecg/CaseStudy_Complete_Heart_block.pdf
// (Akbarzadeh MA et al. Pseudofusion in a dual chamber pacemaker: Is this pacemaker working properly?
//  J Arrhythm 2015, doi:10.1016/j.joa.2015.09.003):
//   * 57-year-old woman, complete heart block with bradycardia, Medtronic Relia dual chamber pacemaker.
//   * Programmed DDDR, lower rate 60 BPM, paced AV interval 180 ms, sensed AV interval 150 ms,
//     post atrial ventricular blanking (PAVBP) 60 ms, outputs 3.5 V / 3.5 V at 0.4 ms,
//     sensitivity A 0.5 mV / V 2.8 mV.
//   * Ventricular safety pacing (VSP) on: a ventricular sense after the blanking and inside the
//     VSP window after an ATRIAL PACE gives a ventricular pace at the end of the window: 110 ms.
//   * Her rhythm was an accelerated junctional rhythm close to the pacing rate, so the atrial pace
//     and her own QRS came together: safety paces that fell in her refractory period (no capture)
//     and spikes on her own QRS (pseudofusion). Raising the lower rate to 65 BPM gave A-V
//     sequential pacing and it went away.
//
// Website settings (event "pacerConfig", {"chbLrl":60|65,"chbVsp":true|false,"chbOn":true|false}):
//   * Case day 1 (chbLrl 60, the default): what was programmed first. Shows the pseudofusion.
//   * Case fix   (chbLrl 65): what the doctors changed it to. A-V sequential pacing.
//   * VSP on/off (on in the case), pacemaker on/off (off = complete heart block with no help).
//
// Project defaults (not in the paper; the website card shows the same numbers):
//   * Upper tracking rate and upper sensor rate 120 BPM (pacemaker_vitals_parameters.md says 120-130).
//   * Rate response (the "R" of DDDR): the same demand index D as case 1,
//     sensor rate = LRL + D x (120 - LRL), ramping +5 / -2 BPM per s.
//   * PVARP 250 ms: an atrial sense this soon after a ventricular event is not tracked.
//   * Timing: atrial based (AP at the last atrial event + pacing interval). A ventricular sense with
//     no atrial event before it (her junctional beat) restarts the V-A interval (interval - 180 ms).
//   * Atrial sensing through the atrial lead wire (Human GPIO14 -> GPIO16), like case 2; the ECG
//     P detector is the fallback when the wire sends nothing for 3 s.
//
// Shares with Mode1_SickSinus.ino: the ECG detector (pmDetected), pulse outputs (pmPulse /
// pmOutputsTick), the "pace" event queue, the counters, and the demand index (rrDemand ...).
// Shares with Mode2_MobitzII.ino: the atrial lead input (mbLeadPending / mbLeadAtMs).

const int CHB_CASE = 3;                          // website case "Complete heart block"

// ---------- Settings from the case study ----------
const uint32_t CHB_LRL_CASE_BPM = 60;            // programmed first
const uint32_t CHB_LRL_FIX_BPM  = 65;            // what fixed the pseudofusion
const uint32_t CHB_PAV_MS       = 180;           // paced AV interval
const uint32_t CHB_SAV_MS       = 150;           // sensed AV interval
const uint32_t CHB_PAVBP_MS     = 60;            // post atrial ventricular blanking
const uint32_t CHB_VSP_MS       = 110;           // ventricular safety pace, ms after the atrial pace

// ---------- Project defaults ----------
const uint32_t CHB_URL_BPM      = 120;           // upper tracking rate = upper sensor rate
const uint32_t CHB_PVARP_MS     = 250;
const uint32_t CHB_A_REFRACT_MS = 300;           // no new atrial event this soon after the last one
const uint32_t CHB_LEAD_TIMEOUT_MS = 3000;
const uint32_t CHB_ECG_P_AFTER_AP_MS = 150;      // ECG fallback: a "P" this soon after our AP is the paced P
const float    CHB_QTC_MS       = 430.0f;        // her junctional beats (same as the Human model)
const uint32_t CHB_URI_MS       = 60000UL / CHB_URL_BPM;

volatile uint32_t chbLrlBpm = CHB_LRL_CASE_BPM;  // website switch
volatile bool     chbVspOn  = true;
volatile bool     chbPacerOn = true;

// ---------- State (ecgSampleTask only, except what loop() reads for the report) ----------
bool     chbActive = false;
bool     chbPacing = false;                      // chbActive && chbPacerOn when the tick last ran
float    chbRate = CHB_LRL_CASE_BPM;             // pacing rate now (BPM), rate response
volatile uint32_t chbIntervalMs = 1000;
uint32_t chbNextAPace = 0;
uint32_t chbLastA = 0, chbLastV = 0;             // last atrial / ventricular event (own or paced)
uint32_t chbApAt = 0;                            // last atrial pace
bool     chbAvPending = false, chbAvPaced = false, chbVspPending = false;
uint32_t chbAvDue = 0;
bool     chbLeadActive = false;
uint32_t chbLeadLastSeen = 0;
uint32_t chbPrevA = 0, chbPrevV = 0;
bool     chbHavePrevA = false, chbHavePrevV = false;
volatile float chbAIntervalMs = 0.0f, chbVIntervalMs = 0.0f;
volatile uint32_t chbVspCount = 0;               // safety paces
volatile uint32_t chbBlankedVs = 0;              // QRS inside the 60 ms blanking (not seen by the device)
volatile uint32_t chbPvarpAs = 0;                // P waves inside PVARP (not tracked)
volatile uint32_t chbHeldAtUtr = 0;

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
void chbOnAs(uint32_t now, uint32_t at) {
  if (at - chbLastV < CHB_PVARP_MS) { chbPvarpAs++; return; }      // inside PVARP: not tracked
  if (at - chbLastA < CHB_A_REFRACT_MS) return;
  chbLastA = at;
  pmLastAEvent = at;
  chbNextAPace = at + chbIntervalMs;
  chbAvPending = true;
  chbAvPaced = false;
  chbVspPending = false;
  chbAvDue = at + CHB_SAV_MS;
  chbARate(at);
  pmASensed++;
  pmSenseLed(now);
  pmEmitMode(at, "AS", PM_DDD);
}

void chbPaceAtrium(uint32_t now) {
  pmPulse(now, true);
  chbLastA = now;
  chbApAt = now;
  pmLastAEvent = now;
  chbNextAPace = now + chbIntervalMs;            // atrial based timing
  chbAvPending = true;
  chbAvPaced = true;
  chbVspPending = false;
  chbAvDue = now + CHB_PAV_MS;
  chbARate(now);
  pmAPaced++;
  pmEmitMode(now, "AP", PM_DDD);
}

void chbPaceVentricle(uint32_t now) {
  pmPulse(now, false);
  chbLastV = now;
  pmLastVEvent = now;
  pmSetPWindow(now - pmLastR, true);
  pmLastR = now;                                 // its wide QRS is not a new own beat
  if (chbVspPending) chbVspCount++;
  chbVspPending = false;
  chbAvPending = false;
  chbVRate(now);
  pmVPaced++;
  pmEmitMode(now, "VP", PM_DDD);
}

void chbOnVs(uint32_t now) {
  if (chbAvPending && chbAvPaced) {
    uint32_t since = now - chbApAt;
    if (since < CHB_PAVBP_MS) { chbBlankedVs++; return; }    // blanked: the device does not see it
    if (chbVspOn && since <= CHB_VSP_MS) {                    // safety window: pace at its end
      if (!chbVspPending) {
        chbVspPending = true;
        chbAvDue = chbApAt + CHB_VSP_MS;
        pmVSensed++;
        pmSenseLed(now);
        pmEmitMode(now, "VS", PM_DDD);
      }
      return;
    }
  }
  if (!chbAvPending) chbNextAPace = now + chbIntervalMs - CHB_PAV_MS;   // V with no atrial event before it
  chbAvPending = false;
  chbVspPending = false;
  chbLastV = now;
  pmLastVEvent = now;
  chbVRate(now);
  pmVSensed++;
  pmSenseLed(now);
  pmEmitMode(now, "VS", PM_DDD);
}

// ---------- Rate response (DDDR), every 200 ms of ECG time ----------
void chbRateTick(uint32_t now) {
  static uint32_t last = 0;
  if (now - last < 200) return;
  float dt = (now - last) / 1000.0f;
  last = now;
  float lrl = (float)chbLrlBpm;
  float sensor = lrl + rrDemand * (CHB_URL_BPM - lrl);
  float step = sensor - chbRate;
  float up = RR_UP_BPM_PER_S * dt, down = RR_DOWN_BPM_PER_S * dt;
  chbRate += (step > up) ? up : (step < -down ? -down : step);
  chbRate = constrain(chbRate, lrl, (float)CHB_URL_BPM);
  chbIntervalMs = (uint32_t)(60000.0f / chbRate + 0.5f);
}

// ---------- Start / stop ----------
void chbOutputsOff() {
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
  chbRate = (float)chbLrlBpm;
  chbIntervalMs = 60000UL / chbLrlBpm;
  chbLastA = now;
  chbLastV = now - CHB_URI_MS;
  chbApAt = now - 1000;
  pmLastAEvent = now;
  pmLastVEvent = now - CHB_URI_MS;
  pmLastR = now - PM_V_REFRACT_MS;
  chbNextAPace = now + chbIntervalMs;            // give the heart one full interval first
  chbAvPending = chbAvPaced = chbVspPending = false;
  chbLeadActive = false;
  mbLeadPending = false;
  chbHavePrevA = chbHavePrevV = false;
  chbAIntervalMs = chbVIntervalMs = 0.0f;
  chbVspCount = chbBlankedVs = chbPvarpAs = chbHeldAtUtr = 0;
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

  // Pacemaker switched off on the website: no pulses, only the rates are measured
  if (chbPacing != chbPacerOn) {
    chbPacing = chbPacerOn;
    if (!chbPacing) chbOutputsOff();
    chbAvPending = chbVspPending = false;
    chbNextAPace = now + chbIntervalMs;
    pmEmitMode(now, "MD", chbPacing ? PM_DDD : PM_OFF);
  }
  chbRateTick(now);

  // Ventricular channel: R waves from the ECG detector (her narrow junctional QRS)
  if (pmDetected == 1) {
    if (chbPacing) chbOnVs(now);
    else { chbLastV = now; chbVRate(now); pmVSensed++; pmEmitMode(now, "VS", PM_OFF); }
  }

  // Atrial channel: the lead pulse when it is wired, else the ECG P detector
  bool aSeen = false;
  uint32_t aAt = 0;
  if (mbLeadPending) {
    mbLeadPending = false;
    uint32_t ago = millis() - mbLeadAtMs;        // usually 0..4 ms
    aAt = now - min(ago, (uint32_t)20);
    chbLeadActive = true;
    chbLeadLastSeen = now;
    mbLeadCount++;
    aSeen = true;
  }
  if (chbLeadActive && now - chbLeadLastSeen > CHB_LEAD_TIMEOUT_MS) chbLeadActive = false;
  if (pmDetected == 2 && !chbLeadActive && now - chbApAt > CHB_ECG_P_AFTER_AP_MS) {
    aSeen = true;
    aAt = now - PM_P_DETECT_LAG;
  }
  if (aSeen) {
    if (chbPacing) chbOnAs(now, aAt);
    else if (aAt - chbLastA >= CHB_A_REFRACT_MS) { chbLastA = aAt; chbARate(aAt); pmASensed++; pmEmitMode(aAt, "AS", PM_OFF); }
  }
  if (!chbPacing) return;

  // AV interval (or safety window) over, no QRS: pace the ventricle, within the upper tracking rate.
  // A safety pace goes out at 110 ms whatever the rate (that is its job).
  if (chbAvPending && (int32_t)(now - chbAvDue) >= 0 && !pmPulseA && !pmPulseV) {
    if (chbVspPending || now - chbLastV >= CHB_URI_MS) {
      chbPaceVentricle(now);
    } else if (now - chbAvDue < ECG_SAMPLE_MS) {
      chbHeldAtUtr++;
    }
  }

  // Pacing interval over with no atrial event: pace the atrium
  if ((int32_t)(now - chbNextAPace) >= 0 && !chbAvPending && !pmPulseA && !pmPulseV) chbPaceAtrium(now);
}

// ---------- Called from loop(): status for the website twice a second ----------
//   event "pacer": {"case":3,"mode":"DDDR"|"OFF","lrl":60|65,"url":120,"sav":150,"pav":180,"pavbp":60,"vspMs":110,
//                   "vsp":0|1,"on":0|1,"pvarp":250,"lead":0|1,"apPct":..,"vpPct":..,"aRate":..,"vRate":..,
//                   "rate":<pacing rate BPM>,"sensor":<BPM>,"interval":<ms>,"vspCount":n,"blanked":n,"held":n,
//                   "d":..,"dSweat":..,"dTemp":..,"dBp":..}
void chbReportUpdate() {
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
  float lrl = (float)chbLrlBpm;
  float sensor = lrl + rrDemand * (CHB_URL_BPM - lrl);
  char msg[480];
  int len = snprintf(msg, sizeof(msg),
                     "[\"pacer\",{\"case\":3,\"mode\":\"%s\",\"lrl\":%lu,\"url\":%lu,\"sav\":%lu,\"pav\":%lu,\"pavbp\":%lu,\"vspMs\":%lu,"
                     "\"vsp\":%d,\"on\":%d,\"pvarp\":%lu,\"lead\":%d,\"apPct\":%.1f,\"vpPct\":%.1f,\"aRate\":%.1f,\"vRate\":%.1f,"
                     "\"rate\":%.1f,\"sensor\":%.1f,\"interval\":%lu,\"vspCount\":%lu,\"blanked\":%lu,\"held\":%lu,"
                     "\"d\":%.3f,\"dSweat\":%.3f,\"dTemp\":%.3f,\"dBp\":%.3f}]",
                     chbPacerOn ? "DDDR" : "OFF", (unsigned long)chbLrlBpm, (unsigned long)CHB_URL_BPM,
                     (unsigned long)CHB_SAV_MS, (unsigned long)CHB_PAV_MS, (unsigned long)CHB_PAVBP_MS, (unsigned long)CHB_VSP_MS,
                     chbVspOn ? 1 : 0, chbPacerOn ? 1 : 0, (unsigned long)CHB_PVARP_MS, chbLeadActive ? 1 : 0,
                     apPct, vpPct, aRate, vRate, chbRate, sensor, (unsigned long)chbIntervalMs,
                     (unsigned long)chbVspCount, (unsigned long)chbBlankedVs, (unsigned long)chbHeldAtUtr,
                     rrDemand, rrSweatN, rrTempN, rrLowBpN);
  if (socketOnline()) socketIO.sendEVENT(msg, len);
  if (PACER_LOG && !ECG_SERIAL_PLOT) {
    Serial.printf("[chb] LRL %lu, pacing %.0f BPM, A %.0f BPM, V %.0f BPM, A paced %.0f%%, V paced %.0f%%, VSP %lu, blanked QRS %lu, %s\n",
                  (unsigned long)chbLrlBpm, chbRate, aRate, vRate, apPct, vpPct, (unsigned long)chbVspCount,
                  (unsigned long)chbBlankedVs, chbPacerOn ? "pacer on" : "pacer OFF");
  }
}

// ---------- Website switch: part of event "pacerConfig" ----------
//   {"chbLrl":60|65,"chbVsp":true|false,"chbOn":true|false} (Network.ino passes every pacerConfig here)
void chbOnConfigEvent(const char *json) {
  bool changed = false;
  const char *l = strstr(json, "\"chbLrl\":");
  if (l) {
    int v = atoi(l + 9);
    uint32_t lrl = (v == (int)CHB_LRL_FIX_BPM) ? CHB_LRL_FIX_BPM : CHB_LRL_CASE_BPM;
    if (lrl != chbLrlBpm) { chbLrlBpm = lrl; changed = true; }
  }
  const char *s = strstr(json, "\"chbVsp\":");
  if (s) {
    bool on = strncmp(s + 9, "true", 4) == 0;
    if (on != chbVspOn) { chbVspOn = on; changed = true; }
  }
  const char *o = strstr(json, "\"chbOn\":");
  if (o) {
    bool on = strncmp(o + 8, "true", 4) == 0;
    if (on != chbPacerOn) { chbPacerOn = on; changed = true; }
  }
  if (!changed) return;
  pmASensed = pmAPaced = pmVSensed = pmVPaced = 0;  // paced % starts over for the new setting
  chbVspCount = chbBlankedVs = 0;
  if (PACER_LOG || !ECG_SERIAL_PLOT) {
    Serial.printf("[chb] settings: lower rate %lu, VSP %s, pacemaker %s\n", (unsigned long)chbLrlBpm,
                  chbVspOn ? "on" : "off", chbPacerOn ? "on" : "off");
  }
}
