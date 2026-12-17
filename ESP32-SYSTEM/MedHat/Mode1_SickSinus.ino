// Case 1: Sick sinus syndrome, dual chamber pacemaker (Human Mode2_SickSinus.ino).
// Settings from the case study mode2-ecg/CaseStudy_Mode_2.pdf
// (Tan et al., Front. Cardiovasc. Med. 2023, doi:10.3389/fcvm.2023.1328898):
//   * p.2-3: dual chamber pacemaker, atrial lead in the right atrial appendage, ventricular lead in the RV.
//   * p.3: programmed AAI <-> DDD, lower rate 60 BPM.
//   * p.2: own PR 230 ms (1st degree AV block), every P is conducted.
//   * p.3: at follow-up the atrium was paced 39.1 % of beats, the ventricle 4.98 %.
// Project defaults, not in the paper (the website card shows the same numbers):
//   * AV delay 250 ms, longer than his own PR, so his own conduction wins (keeps V pacing low).
//   * Upper (sensor) rate 120 BPM: the paper saw AV Wenckebach with the atrium paced at 150 BPM,
//     so the paced rate stays well below that (pacemaker_vitals_parameters.md, Case 1).
//   * AAI -> DDD when 2 of the last 4 atrial beats get no QRS, back to AAI after 4 conducted in a row.
//
// Rate response (pacemaker_vitals_parameters.md): the 3 pots are a "virtual sensor" for the body's demand.
//   D = 0.5*sweat + 0.3*tempNorm + 0.2*lowBP          each part 0..1
//     sweat    = sweat % / 100
//     tempNorm = 0 at 36.5 degC .. 1 at 39 degC or more
//     lowBP    = 0 at 110 mmHg .. 1 at 80 mmHg or less (only LOW pressure raises the rate)
//   sensorRate = LRL + D * (URL - LRL) = 60 .. 120 BPM
//   The pacing rate follows the sensor rate at most 5 BPM/s up and 2 BPM/s down
//   (a real device also ramps its rate), and the escape interval is 60000 / pacing rate.
//   With the pots at rest D = 0, so the device is a plain AAI at 60 BPM (1000 ms).
//
// Only active while caseMode == PM_CASE:
//   AAI  No atrial beat for one pacing interval (1000 ms at rest, down to 500 ms at 120 BPM)
//        -> pace the atrium (8 ms pulse on GPIO19 -> Human GPIO21).
//        An own P wave inhibits the pacer and restarts the interval.
//   DDD  The same, and after every atrial beat wait the AV delay for a QRS.
//        No QRS -> pace the ventricle (8 ms pulse on GPIO18 -> Human GPIO22).
//   Every pulse also puts a spike on the ECG line (DAC GPIO25), so it shows on the website ECG.
//
// Sensing on the GPIO33 samples (250 Hz):
//   R wave: above half of the recent R heights.
//   P wave: small bump, only looked for after the T wave of the last beat.
//   A missed P is placed one PR before its R. After our own pulse the input is blanked for 50 ms.
//
// Runs inside ecgSampleTask (every 4 ms), so WiFi can't delay a pulse.
// Times are ECG sample times (EcgSample.t), the clock the website plots.

const int PM_CASE = 1;                          // website case "Sick sinus"

// ---------- Settings from the case study ----------
const uint32_t PM_LOWER_RATE_BPM = 60;          // lower rate, page 3
const uint32_t PM_PR_MS          = 230;         // patient's own PR, page 2

// ---------- Project defaults (not in the paper) ----------
const uint32_t PM_AV_DELAY_MS    = 250;
const uint32_t PM_UPPER_RATE_BPM = 120;         // upper sensor rate, also the upper limit for V pacing
const int      PM_TO_DDD_MISSES  = 2;           // of the last 4 atrial beats with no QRS
const int      PM_TO_AAI_RUN     = 4;           // conducted atrial beats in a row

const uint32_t PM_LRI_MS = 60000UL / PM_LOWER_RATE_BPM;   // 1000 ms between atrial beats at most (at rest)
const uint32_t PM_URI_MS = 60000UL / PM_UPPER_RATE_BPM;   //  500 ms between beats at least

// ---------- Rate response (project design, pacemaker_vitals_parameters.md) ----------
const float RR_W_SWEAT       = 0.5f;            // weights of the demand index D
const float RR_W_TEMP        = 0.3f;
const float RR_W_LOW_BP      = 0.2f;
const float RR_TEMP_FROM_C   = 36.5f;           // tempNorm = 0 here ...
const float RR_TEMP_TO_C     = 39.0f;           // ... and 1 here or above
const float RR_BP_FROM_MMHG  = 110.0f;          // lowBP = 0 here or above ...
const float RR_BP_TO_MMHG    = 80.0f;           // ... and 1 here or below
const float RR_UP_BPM_PER_S   = 5.0f;           // pacing rate ramps up at most this fast
const float RR_DOWN_BPM_PER_S = 2.0f;           // ... and down at most this fast
const uint32_t RR_UPDATE_MS   = 200;            // same pace as the pot readings

// ---------- Pulse and sensing details ----------
const uint32_t PM_PULSE_MS       = 8;           // two sample ticks, so the spike is always sampled
const uint8_t  PM_SPIKE_DAC_A    = 40;          // atrial pace spike on GPIO25: ~0.25 V at the node, about 1/4 of an R wave
const uint8_t  PM_SPIKE_DAC_V    = 60;          // ventricular pace spike: a bit bigger (~0.4 V), still well below an R wave
// The spike lasts one sample tick (4 ms): exactly one ECG sample shows it, a thin marker that
// the website BPM and our own R sensing both ignore (they skip one-sample spikes).
const uint32_t PM_BLANK_MS       = 50;          // ignore the ECG right after our pulse (spike is 8 ms)
const uint32_t PM_R_PEAK_MS      = 25;          // QRS onset -> where we detect the R
const uint32_t PM_V_WAIT_MS      = PM_AV_DELAY_MS + 40;   // AV delay + detection lag of the R
const uint32_t PM_V_REFRACT_MS   = 300;         // after an R (or V pace): no new R (T wave)
const uint32_t PM_A_REFRACT_MS   = 400;         // after an atrial beat: no new P
const uint32_t PM_P_AFTER_R_MS   = 500;         // P sensing opens at least this long after an R
const float    PM_QTC_MS         = 470.0f;      // QTc on his telemetry (same as the Human model), to skip the T wave
const uint32_t PM_P_DETECT_LAG   = 42;          // P onset -> where we detect it (averaging + 3 samples above)
const float    PM_MIN_R_MV       = 300.0f;      // R threshold floor (mV above baseline)
const float    PM_MIN_P_MV       = 45.0f;       // P threshold floor (his P is ~80 mV at the node)
const float    PM_MIN_R_HEIGHT   = 600.0f;      // never let the learned R height fall below this
const float    PM_P_OF_R         = 0.05f;       // P threshold = 5 % of the R height (P is ~8 %)
const uint32_t PM_LED_MS         = 60;

const uint8_t PM_OFF = 0, PM_AAI = 1, PM_DDD = 2;
const char *PM_MODE_NAMES[3] = { "OFF", "AAI", "DDD" };

// ---------- State (only touched by ecgSampleTask, except the counters read by loop) ----------
volatile uint8_t pmMode = PM_OFF;
volatile uint32_t pmIntervalMs = PM_LRI_MS;   // current escape interval = 60000 / pacing rate (set by rateResponseUpdate)
float    rrDemand = 0.0f;                     // D, 0..1
float    rrSweatN = 0.0f, rrTempN = 0.0f, rrLowBpN = 0.0f;   // the three parts of D, 0..1
float    rrSensorRate = PM_LOWER_RATE_BPM;    // BPM the sensors ask for
float    rrPacingRate = PM_LOWER_RATE_BPM;    // BPM the pacemaker uses now (ramps toward the sensor rate)
uint32_t pmNextAPace = 0;        // atrial pace is due at this time
uint32_t pmLastAEvent = 0;       // last atrial beat (own or paced)
uint32_t pmLastVEvent = 0;       // last ventricular beat (own or paced)
uint32_t pmLastR = 0;            // last R wave or ventricular pace (refractory)
uint32_t pmPWindowAfterR = PM_P_AFTER_R_MS;   // P sensing opens this long after the last R (past its T wave)
// How pmSetPWindow places that window. Set by whichever case's pacemaker is running
// (these values for case 1, Mode2_MobitzII.ino sets its own on start).
uint32_t pmPWinMinMs   = PM_P_AFTER_R_MS;     // never earlier than this after an R
float    pmPWinQtcMs   = PM_QTC_MS;           // QTc of the patient's own beats
float    pmPWinExtraMs = 60.0f;               // margin after the end of the T wave
int      pmDetected    = 0;                   // last pmDetect result (1 R, 2 P), read by Mode2_MobitzII.ino
uint32_t pmBlankUntil = 0;
bool     pmAWaiting = false;     // the last atrial beat still waits for its QRS
uint8_t  pmHistory = 0;          // last 4 atrial beats, bit = 1 when no QRS followed
int      pmConductedRun = 0;

bool     pmPulseA = false, pmPulseV = false;
uint32_t pmPulseEnd = 0;
bool     pmSpikeOn = false;      // the GPIO25 spike is up (cleared on the next tick)
uint32_t pmPaceLedOff = 0, pmSenseLedOff = 0;
bool     pmPaceLedOn = false, pmSenseLedOn = false;

// ECG detector
float    pmBase = -1.0f;         // baseline (mV)
float    pmRHeight = 0.0f;       // running R height above baseline
float    pmRMax = 0.0f;
bool     pmMeasuringR = false;
uint16_t pmAvg[4] = { 0, 0, 0, 0 };   // 4-sample moving average (16 ms) against ADC noise
uint16_t pmRaw[3] = { 0, 0, 0 };      // last 3 raw samples: median kills single-sample ADC spikes
int      pmRawIdx = 0;
uint32_t pmPendingAS = 0;              // time of a sensed P that still waits for its QRS (AAI)
bool     pmHavePendingAS = false;
uint32_t pmPrevNextAPace = 0;          // pace time before that P, used if the P was only noise
int      pmAvgIdx = 0;
int      pmPAbove = 0;

// Counters for the pacing percentages (like the device check in the paper)
volatile uint32_t pmASensed = 0, pmAPaced = 0, pmVSensed = 0, pmVPaced = 0;

// Events for loop() to send to the website
struct PmEvent {
  uint32_t t;
  char ev[3];        // "AP" atrial pace, "VP" ventricular pace, "AS" own P, "VS" own QRS, "MD" mode change
  uint8_t mode;
};
QueueHandle_t pmEvents;

void pmEmitMode(uint32_t t, const char *ev, uint8_t mode) {
  PmEvent e;
  e.t = t;
  e.ev[0] = ev[0]; e.ev[1] = ev[1]; e.ev[2] = 0;
  e.mode = mode;
  xQueueSend(pmEvents, &e, 0);
}

void pmEmit(uint32_t t, const char *ev) {
  pmEmitMode(t, ev, pmMode);
}

void pacemakerSetup() {
  pmEvents = xQueueCreate(32, sizeof(PmEvent));
}

// ---------- Outputs ----------
void pmPulse(uint32_t now, bool atrium) {
  if (atrium) { setHumanSignal1(true); pmPulseA = true; }
  else        { setHumanSignal2(true); pmPulseV = true; }
  pmPulseEnd = now + PM_PULSE_MS;
  dacWrite(paceOutPin, atrium ? PM_SPIKE_DAC_A : PM_SPIKE_DAC_V);
  pmSpikeOn = true;
  pmBlankUntil = now + PM_BLANK_MS;
  digitalWrite(PaceLED, HIGH);
  pmPaceLedOn = true;
  pmPaceLedOff = now + PM_LED_MS;
}

void pmSenseLed(uint32_t now) {
  digitalWrite(SenseLED, HIGH);
  pmSenseLedOn = true;
  pmSenseLedOff = now + PM_LED_MS;
}

void pmOutputsTick(uint32_t now) {
  if (pmSpikeOn) {                           // one tick later: the one sample that sees the spike is taken
    dacWrite(paceOutPin, PACE_IDLE_DAC);
    pmSpikeOn = false;
  }
  if ((pmPulseA || pmPulseV) && (int32_t)(now - pmPulseEnd) >= 0) {
    setHumanSignal1(false);
    setHumanSignal2(false);
    pmPulseA = pmPulseV = false;
  }
  if (pmPaceLedOn && (int32_t)(now - pmPaceLedOff) >= 0)   { digitalWrite(PaceLED, LOW);  pmPaceLedOn = false; }
  if (pmSenseLedOn && (int32_t)(now - pmSenseLedOff) >= 0) { digitalWrite(SenseLED, LOW); pmSenseLedOn = false; }
}

// ---------- AAI <-> DDD switching ----------
void pmSetMode(uint32_t now, uint8_t m) {
  if (m == pmMode) return;
  pmMode = m;
  pmEmit(now, "MD");
}

// Called once per atrial beat, when we know whether a QRS followed it
void pmRecordConduction(uint32_t now, bool conducted) {
  pmHistory = ((pmHistory << 1) | (conducted ? 0 : 1)) & 0x0F;
  pmConductedRun = conducted ? pmConductedRun + 1 : 0;

  int misses = 0;
  for (int i = 0; i < 4; i++) misses += (pmHistory >> i) & 1;

  if (pmMode == PM_AAI && misses >= PM_TO_DDD_MISSES) {
    pmSetMode(now, PM_DDD);
  } else if (pmMode == PM_DDD && pmConductedRun >= PM_TO_AAI_RUN) {
    pmSetMode(now, PM_AAI);
    pmHistory = 0;
  }
}

// ---------- Events ----------
void pmAtrialEvent(uint32_t at) {            // own P or atrial pace at time 'at'
  pmLastAEvent = at;
  pmNextAPace = at + pmIntervalMs;
  pmAWaiting = true;
}

void pmPaceAtrium(uint32_t now) {
  pmPulse(now, true);
  pmAtrialEvent(now);
  pmAPaced++;
  pmEmit(now, "AP");
}

void pmPaceVentricle(uint32_t now) {
  pmPulse(now, false);
  pmLastVEvent = now;
  pmSetPWindow(now - pmLastR, true);
  pmLastR = now;                             // its wide QRS is not a new own beat
  pmVPaced++;
  pmEmit(now, "VP");
}

void pmOnPSensed(uint32_t now) {
  uint32_t at = now - PM_P_DETECT_LAG;
  pmPrevNextAPace = pmNextAPace;             // kept in case this "P" was only noise (no QRS after it)
  pmPendingAS = at;
  pmHavePendingAS = true;
  pmAtrialEvent(at);
  pmASensed++;
  pmSenseLed(now);
  pmEmit(at, "AS");
}

void pmOnRSensed(uint32_t now) {
  pmLastVEvent = now;
  pmVSensed++;
  pmSenseLed(now);
  pmEmit(now, "VS");

  if (pmAWaiting) {                          // the QRS of the last atrial beat: conducted
    pmAWaiting = false;
    pmHavePendingAS = false;
    pmRecordConduction(now, true);
    return;
  }
  // No atrial beat in the last few hundred ms: we missed its P wave.
  // It was PR earlier, so restart the lower rate timer from there.
  uint32_t at = now - (PM_PR_MS + PM_R_PEAK_MS);
  if ((int32_t)(at - pmLastAEvent) > (int32_t)PM_A_REFRACT_MS) {
    pmLastAEvent = at;
    pmNextAPace = at + pmIntervalMs;
    pmASensed++;
    pmEmit(at, "AS");
    pmRecordConduction(now, true);
  }
}

// The T wave gets later when the heart is slow (QT = QTc x sqrt(RR), Bazett).
// Open P sensing only after the T of this beat is over: QT + 60 ms after the R, at least 500 ms.
// A ventricular paced beat is wide and its T comes later (+40 ms QTc, like the Human model).
void pmSetPWindow(uint32_t rrMs, bool vPaced) {
  float rr = constrain((float)rrMs, 300.0f, 2000.0f);
  float qt = (pmPWinQtcMs + (vPaced ? 40.0f : 0.0f)) * sqrtf(rr / 1000.0f);
  pmPWindowAfterR = max(pmPWinMinMs, (uint32_t)(qt + pmPWinExtraMs));
}

// ---------- ECG detector: returns 1 for an R wave, 2 for a P wave, 0 for nothing ----------
int pmDetect(uint32_t now, uint16_t mv) {
  if (pmBase < 0.0f) {                       // first sample: start everything from it
    for (int i = 0; i < 4; i++) pmAvg[i] = mv;
    for (int i = 0; i < 3; i++) pmRaw[i] = mv;
    pmBase = mv;
  }
  // Median of the last 3 raw samples: one-sample spikes (seen on the real ADC) disappear
  pmRaw[pmRawIdx] = mv;
  pmRawIdx = (pmRawIdx + 1) % 3;
  uint16_t a = pmRaw[0], b = pmRaw[1], c = pmRaw[2];
  uint16_t med = max(min(a, b), min(max(a, b), c));
  pmAvg[pmAvgIdx] = med;
  pmAvgIdx = (pmAvgIdx + 1) & 3;
  float x = (pmAvg[0] + pmAvg[1] + pmAvg[2] + pmAvg[3]) / 4.0f;

  float h = x - pmBase;
  float rThr = max(PM_MIN_R_MV, 0.5f * pmRHeight);
  float pThr = max(PM_MIN_P_MV, PM_P_OF_R * pmRHeight);

  // Baseline: follows the signal between the waves, only slowly during a wave (up or down)
  float k = (fabsf(h) < pThr) ? (1.0f / 64.0f) : (1.0f / 512.0f);
  pmBase += (x - pmBase) * k;
  // Forget old R heights slowly, but never below a floor: during a long pause the P threshold
  // must not sink into the ADC noise (that made noise look like P waves and stopped the pacing)
  if (pmRHeight > PM_MIN_R_HEIGHT) pmRHeight *= 0.9995f;

  // Measure the height of the R we just found (for the adaptive threshold)
  if (pmMeasuringR) {
    if (h > pmRMax) pmRMax = h;
    if (now - pmLastR >= 60) {
      pmMeasuringR = false;
      pmRHeight = (pmRHeight <= PM_MIN_R_HEIGHT) ? max(pmRMax, PM_MIN_R_HEIGHT) : 0.75f * pmRHeight + 0.25f * pmRMax;
    }
  }

  if ((int32_t)(now - pmBlankUntil) < 0) { pmPAbove = 0; return 0; }

  if (now - pmLastR >= PM_V_REFRACT_MS && h > rThr) {
    pmSetPWindow(now - pmLastR, false);
    pmLastR = now;
    pmRMax = h;
    pmMeasuringR = true;
    pmPAbove = 0;
    return 1;
  }

  bool pWindow = now - pmLastR >= pmPWindowAfterR && now - pmLastAEvent >= PM_A_REFRACT_MS;
  if (pWindow && h > pThr && h < rThr) {
    if (++pmPAbove >= 4) { pmPAbove = 0; return 2; }   // 4 samples in a row (16 ms), not just noise
  } else {
    pmPAbove = 0;
  }
  return 0;
}

// ---------- Start / stop when the website case changes ----------
void pmStart(uint32_t now) {
  pmMode = PM_AAI;                           // the device was programmed AAI <-> DDD, starts in AAI
  pmPWinMinMs = PM_P_AFTER_R_MS;             // P window rules of this case (Mode 2 uses others)
  pmPWinQtcMs = PM_QTC_MS;
  pmPWinExtraMs = 60.0f;
  pmLastAEvent = now;
  pmNextAPace = now + pmIntervalMs;          // give the heart one full interval first
  pmLastVEvent = now - PM_URI_MS;
  pmLastR = now - PM_V_REFRACT_MS;
  pmAWaiting = false;
  pmHistory = 0;
  pmConductedRun = 0;
  pmASensed = pmAPaced = pmVSensed = pmVPaced = 0;
  pmEmit(now, "MD");
}

void pmStop(uint32_t now) {
  pmMode = PM_OFF;
  setHumanSignal1(false);
  setHumanSignal2(false);
  pmPulseA = pmPulseV = false;
  pmSpikeOn = false;
  dacWrite(paceOutPin, PACE_IDLE_DAC);
  digitalWrite(PaceLED, LOW);
  digitalWrite(SenseLED, LOW);
  pmPaceLedOn = pmSenseLedOn = false;
  pmEmit(now, "MD");
}

// ---------- Called for every ECG sample (every 4 ms) from caseTick ----------
void pacemakerTick(uint32_t now, uint16_t mv) {
  pmOutputsTick(now);

  bool want = (caseMode == PM_CASE);
  if (want && pmMode == PM_OFF) pmStart(now);
  if (!want && pmMode != PM_OFF) pmStop(now);

  int d = pmDetect(now, mv);                 // keep the detector learning even while off
  pmDetected = d;                            // Mode 2 (Mobitz II) pacemaker uses the same detector
  if (pmMode == PM_OFF) return;

  if (d == 1) pmOnRSensed(now);
  if (d == 2) pmOnPSensed(now);

  // The last atrial beat got no QRS within the AV delay
  if (pmAWaiting && now - pmLastAEvent >= PM_V_WAIT_MS) {
    pmAWaiting = false;
    if (pmHavePendingAS && pmMode == PM_AAI) {
      // A "P wave" with no QRS after it, in a patient who conducts every P: it was noise.
      // Forget it and go back to the pacing time we had before (pace now if that has passed).
      pmNextAPace = pmPrevNextAPace;
      if (pmASensed) pmASensed--;
      pmEmit(now, "NS");
    } else {
      pmRecordConduction(now, false);        // may switch AAI -> DDD
      if (pmMode == PM_DDD && now - pmLastVEvent >= PM_URI_MS) pmPaceVentricle(now);
    }
    pmHavePendingAS = false;
  }

  // No atrial beat for one pacing interval (1000 ms at rest, shorter when D is high) -> pace the atrium
  if ((int32_t)(now - pmNextAPace) >= 0 && !pmPulseA && !pmPulseV) pmPaceAtrium(now);
}

// ---------- Rate response: called from loop() every 200 ms ----------
float rrClamp01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }

void rateResponseUpdate() {
  static unsigned long last = 0;
  if (millis() - last < RR_UPDATE_MS) return;
  float dt = (last == 0) ? 0.0f : (millis() - last) / 1000.0f;
  last = millis();

  float sweat = vitalSweat, temp = vitalTemp, bp = vitalPressure;
  rrSweatN = isnan(sweat) ? 0.0f : rrClamp01(sweat / 100.0f);
  rrTempN  = isnan(temp)  ? 0.0f : rrClamp01((temp - RR_TEMP_FROM_C) / (RR_TEMP_TO_C - RR_TEMP_FROM_C));
  rrLowBpN = isnan(bp)    ? 0.0f : rrClamp01((RR_BP_FROM_MMHG - bp) / (RR_BP_FROM_MMHG - RR_BP_TO_MMHG));
  rrDemand = rrClamp01(RR_W_SWEAT * rrSweatN + RR_W_TEMP * rrTempN + RR_W_LOW_BP * rrLowBpN);
  rrSensorRate = PM_LOWER_RATE_BPM + rrDemand * (PM_UPPER_RATE_BPM - PM_LOWER_RATE_BPM);

  if (pmMode == PM_OFF) {
    rrPacingRate = PM_LOWER_RATE_BPM;        // a new start begins at the lower rate and ramps up
  } else {
    float step = rrSensorRate - rrPacingRate;
    float up = RR_UP_BPM_PER_S * dt, down = RR_DOWN_BPM_PER_S * dt;
    rrPacingRate += (step > up) ? up : (step < -down ? -down : step);
  }
  rrPacingRate = constrain(rrPacingRate, (float)PM_LOWER_RATE_BPM, (float)PM_UPPER_RATE_BPM);
  pmIntervalMs = (uint32_t)(60000.0f / rrPacingRate + 0.5f);
}

// ---------- Called from loop(): send pacing events and a status line to the website ----------
//   event "pace":  {"t":<ECG ms>,"ev":"AP"|"VP"|"AS"|"VS"|"NS"|"MD"  (NS = an AS that was only noise, withdrawn),"mode":"AAI"|"DDD"|"OFF"}
//   event "pacer": {"mode":..,"lrl":60,"av":250,"url":120,"apPct":..,"vpPct":..,
//                   "d":<0..1>,"dSweat":..,"dTemp":..,"dBp":..,"sensor":<BPM>,"rate":<BPM>,"interval":<ms>}
//                   twice a second
void pacemakerReportUpdate() {
  rateResponseUpdate();

  PmEvent e;
  while (xQueueReceive(pmEvents, &e, 0) == pdTRUE) {
    char msg[96];
    int len = snprintf(msg, sizeof(msg), "[\"pace\",{\"t\":%lu,\"ev\":\"%s\",\"mode\":\"%s\"}]",
                       (unsigned long)e.t, e.ev, PM_MODE_NAMES[e.mode]);
    if (socketOnline()) socketIO.sendEVENT(msg, len);
    if ((PACER_LOG || !ECG_SERIAL_PLOT) && (e.ev[0] != 'V' || e.ev[1] != 'S')) {
      Serial.printf("[pacer] %s at %lu ms, mode %s\n", e.ev, (unsigned long)e.t, PM_MODE_NAMES[e.mode]);
    }
  }

  static unsigned long lastStatus = 0;
  if (millis() - lastStatus < 500) return;
  lastStatus = millis();
  if (pmMode == PM_OFF) return;

  uint32_t aTotal = pmAPaced + pmASensed, vTotal = pmVPaced + pmVSensed;
  float apPct = aTotal ? 100.0f * pmAPaced / aTotal : 0.0f;
  float vpPct = vTotal ? 100.0f * pmVPaced / vTotal : 0.0f;
  char msg[300];
  int len = snprintf(msg, sizeof(msg),
                     "[\"pacer\",{\"mode\":\"%s\",\"lrl\":%lu,\"av\":%lu,\"url\":%lu,\"apPct\":%.1f,\"vpPct\":%.1f,"
                     "\"d\":%.3f,\"dSweat\":%.3f,\"dTemp\":%.3f,\"dBp\":%.3f,\"sensor\":%.1f,\"rate\":%.1f,\"interval\":%lu}]",
                     PM_MODE_NAMES[pmMode], (unsigned long)PM_LOWER_RATE_BPM, (unsigned long)PM_AV_DELAY_MS,
                     (unsigned long)PM_UPPER_RATE_BPM, apPct, vpPct,
                     rrDemand, rrSweatN, rrTempN, rrLowBpN, rrSensorRate, rrPacingRate, (unsigned long)pmIntervalMs);
  if (socketOnline()) socketIO.sendEVENT(msg, len);
  if (PACER_LOG && !ECG_SERIAL_PLOT) {
    Serial.printf("[rate] D=%.2f sensor=%.0f BPM pacing=%.0f BPM (%lu ms)\n",
                  rrDemand, rrSensorRate, rrPacingRate, (unsigned long)pmIntervalMs);
  }
}
