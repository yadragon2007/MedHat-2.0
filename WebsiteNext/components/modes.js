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
      "P waves at a regular rate: 70 bpm at rest, up to 120 bpm with sweat, fever or low blood pressure (his sinus node is healthy).",
      "The PR interval is long (250 ms, first degree block) and the same on every conducted beat. It never grows longer first (not Wenckebach).",
      "Some P waves are not conducted (a P with no QRS). The block gets worse with demand: 4:3 at rest, 3:2 with moderate demand, 2:1 with high demand (the case's baseline strip). Every P wave is visible: a blocked P comes after the T wave and is followed by a flat gap where the QRS is missing.",
      "Without the pacemaker the ventricle stays at about 50 to 60 bpm whatever the body asks for.",
      "Case settings: every P wave is followed 150 ms later by a pacing spike and a wide paced QRS with an inverted T: all beats wide and evenly spaced. With VIP on, 3 beats every 30 s are pseudo-fusion (the spike lands on his own narrow QRS, 250 ms after the P).",
      "Blocked-only setting: conducted beats stay narrow; only the blocked P waves get a spike and a wide paced QRS.",
    ],
    heart: "The atrium beats every time; the ventricle skips the blocked beats unless MedHat paces them.",
    pacemaker:
      "Dual chamber pacemaker in DDD, lower rate 60 bpm, paced AV delay 180 ms, sensed AV delay 150 ms (the case's settings). " +
      "MedHat senses every P wave through the atrial lead wire and paces the ventricle if no QRS follows within the AV delay. " +
      "His PR is 250 ms, so with the case's settings almost every beat is ventricular paced and the ventricle follows his sinus rate " +
      "up to the upper tracking rate (120 bpm). Use the switch in the DDD card to pace only the blocked beats instead.",
    // Same numbers as MedHat Mode2_MobitzII.ino. from: "case" = in the case study PDF, "project" = our own choice.
    // pacing = the case's own settings (exact), pacingBlockedOnly = the project option (switch on the website).
    pacing: {
      settings: [
        { label: "Device", value: "Dual chamber, DDD", note: "St. Jude XL DR 5826, atrial and ventricular leads", from: "case" },
        { label: "Lower rate", value: "60 bpm", note: "Atrial pace if no P wave for 1000 ms", from: "case" },
        { label: "Sensed AV delay", value: "150 ms", note: "From his own P wave to the ventricular pace. Shorter than his PR (250 ms), so every P is paced", from: "case" },
        { label: "Paced AV delay", value: "180 ms", note: "From an atrial pace to the ventricular pace", from: "case" },
        { label: "His own PR", value: "250 ms", note: "First degree AV block underneath the Mobitz II", from: "case" },
        { label: "VIP (AV search)", value: "+100 ms × 3 beats / 30 s", note: "Sensed AV 250 ms for 3 beats every 30 s: the pace lands on his own QRS = pseudo-fusion. Switch on the DDD card", from: "case" },
        { label: "Expected pacing", value: "V ≈ 100 %, A ≈ 0 %", note: "Ventricular paced beats, with 3 pseudo-fusion beats every 30 s when VIP is on", from: "case" },
        { label: "Upper tracking rate", value: "120 bpm", note: "The ventricle follows the P waves up to 120 bpm (500 ms); not given in the case", from: "project" },
        { label: "Atrial sensing", value: "Atrial lead wire", note: "Human GPIO14 to MedHat GPIO16, one pulse per P wave (the surface ECG cannot see P waves on the T wave)", from: "project" },
        { label: "Rate response", value: "None (DDD)", note: "His sinus node speeds up by itself, the pacemaker tracks it. D is shown for reference only", from: "case" },
      ],
      rules: [
        "Sense every P wave (atrial lead wire) and start the sensed AV delay: 150 ms.",
        "If his own QRS comes within 150 ms, do nothing (it never does, his PR is 250 ms).",
        "When the AV delay is over, pace the ventricle. So every P wave, blocked or conducted, gets a wide paced beat 150 ms later.",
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
        { label: "Sensed AV delay", value: "250 ms (+40)", note: "Equal to his PR, +40 ms to see his QRS: conducted beats are not paced. The case used 150 ms", from: "project" },
        { label: "Paced AV delay", value: "180 ms", note: "From an atrial pace to the ventricular pace", from: "case" },
        { label: "P wave on the T wave", value: "Pace at end of T", note: "Blocked for sure: paced 20 ms after the T wave ends (QT from Bazett, QTc 440 ms, 480 ms after a paced beat)", from: "project" },
        { label: "VIP", value: "Off", note: "Not used in this setting", from: "project" },
        { label: "Upper tracking rate", value: "120 bpm", note: "Not given in the case", from: "project" },
        { label: "Atrial sensing", value: "Atrial lead wire", note: "Human GPIO14 to MedHat GPIO16", from: "project" },
      ],
      rules: [
        "Sense every P wave and wait his PR (250 ms) + 40 ms for his own QRS.",
        "His own QRS came: no pulse.",
        "A P wave on the T wave of the last beat can never be conducted: pace as soon as that T wave ends (+20 ms).",
        "Otherwise no QRS by 290 ms: pace the ventricle. Only blocked P waves get a pulse.",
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
      "P waves at their own steady rate: 58 bpm at rest, faster with sweat, fever or low blood pressure (her sinus node works).",
      "Narrow QRS complexes at a fixed 62 bpm: an accelerated junctional rhythm, all the same shape (case Fig. 1). It never speeds up.",
      "No link between P and QRS (AV dissociation): the PR changes every beat, P waves land in the ST-T or hide in the QRS.",
      "Lower rate 60 (the case as first programmed): her junctional rate is so close to the pacing rate that atrial spikes come right before her own QRS. Some beats get a safety pace at 110 ms or a ventricular spike that lands on her QRS and does nothing (pseudofusion, the case's R2, R6, R10, R14).",
      "Lower rate 65 (the case's fix): atrial spike, then a ventricular spike 180 ms later and a wide paced QRS with an inverted T on every beat.",
      "With sweat or fever her P waves speed up and every P is followed 150 ms later by a paced beat (the ventricle follows the atrium).",
    ],
    heart: "Atrium and ventricle beat independently. Paced beats move the ventricle servo; a spike in her refractory period does not.",
    pacemaker:
      "Dual chamber pacemaker in DDDR mode, lower rate 60 bpm, paced AV 180 ms, sensed AV 150 ms, 60 ms ventricular blanking " +
      "after an atrial pace and ventricular safety pacing at 110 ms (the case's settings). MedHat senses each P wave through the " +
      "atrial lead wire, paces the ventricle after the AV delay, and paces the atrium when no P wave comes in time. " +
      "Use the switches in the DDDR card for the case's fix (lower rate 65), safety pacing on/off, or no pacemaker.",
    // Same numbers as MedHat Mode3_CompleteHeartBlock.ino. from: "case" = in the case study PDF, "project" = our own choice.
    pacing: {
      settings: [
        { label: "Device", value: "Dual chamber, DDDR", note: "Medtronic Relia, atrial and ventricular leads", from: "case" },
        { label: "Lower rate", value: "60 bpm, then 65", note: "60 as first programmed; raised to 65 to stop the pseudofusion. Switch on the DDDR card", from: "case" },
        { label: "Paced AV delay", value: "180 ms", note: "From an atrial pace to the ventricular pace", from: "case" },
        { label: "Sensed AV delay", value: "150 ms", note: "From her own P wave to the ventricular pace", from: "case" },
        { label: "Ventricular blanking", value: "60 ms", note: "After an atrial pace the ventricular channel ignores everything for 60 ms (PAVBP)", from: "case" },
        { label: "Safety pacing (VSP)", value: "At 110 ms", note: "A QRS sensed after the blanking and inside the safety window gives a pace at 110 ms after the atrial pace", from: "case" },
        { label: "Outputs / sensitivity", value: "3.5 V @ 0.4 ms; A 0.5 mV, V 2.8 mV", note: "Shown for reference; MedHat sends logic pulses", from: "case" },
        { label: "Upper tracking / sensor rate", value: "120 bpm", note: "Not given in the case (parameters file: 120 to 130)", from: "project" },
        { label: "Rate response", value: "D = 0.5·sweat + 0.3·temp + 0.2·lowBP", note: "Sensor rate = lower rate + D × (120 − lower rate), +5 / −2 bpm per s", from: "project" },
        { label: "PVARP", value: "250 ms", note: "A P wave this soon after a ventricular beat is not tracked", from: "project" },
        { label: "Her junctional rhythm", value: "62 bpm", note: "The case only says \"accelerated junctional, close to the pacing rate\"", from: "project" },
        { label: "Atrial sensing", value: "Atrial lead wire", note: "Human GPIO14 to MedHat GPIO16, one pulse per sinus P wave", from: "project" },
      ],
      rules: [
        "Sense every P wave (atrial lead wire). Outside PVARP it starts the sensed AV delay: pace the ventricle 150 ms later unless a QRS comes first.",
        "No atrial event for one pacing interval (1000 ms at 60 bpm, 923 ms at 65, shorter with rate response): pace the atrium, then the ventricle 180 ms later.",
        "After an atrial pace, ignore the ventricular channel for 60 ms (blanking). A QRS hidden there is not seen, so the ventricular pace still comes at 180 ms and lands in her refractory period.",
        "A QRS sensed 60 to 110 ms after an atrial pace (safety window): pace the ventricle at 110 ms. It falls on her own QRS and does not capture: pseudofusion, not a malfunction.",
        "A QRS sensed later inside the AV delay inhibits the ventricular pace (atrial spike, then her own narrow QRS).",
        "Never pace the ventricle sooner than 500 ms after the last ventricular beat (upper tracking rate 120 bpm), except a safety pace.",
        "Sweat, fever and low blood pressure raise the sensor rate (DDDR) and her own sinus rate; the paced ventricle follows.",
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
        "Dual chamber pacemaker in DDDR mode, lower rate 60 bpm, paced AV delay 180 ms, sensed AV delay 150 ms, PAVBP 60 ms. " +
        "Raising the lower rate to 65 bpm suppressed her junctional rhythm: A-V sequential pacing.",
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

// Wide ventricular paced beat (spike, then a broad QRS and a late T)
const pacedQrst = (dt) =>
  gauss(dt, 0.9, 30, 22) + gauss(dt, -0.35, 85, 20) + gauss(dt, -0.3, 320, 60);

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
  const [c, w] = fitT(room, 320, 60, 30);
  return gauss(dt, 0.9, 30, 22) + gauss(dt, -0.35, 85, 20) + gauss(dt, -0.3, c, w);
};

const rand = (a, b) => a + Math.random() * (b - a);

// Mode 2 (Mobitz II) DDD pacemaker, same numbers as MedHat Mode2_MobitzII.ino.
// lrl/sav/pav/pr/VIP from the case study; savBlockedOnly (250 + 40 ms), url and pvarp are project choices.
// Mode 3 (complete heart block) DDDR pacemaker, same numbers as MedHat Mode3_CompleteHeartBlock.ino,
// and the patient model of Human Mode4_CompleteHeartBlock.ino (sinus 58 + 50·D, junction 62 fixed).
// lrl / sav / pav / pavbp / vsp from the case study; url, pvarp and the patient's rates are project choices.
export const CHB_PACER = {
  lrlCase: 60, lrlFix: 65, url: 120, sav: 150, pav: 180, pavbp: 60, vsp: 110, pvarp: 250,
  sinusRest: 58, sinusGain: 50, junction: 62, refractA: 300, refractV: 300, rSenseLag: 25,
};

export const MOBITZ_PACER = { lrl: 60, url: 120, sav: 150, savBlockedOnly: 290, pav: 180, pr: 250, pvarp: 250, vipExtra: 100, vipBeats: 3, vipEveryMs: 30000 };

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
  // Mobitz II: like Human Mode3_MobitzII.ino, N:(N-1) block, N = 4 / 3 / 2 as demand D rises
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
  // (MedHat Mode3_CompleteHeartBlock.ino), stepped 1 ms at a time with the same rules.
  const C = CHB_PACER;
  const hb = {
    simT: null, nextS: 0, lastA: -1e9, lastV: -1e9, nextJ: 0, rSense: [],
    pLastA: -1e9, pLastV: -1e9, avPending: false, avPaced: false, avDue: 0, apAt: -1e9, nextAP: 0, vspPending: false,
    rate: C.lrlCase, rateT: 0, n: { ap: 0, as: 0, vp: 0, vs: 0 }, vspCount: 0, blanked: 0,
    aI: 0, vI: 0, prevA: null, prevV: null, cfgKey: "", on: true,
  };
  const hbCfg = () => {
    const c = (getPacerConfig && getPacerConfig()) || {};
    return { lrl: c.chbLrl === 65 ? 65 : 60, vsp: c.chbVsp !== false, on: c.chbOn !== false };
  };
  const hbSmooth = (old, iv) => (iv < 250 || iv > 3000 ? old : old ? 0.7 * old + 0.3 * iv : iv);
  const hbNoteA = (t) => { if (hb.prevA !== null) hb.aI = hbSmooth(hb.aI, t - hb.prevA); hb.prevA = t; };
  const hbNoteV = (t) => { if (hb.prevV !== null) hb.vI = hbSmooth(hb.vI, t - hb.prevV); hb.prevV = t; };
  const hbSinusMs = () => 60000 / (C.sinusRest + C.sinusGain * rr.d);
  const hbStep = (t, cfg) => {
    const interval = 60000 / hb.rate;
    const mode = cfg.on ? "DDDR" : "OFF";
    // ---- patient ----
    if (t >= hb.nextS) {
      hb.lastA = t;
      events.push({ type: "P", t });
      hb.nextS = t + hbSinusMs();
      if (cfg.on) pacerAs(t);
      else if (t - hb.pLastA >= C.refractA) { hb.pLastA = t; hb.n.as++; hbNoteA(t); paceQueue.push({ t, ev: "AS", mode }); }
    }
    if (t >= hb.nextJ) {
      hb.lastV = t;
      events.push({ type: "V", t: t + 25 }); // demo QRS is centred on its R peak, 25 ms after the onset
      hb.nextJ = t + 60000 / C.junction;
      hb.rSense.push(t + C.rSenseLag);
    }
    // ---- pacemaker ----
    while (hb.rSense.length && hb.rSense[0] <= t) {
      hb.rSense.shift();
      if (cfg.on) pacerVs(t);
      else { hb.pLastV = t; hb.n.vs++; hbNoteV(t); paceQueue.push({ t, ev: "VS", mode }); }
    }
    if (!cfg.on) return;
    if (hb.avPending && t >= hb.avDue && (hb.vspPending || t - hb.pLastV >= 60000 / C.url)) pace(false, t);
    if (!hb.avPending && t >= hb.nextAP) pace(true, t);

    function pacerAs(at) {
      if (at - hb.pLastV < C.pvarp || at - hb.pLastA < C.refractA) return;
      hb.pLastA = at; hb.avPending = true; hb.avPaced = false; hb.vspPending = false;
      hb.avDue = at + C.sav; hb.nextAP = at + interval;
      hb.n.as++; hbNoteA(at);
      paceQueue.push({ t: at, ev: "AS", mode });
    }
    function pacerVs(at) {
      if (at - hb.pLastV < C.refractV) return; // paced beat / refractory (MedHat's R detector skips it)
      if (hb.avPending && hb.avPaced) {
        const since = at - hb.apAt;
        if (since < C.pavbp) { hb.blanked++; return; }
        if (cfg.vsp && since <= C.vsp) {
          if (!hb.vspPending) {
            hb.vspPending = true; hb.avDue = hb.apAt + C.vsp; hb.n.vs++;
            paceQueue.push({ t: at, ev: "VS", mode });
          }
          return;
        }
      }
      if (!hb.avPending) hb.nextAP = at + interval - C.pav;
      hb.avPending = false; hb.vspPending = false; hb.pLastV = at;
      hb.n.vs++; hbNoteV(at);
      paceQueue.push({ t: at, ev: "VS", mode });
    }
    function pace(atrium, at) {
      if (atrium) {
        hb.n.ap++; hb.pLastA = at; hb.apAt = at; hb.avPending = true; hb.avPaced = true; hb.vspPending = false;
        hb.avDue = at + C.pav; hb.nextAP = at + interval; hbNoteA(at);
        paceQueue.push({ t: at, ev: "AP", mode });
        if (at - hb.lastA >= C.refractA) { hb.lastA = at; events.push({ type: "P", t: at }); hb.nextS = at + hbSinusMs(); }
      } else {
        hb.n.vp++;
        if (hb.vspPending) hb.vspCount++;
        hb.vspPending = false; hb.avPending = false; hb.pLastV = at; hbNoteV(at);
        paceQueue.push({ t: at, ev: "VP", mode });
        if (at - hb.lastV >= C.refractV) {
          hb.lastV = at; events.push({ type: "W", t: at }); hb.nextJ = at + 60000 / C.junction;
        } // else: refractory, the spike lands on her own QRS / ST and nothing happens
      }
    }
  };
  const hbRun = (t) => {
    const cfg = hbCfg();
    const key = `${cfg.lrl}/${cfg.vsp}/${cfg.on}`;
    if (hb.simT === null) {
      hb.simT = t; hb.nextS = t + 20; hb.nextJ = t + 480; hb.nextAP = t + 1000; hb.rate = cfg.lrl; hb.rateT = t;
      hb.cfgKey = key;
      paceQueue.push({ t, ev: "MD", mode: cfg.on ? "DDDR" : "OFF" });
    }
    if (key !== hb.cfgKey) {
      hb.cfgKey = key;
      hb.n = { ap: 0, as: 0, vp: 0, vs: 0 }; hb.vspCount = 0; hb.blanked = 0;
      hb.avPending = false; hb.vspPending = false; hb.nextAP = hb.simT + 60000 / hb.rate;
      paceQueue.push({ t: hb.simT, ev: "MD", mode: cfg.on ? "DDDR" : "OFF" });
    }
    // DDDR: pacing rate ramps toward lower rate + D x (url - lower rate)
    const dt = (t - hb.rateT) / 1000;
    hb.rateT = t;
    const sensor = cfg.lrl + rr.d * (C.url - cfg.lrl);
    const step = sensor - hb.rate;
    hb.rate += step > 5 * dt ? 5 * dt : step < -2 * dt ? -2 * dt : step;
    hb.rate = Math.min(C.url, Math.max(cfg.lrl, hb.rate));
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
        // His sinus node speeds up with demand (70 bpm at rest, +50 at D = 1); the block worsens with D.
        // Every P is sensed (AS). Case settings: pace 150 ms after every P (VIP: 250 ms for 3 beats
        // every 30 s -> the pace lands on his own QRS = pseudo-fusion). Blocked-only: pace only
        // the blocked P waves, 290 ms after the P. Never sooner than the upper tracking rate allows.
        const M = MOBITZ_PACER;
        const cfg = (getPacerConfig && getPacerConfig()) || { exact: true, vip: true };
        if (mbPos === 0) mbRatio = rr.d >= 0.6 ? 2 : rr.d >= 0.3 ? 3 : 4;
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
        const nextP = a + 60000 / (70 + 50 * rr.d);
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
          events.push({ type: "W", t: vAt, room: nextP - vAt });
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
  const cfgNow = () => (getPacerConfig && getPacerConfig()) || { exact: true, vip: true };
  // pacer status like the firmware's "pacer" event (null when this case has no pacing)
  heart.status = () => {
    if (modeId === 3) {
      const cfg = hbCfg();
      const aT = hb.n.ap + hb.n.as;
      const vT = hb.n.vp + hb.n.vs;
      return {
        case: 3,
        mode: cfg.on ? "DDDR" : "OFF",
        lrl: cfg.lrl,
        url: C.url,
        sav: C.sav,
        pav: C.pav,
        pavbp: C.pavbp,
        vspMs: C.vsp,
        vsp: cfg.vsp ? 1 : 0,
        on: cfg.on ? 1 : 0,
        pvarp: C.pvarp,
        apPct: aT ? (100 * hb.n.ap) / aT : 0,
        vpPct: vT ? (100 * hb.n.vp) / vT : 0,
        aRate: hb.aI ? 60000 / hb.aI : 0,
        vRate: hb.vI ? 60000 / hb.vI : 0,
        rate: hb.rate,
        sensor: cfg.lrl + rr.d * (C.url - cfg.lrl),
        interval: Math.round(60000 / hb.rate),
        vspCount: hb.vspCount,
        blanked: hb.blanked,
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
