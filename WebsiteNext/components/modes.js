// The four heart cases the Human ESP32 can play (Human.ino buttons 1..4).
// The doctor picks the case on the website. The server shares it with every
// open page and with the MedHat ESP32 (socket.io event "mode", {mode: <id>}),
// so the pacemaker knows which case it is dealing with.
//
// id must match the Human firmware mode numbers:
//   0 = MODE_NORMAL, 1 = MODE_SICK_SINUS, 2 = MODE_MOBITZ_II, 3 = MODE_HEART_BLOCK
//
// Case details come from the case study PDFs in the project files
// (mode2-ecg, mode3-ecg, mode4-ecg). Educational simulation, not clinical advice.

import { RATE_RESPONSE, demandFromVitals, rampRate } from "./rateResponse";

export const MODES = [
  {
    id: 0,
    key: "normal",
    tab: "Normal",
    title: "Normal sinus rhythm",
    button: "Human button 1 (green LED)",
    severity: "ok",
    ecg: [
      "Regular rhythm, 60 to 100 bpm (rate set by the pot on the Human ESP32).",
      "Every P wave is followed by a QRS complex with a constant PR interval.",
    ],
    heart: "Atrium contracts, then the ventricle follows after the AV delay on every beat.",
    pacemaker: "No pacing needed. MedHat only senses.",
    caseStudy: null,
  },
  {
    id: 1,
    key: "sickSinus",
    tab: "Mode 1",
    title: "Sick sinus syndrome (sinus arrest)",
    button: "Human button 2 (red LED 1)",
    severity: "bad",
    ecg: [
      "Slow, slightly irregular sinus rhythm (about 35 to 45 bpm).",
      "Every 8 to 10 beats the sinus node stops: a flat line of about 3 s with no P wave and no QRS.",
      "The beats that do happen are conducted normally (P, then QRS and T).",
    ],
    heart: "Both chambers stop together during the pause, then restart normally.",
    pacemaker:
      "Atrial pacing (AAI, switching to DDD if needed), lower rate 60 bpm, to fill the pauses. " +
      "The paced rate rises with sweat, fever and low blood pressure (rate response) up to 120 bpm, " +
      "because his own sinus node cannot speed up.",
    // Pacemaker settings shown on the site. MedHat firmware must apply the same numbers.
    // from: "case" = written in the case study PDF, "project" = not in the PDF, chosen for this demo.
    pacing: {
      settings: [
        { label: "Device", value: "Dual chamber", note: "Atrial lead in the right atrial appendage, ventricular lead in the RV", from: "case" },
        { label: "Mode", value: "AAI <-> DDD", note: "Paces the atrium; switches to dual chamber only if AV conduction fails", from: "case" },
        { label: "Lower rate", value: "60 bpm", note: "Escape interval 1000 ms", from: "case" },
        { label: "AV delay (DDD)", value: "250 ms", note: "Longer than his own PR (230 ms) so his own conduction is used first", from: "project" },
        { label: "Upper sensor rate", value: "120 bpm", note: "Below the 150 bpm where AV Wenckebach appeared", from: "project" },
        { label: "Rate response", value: "D = 0.5·sweat + 0.3·temp + 0.2·lowBP", note: "Sensor rate = 60 + D × (120 − 60). Temp 0 at 36.5 °C to 1 at 39 °C; low BP 0 at 110 to 1 at 80 mmHg", from: "project" },
        { label: "Rate ramp", value: "+5 / −2 bpm per s", note: "The paced rate moves toward the sensor rate gradually, like a real device", from: "project" },
        { label: "Pacing at follow-up", value: "A 39.1% / V 4.98%", note: "Mostly atrial pacing, very little ventricular pacing", from: "case" },
      ],
      rules: [
        "Sense the atrium all the time. If a P wave comes within the pacing interval, do nothing.",
        "If no P wave comes for one pacing interval, pace the atrium. At rest the interval is 1000 ms (60 bpm), so every pause is filled.",
        "Read sweat, temperature and blood pressure 5 times a second and work out the demand index D. Higher D gives a higher sensor rate, up to 120 bpm, and a shorter pacing interval (500 ms at 120 bpm).",
        "After every atrial beat (own or paced), wait for the ventricle to follow with the patient's own conduction.",
        "If 2 of the last 4 atrial beats get no QRS, switch to DDD: pace the ventricle 250 ms after the atrial beat.",
        "When 4 atrial beats in a row are followed by their own QRS again, go back to AAI.",
      ],
    },
    caseStudy: {
      patient: "74-year-old man with recurrent syncope (fainting) and lightheadedness.",
      findings: [
        "Event monitor: sinus pauses up to 3.7 s.",
        "Telemetry: marked sinus slowing, then sinus arrest up to 8 s.",
        "First degree AV block, PR interval 230 ms.",
      ],
      treatment:
        "Urgent dual chamber pacemaker, programmed AAI <-> DDD, lower rate 60 bpm. No more syncope at 3-month follow-up.",
      source:
        "Tan NY et al. Sinus arrest in a p.Arg160X-DSP-positive patient. Front Cardiovasc Med 2023;10:1328898.",
    },
  },
  {
    id: 2,
    key: "mobitz2",
    tab: "Mode 2",
    title: "Mobitz type II (second degree AV block)",
    button: "Human button 3 (red LED 2)",
    severity: "bad",
    ecg: [
      "P waves at a regular rate: 70 bpm at rest. Sweat, fever or low blood pressure (the 3 MedHat pots) raise it up to 100 bpm: MedHat paces the atrium faster, with the same 4:3 pattern.",
      "The PR interval is normal (160 ms) and the same on every conducted beat. It never grows longer first (not Wenckebach).",
      "Some P waves are not conducted (a P with no QRS). Fixed 4:3 block: three normal beats, then a P wave in its normal place with no QRS after it, and again. Every P wave is visible: a blocked P comes after the T wave and is followed by a flat gap where the QRS is missing.",
      "Without the pacemaker the ventricle beats only 3 times for every 4 P waves (52 bpm at rest).",
      "Case settings: every P wave is followed 150 ms later by a pacing spike and a paced QRS (drawn narrow and tall, like his own): all beats evenly spaced. With VIP on, 3 beats every 30 s are pseudo-fusion (the spike lands on his own narrow QRS, 250 ms after the P).",
      "Default (blocked P only): conducted beats stay narrow with no pulse; only the P wave with no QRS after it gets a spike and a paced QRS, drawn narrow and tall like a normal R wave.",
    ],
    heart: "The atrium beats every time; the ventricle skips the blocked beats unless MedHat paces them.",
    pacemaker:
      "Dual chamber pacemaker in DDD, lower rate 60 bpm. MedHat senses every P wave through the atrial lead wire, " +
      "waits his PR (160 ms) + 100 ms and paces the ventricle only if no QRS came: only the blocked P waves get a pulse (default). " +
      "The switch in the DDD card can show the case's own settings instead (sensed AV 150 ms: every beat paced).",
    // Same numbers as MedHat Mode2_MobitzII.ino. from: "case" = in the case study PDF, "project" = our own choice.
    // pacing = the case's own settings (exact), pacingBlockedOnly = the default (pace only blocked P waves).
    pacing: {
      settings: [
        { label: "Device", value: "Dual chamber, DDD", note: "St. Jude XL DR 5826, atrial and ventricular leads", from: "case" },
        { label: "Lower rate", value: "60 bpm", note: "Atrial pace if no P wave for 1000 ms", from: "case" },
        { label: "Sensed AV delay", value: "150 ms", note: "From his own P wave to the ventricular pace. Shorter than his PR (160 ms), so every P is paced", from: "case" },
        { label: "Paced AV delay", value: "180 ms", note: "From an atrial pace to the ventricular pace", from: "case" },
        { label: "His own PR", value: "160 ms", note: "Normal PR on conducted beats (the case had 250 ms, first degree block)", from: "project" },
        { label: "VIP (AV search)", value: "+100 ms × 3 beats / 30 s", note: "Sensed AV 250 ms for 3 beats every 30 s: the pace lands on his own QRS = pseudo-fusion. Switch on the DDD card", from: "case" },
        { label: "Expected pacing", value: "V ≈ 100 %, A ≈ 0 %", note: "Ventricular paced beats, with 3 pseudo-fusion beats every 30 s when VIP is on", from: "case" },
        { label: "Upper tracking rate", value: "120 bpm", note: "The ventricle follows the P waves up to 120 bpm (500 ms); not given in the case", from: "project" },
        { label: "Atrial sensing", value: "Atrial lead wire", note: "Human GPIO14 to MedHat GPIO16, one pulse per P wave (the surface ECG cannot see P waves on the T wave)", from: "project" },
        { label: "Rate response", value: "None (DDD)", note: "His sinus node speeds up by itself, the pacemaker tracks it. D is shown for reference only", from: "case" },
      ],
      rules: [
        "Sense every P wave (atrial lead wire) and start the sensed AV delay: 150 ms.",
        "If his own QRS comes within 150 ms, do nothing (it never does, his PR is 160 ms).",
        "When the AV delay is over, pace the ventricle. So every P wave, blocked or conducted, gets a paced beat 150 ms later.",
        "VIP (when on): every 30 s, lengthen the sensed AV delay by 100 ms for 3 beats. The pace then comes at 250 ms, the same moment his own QRS starts: 3 pseudo-fusion beats (a spike on a narrow QRS).",
        "Never pace the ventricle sooner than 500 ms after the last ventricular beat (upper tracking rate 120 bpm).",
        "If no P wave comes for 1000 ms (sinus below 60 bpm), pace the atrium, then the ventricle 180 ms later.",
        "Sweat, fever or low blood pressure speed up his sinus node (Human ESP32); the paced ventricular rate follows, so the blocked beats no longer lower the heart rate.",
      ],
    },
    pacingBlockedOnly: {
      settings: [
        { label: "Device", value: "Dual chamber, DDD", note: "Same device and lower rate as the case", from: "case" },
        { label: "Lower rate", value: "60 bpm", note: "Atrial pace if no P wave for 1000 ms", from: "case" },
        { label: "Sensed AV delay", value: "160 ms (+100)", note: "Equal to his PR, +100 ms to be sure his QRS was seen: conducted beats are not paced. The case used 150 ms", from: "project" },
        { label: "Paced AV delay", value: "180 ms", note: "From an atrial pace to the ventricular pace", from: "case" },
        { label: "VIP", value: "Off", note: "Not used in this setting", from: "project" },
        { label: "Upper tracking rate", value: "120 bpm", note: "Not given in the case", from: "project" },
        { label: "Atrial sensing", value: "Atrial lead wire", note: "Human GPIO14 to MedHat GPIO16", from: "project" },
      ],
      rules: [
        "Sense every P wave and wait his PR (160 ms) + 100 ms for his own QRS.",
        "His own QRS came: no pulse.",
        "Otherwise no QRS by 260 ms: pace the ventricle. Only blocked P waves get a pulse.",
        "Never pace the ventricle sooner than 500 ms after the last ventricular beat (upper tracking rate 120 bpm).",
        "No P wave for 1000 ms: pace the atrium, then the ventricle 180 ms later.",
      ],
    },
    caseStudy: {
      patient: "80-year-old man with intermittent Mobitz type II AV block.",
      findings: [
        "Underlying first degree AV block, PR interval 250 ms.",
        "Baseline second degree AV block with 2:1 conduction on the 12-lead ECG.",
        "After the implant, three pseudo-fusion beats every 30 s: the VIP algorithm extended the AV delay by 100 ms for 3 beats, so his own QRS and the pacing spike came together.",
      ],
      treatment:
        "Dual chamber pacemaker in DDD mode, lower rate 60 bpm, paced AV delay 180 ms, sensed AV delay 150 ms. VIP was later turned off.",
      source:
        "Chemello D et al. Cyclic pseudo-fusion in a dual chamber pacemaker. Rev HCPA 2010;30(2):161-162.",
    },
  },
  {
    id: 3,
    key: "heartBlock",
    tab: "Mode 3",
    title: "Complete heart block (third degree AV block)",
    button: "Human button 4 (red LED 3)",
    severity: "bad",
    ecg: [
      "P waves at a fixed, regular rate: 70 bpm.",
      "No P wave ever reaches the ventricle. The ventricle beats on its own slow escape rhythm: narrow QRS at a fixed 40 bpm.",
      "Pacemaker off: P waves and QRS complexes keep their own rates, so the PR changes every beat (AV dissociation), there are more P waves than QRS complexes, and some P waves land on the T wave.",
      "Pacemaker on: every P wave is followed 150 ms later by a thin pacing spike and a narrow, tall QRS with an upright T. Nothing dips below the baseline after the spike.",
      "Her own escape QRS never shows while she is paced: every paced beat restarts it, and 70 bpm is faster than 40.",
    ],
    heart: "The atrium beats on every P wave. The ventricle moves only on a real ventricular beat: her escape QRS or a pace that captures.",
    pacemaker:
      "Dual chamber pacemaker in DDDR, lower rate 60 bpm, sensed AV delay 150 ms, paced AV delay 180 ms (the case's settings). " +
      "MedHat senses each P wave through the atrial lead wire and waits 150 ms. If her own QRS came, no pulse. If not, it paces the ventricle. " +
      "So in complete heart block every P wave gets a ventricular pulse. The switch in the DDDR card turns the pacemaker off to show the block alone.",
    // Same numbers as MedHat Mode3_CompleteHeartBlock.ino. from: "case" = in the case study PDF, "project" = our own choice.
    pacing: {
      settings: [
        { label: "Device", value: "Dual chamber, DDDR", note: "Medtronic Relia, atrial and ventricular leads", from: "case" },
        { label: "Lower rate", value: "60 bpm", note: "Atrial pace if no P wave for 1000 ms", from: "case" },
        { label: "Sensed AV delay", value: "150 ms", note: "From her own P wave to the ventricular pace", from: "case" },
        { label: "Paced AV delay", value: "180 ms", note: "From an atrial pace to the ventricular pace", from: "case" },
        { label: "Upper tracking / sensor rate", value: "120 bpm", note: "Never pace the ventricle sooner than 500 ms after the last ventricular beat; not given in the case", from: "project" },
        { label: "PVARP", value: "300 ms", note: "A P wave this soon after a ventricular beat is not tracked", from: "project" },
        { label: "Rate response", value: "D = 0.5·sweat + 0.3·temp + 0.2·lowBP", note: "Sensor rate = 60 + D × (120 − 60), +5 / −2 bpm per s. Above 70 bpm it paces the atrium", from: "project" },
        { label: "Her rhythm", value: "P 70 bpm, escape 40 bpm", note: "Fixed, so the strip is easy to read. The case only says junctional, narrow QRS", from: "project" },
        { label: "Atrial sensing", value: "Atrial lead wire", note: "Human GPIO14 to MedHat GPIO16, one pulse per sinus P wave", from: "project" },
      ],
      rules: [
        "After every P wave (atrial lead wire) wait 150 ms. After an atrial pace wait 180 ms.",
        "Her own QRS came inside that wait: no ventricular pulse (the ventricle already beat).",
        "No QRS by the end of the wait: pace the ventricle. In complete heart block this happens after every P wave.",
        "Never pace the ventricle sooner than 500 ms after the last ventricular beat, and do not track a P wave that comes within 300 ms after one.",
        "No P wave for one pacing interval (1000 ms at rest, shorter with sweat, fever or low blood pressure): pace the atrium, then the ventricle 180 ms later.",
      ],
    },
    caseStudy: {
      patient: "57-year-old woman with dizziness from episodes of complete heart block and bradycardia.",
      findings: [
        "First day after implant: narrow, identical (intrinsic) QRS complexes: an accelerated junctional rhythm close to the pacing rate.",
        "Atrial spikes right before her own QRS; P waves seen in the ST-T after R3, R7, R11 and R15.",
        "R2, R6, R10, R14: atrial pace, then a ventricular safety pace that fell in her refractory period (no capture). It looked like a malfunction but was pseudofusion.",
      ],
      treatment:
        "Dual chamber pacemaker in DDDR mode, lower rate 60 bpm, paced AV delay 180 ms, sensed AV delay 150 ms. " +
        "Raising the lower rate to 65 bpm suppressed her junctional rhythm: A-V sequential pacing. " +
        "This demo keeps only the basic rule (pace the ventricle when no QRS follows the P), not the pseudofusion.",
      source:
        "Akbarzadeh MA et al. Pseudofusion in a dual chamber pacemaker: Is this pacemaker working properly? J Arrhythm 2015. doi:10.1016/j.joa.2015.09.003",
    },
  },
];

export const modeById = (id) => MODES.find((m) => m.id === id) || null;

/* ---------- demo ECG per mode (used only with ?demo) ---------- */
// Same Gaussian-bump PQRST as the ESP32, built from separate P and QRS-T events
// so each mode can drop or decouple them. Times in ms, output 0..~1.3.
const gauss = (t, amp, c, w) => amp * Math.exp(-0.5 * ((t - c) / w) ** 2);
const pWave = (dt) => gauss(dt, 0.15, 40, 22);
const qrst = (dt) =>
  gauss(dt, -0.1, -28, 8) + gauss(dt, 1.2, 0, 10) + gauss(dt, -0.25, 28, 9) + gauss(dt, 0.3, 260, 55);

// Captured ventricular pace (Mode 3), dt = ms since the pace: a narrow, tall R and an upright T,
// nothing below the baseline (no Q, no S, no inverted T), like Human Mode4_CompleteHeartBlock.ino.
const pacedQrst = (dt) => gauss(dt, 1.2, 30, 9) + gauss(dt, 0.3, 290, 55);

// Mode 2 (Mobitz II), like Human Mode3_MobitzII.ino (mbFitQt): the T wave must be over before the
// next P wave, so every P (blocked or not) stands on a flat baseline instead of hiding in the T.
// room = ms from the QRS onset to the next P onset. The T keeps its normal shape when it fits,
// otherwise it ends earlier and gets narrower. Drawing only: the beat times do not change.
const MB_T_GAP = 40; // T over this long before the next P onset (the demo P starts ~0 ms before its onset)
const fitT = (room, center, width, minW) => {
  const end = Math.max(room - MB_T_GAP, 3 * minW);
  if (center + 2 * width <= end) return [center, width];
  const w = Math.max(minW, Math.min(width, end * 0.15));
  return [end - 2 * w, w];
};
const qrstFit = (dt, room) => {
  const [c, w] = fitT(room, 260, 55, 22);
  return gauss(dt, -0.1, -28, 8) + gauss(dt, 1.2, 0, 10) + gauss(dt, -0.25, 28, 9) + gauss(dt, 0.3, c, w);
};
const pacedQrstFit = (dt, room) => {
  const [c, w] = fitT(room, 290, 55, 22);
  return gauss(dt, 1.2, 30, 9) + gauss(dt, 0.3, c, w);
};

const rand = (a, b) => a + Math.random() * (b - a);

// Mode 2 (Mobitz II) DDD pacemaker, same numbers as MedHat Mode2_MobitzII.ino.
// lrl/sav/pav/pr/VIP from the case study; savBlockedOnly (PR 160 + 100 ms), url and pvarp are project choices.
// Mode 3 (complete heart block) DDDR pacemaker, same numbers as MedHat Mode3_CompleteHeartBlock.ino,
// and the patient model of Human Mode4_CompleteHeartBlock.ino (sinus 70 fixed, escape 40 fixed).
// lrl / sav / pav from the case study; url, pvarp and the patient's rates are project choices.
export const CHB_PACER = {
  lrl: 60, url: 120, sav: 150, pav: 180, pvarp: 300,
  sinus: 70, escape: 40, refractA: 300, refractV: 300, rSenseLag: 25,
};

export const MOBITZ_PACER = { lrl: 60, url: 120, sav: 150, savBlockedOnly: 260, pav: 180, pr: 160, pvarp: 250, vipExtra: 100, vipBeats: 3, vipEveryMs: 30000 };

// Demo pacemakers: Mode 2 (DDD) is in the schedule below. Mode 1, like Mode1_SickSinus.ino: same rules as the firmware.
//   AAI: no atrial beat for one pacing interval (1000 ms at rest, shorter with rate response) -> atrial pace (AP).
//   2 of the last 4 atrial beats not conducted -> DDD: ventricular pace (VP) 250 ms after the atrial beat.
//   4 conducted in a row -> back to AAI.
// onPace({t, ev: "AP" | "VP" | "MD", mode: "AAI" | "DDD"}) is called when the demo clock reaches each event.
const DEMO_AV = 250;
const DEMO_PR = 200;

// getVitals(): latest demo pot values {sweat, temp, pressure}, used for the rate response (Mode 1)
// getPacerConfig(): Mode 2 settings {exact, vip} (the website switch), see MedHat Mode2_MobitzII.ino
export function createDemoHeart(modeId, onPace, getVitals, getPacerConfig) {
  const events = []; // {type: "P" | "V", t}
  const paceQueue = []; // pacing events not reported yet, in time order
  let nextA = 0;
  let beatsLeft = Math.round(rand(8, 10)); // sick sinus
  // Mobitz II: like Human Mode3_MobitzII.ino, fixed 4:3 block (every 4th P has no QRS)
  let mbPos = 0;
  let mbRatio = 4;
  let mbVipLeft = 0; // VIP beats still to extend
  let mbNextVip = null;
  let mbAvNow = MOBITZ_PACER.sav;
  let mbLastV = -1e9; // last ventricular beat (upper tracking rate)
  let mbPrevA = null;
  let mbPrevV = null;
  let mbAI = 0; // smoothed P-P and V-V intervals, ms
  let mbVI = 0;
  let mbRecentV = []; // last 20 ventricular beats: true = paced (V paced % like a device counter window)
  const noteV = (vt, wasPaced) => {
    if (wasPaced) paced.v++;
    else paced.vs++;
    mbRecentV.push(wasPaced);
    if (mbRecentV.length > 20) mbRecentV.shift();
    if (mbPrevV !== null) mbVI = mbVI ? 0.7 * mbVI + 0.3 * (vt - mbPrevV) : vt - mbPrevV;
    mbPrevV = vt;
  };
  // demo pacemaker state (Mode 1)
  let pmMode = "AAI";
  let history = []; // last 4 atrial beats: true = not conducted
  let run = 0;
  let paced = { a: 0, as: 0, v: 0, vs: 0 };
  let pacedNext = false; // next atrial beat was already placed as a pace
  // rate response (Mode 1): pacing rate ramps toward the sensor rate
  let rr = { ...demandFromVitals(null), rate: RATE_RESPONSE.lrl };
  let rrT = null;
  const updateRate = (t) => {
    const dt = rrT === null ? 0 : (t - rrT) / 1000;
    rrT = t;
    const s = demandFromVitals(getVitals ? getVitals() : null);
    rr = { ...s, rate: rampRate(rr.rate, s.sensor, dt) };
  };
  const interval = () => 60000 / rr.rate;

  // One atrial beat at 'a' (own or paced). Demo only: some paced beats are not conducted,
  // so the AAI -> DDD switch and ventricular pulses can be seen without hardware.
  const atrialBeat = (a, isPaced) => {
    events.push({ type: "P", t: a });
    if (isPaced) {
      paceQueue.push({ t: a, ev: "AP", mode: pmMode });
      paced.a++;
    } else paced.as++;
    const conducts = !isPaced || Math.random() > 0.2;
    if (conducts) {
      events.push({ type: "V", t: a + DEMO_PR });
      paced.vs++;
    } else if (pmMode === "DDD") {
      events.push({ type: "V", t: a + DEMO_AV });
      paceQueue.push({ t: a + DEMO_AV, ev: "VP", mode: pmMode });
      paced.v++;
    }
    history = [...history.slice(-3), !conducts];
    run = conducts ? run + 1 : 0;
    const misses = history.filter(Boolean).length;
    if (pmMode === "AAI" && misses >= 2) {
      pmMode = "DDD";
      paceQueue.push({ t: a + DEMO_PR + 40, ev: "MD", mode: pmMode });
    } else if (pmMode === "DDD" && run >= 4) {
      pmMode = "AAI";
      history = [];
      paceQueue.push({ t: a + DEMO_PR + 40, ev: "MD", mode: pmMode });
    }
  };

  // Mode 3: complete heart block patient (Human Mode4_CompleteHeartBlock.ino) + DDDR pacemaker
  // (MedHat Mode3_CompleteHeartBlock.ino), stepped 1 ms at a time with the same simple rules:
  //   patient: P every 857 ms (70 bpm), never conducted; escape QRS 1500 ms (40 bpm) after the last
  //            ventricular beat; a ventricular pace captures only 300 ms or more after the last beat.
  //   pacer:   after every atrial beat wait the AV delay (150 ms after her P, 180 after an atrial pace).
  //            Her own QRS first -> no pulse. AV delay over, no QRS -> ventricular pulse.
  const C = CHB_PACER;
  const hb = {
    simT: null, nextS: 0, lastA: -1e9, lastV: -1e9, nextJ: 0, rSense: [],
    pLastA: -1e9, pLastV: -1e9, avPending: false, avDue: 0, apAt: -1e9, nextAP: 0,
    rate: C.lrl, rateT: 0, n: { ap: 0, as: 0, vp: 0, vs: 0 }, inhibited: 0, escapes: 0,
    aI: 0, vI: 0, prevA: null, prevV: null, cfgKey: "",
  };
  const hbCfg = () => {
    const c = (getPacerConfig && getPacerConfig()) || {};
    return { on: c.chbOn !== false };
  };
  const hbSmooth = (old, iv) => (iv < 250 || iv > 3000 ? old : old ? 0.7 * old + 0.3 * iv : iv);
  const hbNoteA = (t) => { if (hb.prevA !== null) hb.aI = hbSmooth(hb.aI, t - hb.prevA); hb.prevA = t; };
  const hbNoteV = (t) => { if (hb.prevV !== null) hb.vI = hbSmooth(hb.vI, t - hb.prevV); hb.prevV = t; };
  const hbStep = (t, cfg) => {
    const interval = 60000 / hb.rate;
    const mode = cfg.on ? "DDDR" : "OFF";
    // ---- patient ----
    if (t >= hb.nextS) {
      hb.lastA = t;
      events.push({ type: "P", t });
      hb.nextS = t + 60000 / C.sinus;
      pacerAs(t);
    }
    if (t >= hb.nextJ) {
      hb.lastV = t;
      events.push({ type: "V", t: t + 25 }); // demo QRS is centred on its R peak, 25 ms after the onset
      hb.nextJ = t + 60000 / C.escape;
      hb.rSense.push(t + C.rSenseLag);
    }
    // ---- pacemaker ----
    while (hb.rSense.length && hb.rSense[0] <= t) {
      hb.rSense.shift();
      pacerVs(t);
    }
    if (!cfg.on) return;
    if (hb.avPending && t >= hb.avDue && t - hb.pLastV >= 60000 / C.url) pace(false, t);
    if (!hb.avPending && t >= hb.nextAP) pace(true, t);

    function pacerAs(at) {
      if (at - hb.pLastA < C.refractA) return;
      hb.pLastA = at; hb.n.as++; hbNoteA(at);
      paceQueue.push({ t: at, ev: "AS", mode });
      if (!cfg.on) return;
      hb.nextAP = at + interval;
      if (at - hb.pLastV < C.pvarp) return; // right after a ventricular beat: not tracked
      hb.avPending = true; hb.avDue = at + C.sav;
    }
    function pacerVs(at) {
      if (at - hb.pLastV < C.refractV) return; // our own paced beat (MedHat's R detector skips it)
      hb.pLastV = at; hb.n.vs++; hbNoteV(at);
      paceQueue.push({ t: at, ev: "VS", mode });
      if (!cfg.on) return;
      if (hb.avPending) { hb.avPending = false; hb.inhibited++; } // the ventricle beat by itself: no pulse
      else hb.escapes++;
    }
    function pace(atrium, at) {
      if (atrium) {
        hb.n.ap++; hb.pLastA = at; hb.apAt = at; hb.avPending = true;
        hb.avDue = at + C.pav; hb.nextAP = at + interval; hbNoteA(at);
        paceQueue.push({ t: at, ev: "AP", mode });
        if (at - hb.lastA >= C.refractA) { hb.lastA = at; events.push({ type: "P", t: at }); hb.nextS = at + 60000 / C.sinus; }
      } else {
        hb.n.vp++; hb.avPending = false; hb.pLastV = at; hbNoteV(at);
        paceQueue.push({ t: at, ev: "VP", mode });
        if (at - hb.lastV >= C.refractV) {
          hb.lastV = at; events.push({ type: "W", t: at }); hb.nextJ = at + 60000 / C.escape;
        }
      }
    }
  };
  const hbRun = (t) => {
    const cfg = hbCfg();
    const key = `${cfg.on}`;
    if (hb.simT === null) {
      hb.simT = t; hb.nextS = t + 20; hb.nextJ = t + 600; hb.nextAP = t + 1000; hb.rate = C.lrl; hb.rateT = t;
      hb.cfgKey = key;
      paceQueue.push({ t, ev: "MD", mode: cfg.on ? "DDDR" : "OFF" });
    }
    if (key !== hb.cfgKey) {
      hb.cfgKey = key;
      hb.n = { ap: 0, as: 0, vp: 0, vs: 0 }; hb.inhibited = 0; hb.escapes = 0;
      hb.avPending = false; hb.nextAP = hb.simT + 60000 / hb.rate;
      paceQueue.push({ t: hb.simT, ev: "MD", mode: cfg.on ? "DDDR" : "OFF" });
    }
    // DDDR: pacing rate ramps toward lower rate + D x (url - lower rate)
    const dt = (t - hb.rateT) / 1000;
    hb.rateT = t;
    const sensor = C.lrl + rr.d * (C.url - C.lrl);
    const step = sensor - hb.rate;
    hb.rate += step > 5 * dt ? 5 * dt : step < -2 * dt ? -2 * dt : step;
    hb.rate = Math.min(C.url, Math.max(C.lrl, hb.rate));
    if (t - hb.simT > 2000) hb.simT = t - 2000; // tab was in the background: don't replay minutes
    while (hb.simT < t) hbStep(hb.simT++, cfg);
  };

  const schedule = (t) => {
    while (nextA <= t + 400) {
      const a = nextA;
      if (modeId === 0) {
        events.push({ type: "P", t: a }, { type: "V", t: a + 160 });
        nextA = a + 60000 / 72;
      } else if (modeId === 1) {
        if (!pacedNext) atrialBeat(a, false);
        pacedNext = false;
        beatsLeft--;
        if (beatsLeft <= 0) {
          // sinus arrest: the pause keeps its length, the pacemaker fills it every 1000 ms
          beatsLeft = Math.round(rand(8, 10));
          let last = a;
          while (last + interval() < a + 3000) {
            last += interval();
            atrialBeat(last, true);
          }
          nextA = a + 3000;
        } else {
          // slow sinus beat: if it would come later than 1000 ms, the pacemaker paces first
          // and that paced beat resets the sinus node (like Mode2_SickSinus.ino)
          const gap = 60000 / rand(35, 45);
          if (gap > interval()) {
            nextA = a + interval();
            atrialBeat(nextA, true);
            pacedNext = true; // the beat at nextA is already placed
          } else {
            nextA = a + gap;
          }
        }
      } else if (modeId === 2) {
        // 70 bpm at rest, up to 100 with the vitals (D); always the same 4:3 block.
        // Every P is sensed (AS). Case settings: pace 150 ms after every P (VIP: 250 ms for 3 beats
        // every 30 s -> the pace lands on his own QRS = pseudo-fusion). Blocked-only: pace only
        // the blocked P waves, 260 ms after the P. Never sooner than the upper tracking rate allows.
        const M = MOBITZ_PACER;
        const cfg = (getPacerConfig && getPacerConfig()) || { exact: false, vip: true };
        mbRatio = 4; // fixed 4:3, like Human Mode3_MobitzII.ino
        const conductedBeat = mbPos < mbRatio - 1;
        mbPos = (mbPos + 1) % mbRatio;
        let av = cfg.exact ? M.sav : M.savBlockedOnly;
        if (cfg.exact && cfg.vip) {
          if (mbNextVip === null) mbNextVip = a + M.vipEveryMs;
          if (mbVipLeft === 0 && a >= mbNextVip) {
            mbVipLeft = M.vipBeats;
            mbNextVip = a + M.vipEveryMs;
          }
          if (mbVipLeft > 0) {
            mbVipLeft--;
            av += M.vipExtra;
          }
        }
        mbAvNow = av;
        // 70 bpm at rest; the vitals raise it up to 100 (MedHat paces the atrium faster, Mode2_MobitzII.ino)
        const nextP = a + 60000 / (70 + 30 * rr.d);
        events.push({ type: "P", t: a });
        paceQueue.push({ t: a, ev: "AS", mode: "DDD" });
        paced.as++;
        if (mbPrevA !== null) mbAI = mbAI ? 0.7 * mbAI + 0.3 * (a - mbPrevA) : a - mbPrevA;
        mbPrevA = a;
        const vAt = Math.max(a + av, mbLastV + 60000 / M.url);
        // his own QRS is sensed about 40 ms after it starts (a + PR + 40): a pace due by then and
        // not before his QRS starts lands on it (pseudo-fusion); a pace due later is inhibited.
        if (conductedBeat && vAt >= a + M.pr && vAt < a + M.pr + 40) {
          // pseudo-fusion: his own narrow QRS, with the pacing spike on it (VIP beats)
          events.push({ type: "V", t: a + M.pr, room: nextP - (a + M.pr) });
          paceQueue.push({ t: vAt, ev: "VP", mode: "DDD" });
          noteV(a + M.pr, true);
          mbLastV = a + M.pr;
        } else if (!conductedBeat || vAt < a + M.pr) {
          events.push({ type: "V", t: vAt, room: nextP - vAt }); // paced, drawn narrow like his own QRS (Human Mode3_MobitzII.ino)
          paceQueue.push({ t: vAt, ev: "VP", mode: "DDD" });
          noteV(vAt, true);
          mbLastV = vAt;
        } else {
          events.push({ type: "V", t: a + M.pr, room: nextP - (a + M.pr) });
          noteV(a + M.pr, false);
          mbLastV = a + M.pr;
        }
        nextA = nextP;
      } else {
        return; // Mode 3 runs in hbRun()
      }
    }
  };

  let started = false;
  let started2 = false; // Mode 2: "MD" (DDD) sent
  const heart = (t) => {
    if (!started) {
      // start the rhythm now, not at t = 0 (no burst of old beats and pulses after a case switch)
      started = true;
      nextA = t;
    }
    if (modeId === 1 || modeId === 2 || modeId === 3) updateRate(t);
    if (modeId === 3) hbRun(t);
    if (modeId === 2 && !started2) {
      started2 = true;
      paceQueue.push({ t, ev: "MD", mode: "DDD" });
    }
    schedule(t);
    paceQueue.sort((x, y) => x.t - y.t);
    while (paceQueue.length && paceQueue[0].t <= t) {
      const e = paceQueue.shift();
      if (onPace) onPace(e);
    }
    events.sort((x, y) => x.t - y.t);
    while (events.length && events[0].t < t - 1500) events.shift();
    let y = 0;
    for (const e of events) {
      const dt = t - e.t;
      if (dt < -200 || dt > 900) continue;
      if (e.type === "P") y += pWave(dt);
      else if (e.type === "W") y += e.room ? pacedQrstFit(dt, e.room) : pacedQrst(dt);
      else y += e.room ? qrstFit(dt, e.room) : qrst(dt);
    }
    return y;
  };
  const cfgNow = () => (getPacerConfig && getPacerConfig()) || { exact: false, vip: true };
  // pacer status like the firmware's "pacer" event (null when this case has no pacing)
  heart.status = () => {
    if (modeId === 3) {
      const cfg = hbCfg();
      const aT = hb.n.ap + hb.n.as;
      const vT = hb.n.vp + hb.n.vs;
      return {
        case: 3,
        mode: cfg.on ? "DDDR" : "OFF",
        lrl: C.lrl,
        url: C.url,
        sav: C.sav,
        pav: C.pav,
        on: cfg.on ? 1 : 0,
        pvarp: C.pvarp,
        apPct: aT ? (100 * hb.n.ap) / aT : 0,
        vpPct: vT ? (100 * hb.n.vp) / vT : 0,
        aRate: hb.aI ? 60000 / hb.aI : 0,
        vRate: hb.vI ? 60000 / hb.vI : 0,
        rate: hb.rate,
        sensor: C.lrl + rr.d * (C.url - C.lrl),
        interval: Math.round(60000 / hb.rate),
        inhibited: hb.inhibited,
        escapes: hb.escapes,
        held: 0,
        d: rr.d,
        dSweat: rr.sweat,
        dTemp: rr.temp,
        dBp: rr.lowBp,
      };
    }
    if (modeId === 2) {
      const M = MOBITZ_PACER;
      return {
        case: 2,
        mode: "DDD",
        lrl: M.lrl,
        url: M.url,
        exact: cfgNow().exact ? 1 : 0,
        sav: cfgNow().exact ? M.sav : M.savBlockedOnly,
        pav: M.pav,
        av: mbAvNow,
        vip: cfgNow().exact && cfgNow().vip ? 1 : 0,
        pvarp: M.pvarp,
        apPct: 0,
        vpPct: mbRecentV.length ? (100 * mbRecentV.filter(Boolean).length) / mbRecentV.length : 0,
        aRate: mbAI ? 60000 / mbAI : 0,
        vRate: mbVI ? 60000 / mbVI : 0,
        held: 0,
        d: rr.d,
        dSweat: rr.sweat,
        dTemp: rr.temp,
        dBp: rr.lowBp,
      };
    }
    if (modeId !== 1) return null;
    const aTotal = paced.a + paced.as;
    const vTotal = paced.v + paced.vs;
    return {
      mode: pmMode,
      lrl: RATE_RESPONSE.lrl,
      av: DEMO_AV,
      url: RATE_RESPONSE.url,
      apPct: aTotal ? (100 * paced.a) / aTotal : 0,
      vpPct: vTotal ? (100 * paced.v) / vTotal : 0,
      d: rr.d,
      dSweat: rr.sweat,
      dTemp: rr.temp,
      dBp: rr.lowBp,
      sensor: rr.sensor,
      rate: rr.rate,
      interval: Math.round(interval()),
    };
  };
  return heart;
}
