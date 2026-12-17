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
      "P waves come at a regular rate.",
      "The PR interval stays the same on the conducted beats (it does not grow longer first).",
      "Every few beats a P wave is not followed by a QRS: a dropped ventricular beat (3:2 here).",
    ],
    heart: "The atrium beats every time; every third beat the ventricle does not follow.",
    pacemaker: "Dual chamber pacing (DDD), lower rate 60 bpm, AV delay 150 to 180 ms, to pace the dropped beat.",
    caseStudy: {
      patient: "80-year-old man with intermittent Mobitz type II AV block.",
      findings: [
        "Underlying first degree AV block, PR interval 250 ms.",
        "Baseline second degree AV block with 2:1 conduction on the 12-lead ECG.",
      ],
      treatment:
        "Dual chamber pacemaker in DDD mode, lower rate 60 bpm, paced AV delay 180 ms, sensed AV delay 150 ms.",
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
      "P waves at their own regular rate (set by the pot).",
      "QRS complexes at a slow escape rate of about 40 bpm.",
      "No link between P and QRS: the PR interval changes on every beat (AV dissociation).",
    ],
    heart: "Atrium and ventricle beat independently of each other.",
    pacemaker: "Dual chamber pacing (DDD/DDDR), lower rate 60 bpm, to keep the ventricle at a safe rate.",
    caseStudy: {
      patient: "57-year-old woman with dizziness from episodes of complete heart block and bradycardia.",
      findings: [
        "Episodes of complete heart block with a slow ventricular rate.",
        "After implant, the ECG showed pseudofusion beats that looked like a malfunction but were not.",
      ],
      treatment:
        "Dual chamber pacemaker in DDDR mode, lower rate 60 bpm, paced AV delay 180 ms, sensed AV delay 150 ms.",
      source:
        "Akbarzadeh MA et al. Pseudofusion in a dual chamber pacemaker. J Arrhythm 2015. doi:10.1016/j.joa.2015.09.003",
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

const rand = (a, b) => a + Math.random() * (b - a);

// Demo pacemaker (Mode 1 only, like Mode1_SickSinus.ino): same rules as the firmware.
//   AAI: no atrial beat for one pacing interval (1000 ms at rest, shorter with rate response) -> atrial pace (AP).
//   2 of the last 4 atrial beats not conducted -> DDD: ventricular pace (VP) 250 ms after the atrial beat.
//   4 conducted in a row -> back to AAI.
// onPace({t, ev: "AP" | "VP" | "MD", mode: "AAI" | "DDD"}) is called when the demo clock reaches each event.
const DEMO_AV = 250;
const DEMO_PR = 200;

// getVitals(): latest demo pot values {sweat, temp, pressure}, used for the rate response (Mode 1)
export function createDemoHeart(modeId, onPace, getVitals) {
  const events = []; // {type: "P" | "V", t}
  const paceQueue = []; // pacing events not reported yet, in time order
  let nextA = 0;
  let nextV = 0; // complete heart block only
  let beatsLeft = Math.round(rand(8, 10)); // sick sinus
  let conducted = 0; // Mobitz II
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
        events.push({ type: "P", t: a });
        if (conducted < 2) {
          events.push({ type: "V", t: a + 200 });
          conducted++;
        } else {
          conducted = 0; // dropped beat: P with no QRS
        }
        nextA = a + 60000 / 75;
      } else {
        events.push({ type: "P", t: a });
        nextA = a + 60000 / 75;
      }
    }
    if (modeId === 3) {
      while (nextV <= t + 400) {
        events.push({ type: "V", t: nextV + 700 });
        nextV += 60000 / 40;
      }
    }
  };

  let started = false;
  const heart = (t) => {
    if (!started) {
      // start the rhythm now, not at t = 0 (no burst of old beats and pulses after a case switch)
      started = true;
      nextA = t;
      nextV = t;
    }
    if (modeId === 1) updateRate(t);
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
      y += e.type === "P" ? pWave(dt) : qrst(dt);
    }
    return y;
  };
  // pacer status like the firmware's "pacer" event (null when this case has no pacing)
  heart.status = () => {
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
