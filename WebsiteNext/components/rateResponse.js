// Rate response (sensor-driven pacing rate) and vitals alarms.
// Same numbers as MedHat Mode1_SickSinus.ino and pacemaker_vitals_parameters.md.
// The three pots stand in for a rate-response sensor: they describe how much cardiac
// output the body asks for. Real pacemakers use an accelerometer or minute ventilation.
//
//   D = 0.5*sweat + 0.3*tempNorm + 0.2*lowBP        each part 0..1
//   sensorRate = LRL + D * (URL - LRL)

export const RATE_RESPONSE = {
  lrl: 60, // lower rate, BPM (case study)
  url: 120, // upper sensor rate, BPM (project choice: below the 150 BPM Wenckebach point)
  weights: { sweat: 0.5, temp: 0.3, lowBp: 0.2 },
  tempFrom: 36.5, // tempNorm = 0 here ...
  tempTo: 39, // ... and 1 here or above
  bpFrom: 110, // lowBP = 0 here or above ...
  bpTo: 80, // ... and 1 here or below
  upBpmPerS: 5, // pacing rate ramps toward the sensor rate at most this fast
  downBpmPerS: 2,
};

const clamp01 = (x) => Math.min(1, Math.max(0, x));
const num = (x) => typeof x === "number" && isFinite(x);

// vitals: {sweat %, temp degC, pressure mmHg}. Missing values count as 0 demand.
export function demandFromVitals(v) {
  const R = RATE_RESPONSE;
  const sweat = v && num(v.sweat) ? clamp01(v.sweat / 100) : 0;
  const temp = v && num(v.temp) ? clamp01((v.temp - R.tempFrom) / (R.tempTo - R.tempFrom)) : 0;
  const lowBp = v && num(v.pressure) ? clamp01((R.bpFrom - v.pressure) / (R.bpFrom - R.bpTo)) : 0;
  const d = clamp01(R.weights.sweat * sweat + R.weights.temp * temp + R.weights.lowBp * lowBp);
  return { d, sweat, temp, lowBp, sensor: R.lrl + d * (R.url - R.lrl) };
}

// Moves the pacing rate toward the sensor rate, limited to the ramp speeds. dtS in seconds.
export function rampRate(rate, sensor, dtS) {
  const R = RATE_RESPONSE;
  const step = sensor - rate;
  const up = R.upBpmPerS * dtS;
  const down = R.downBpmPerS * dtS;
  const next = rate + (step > up ? up : step < -down ? -down : step);
  return Math.min(R.url, Math.max(R.lrl, next));
}

// Alarm limits from pacemaker_vitals_parameters.md ("Alarms on the website").
export const ALARM_LIMITS = { feverC: 38.5, lowSbp: 90, lowHr: 40, highHr: 130 };

// Returns the active alarms: [{key, text, level}]. hr may be null (no beats detected).
// pacer: latest MedHat "pacer" status (or null). Mode 2 (DDD) adds the upper tracking rate alarm.
export function activeAlarms(vitals, hr, pacer) {
  const L = ALARM_LIMITS;
  const out = [];
  if (vitals && num(vitals.temp) && vitals.temp > L.feverC)
    out.push({ key: "fever", text: `Fever: ${vitals.temp.toFixed(1)} °C (above ${L.feverC} °C)` });
  if (vitals && num(vitals.pressure) && vitals.pressure < L.lowSbp)
    out.push({ key: "lowBp", text: `Low blood pressure: ${Math.round(vitals.pressure)} mmHg systolic (below ${L.lowSbp})` });
  if (num(hr) && hr < L.lowHr)
    out.push({ key: "brady", text: `Heart rate low: ${Math.round(hr)} bpm (below ${L.lowHr})` });
  if (num(hr) && hr > L.highHr)
    out.push({ key: "tachy", text: `Heart rate high: ${Math.round(hr)} bpm (above ${L.highHr})` });
  if (pacer && pacer.case === 3 && pacer.on === 0)
    out.push({ key: "pacerOff", text: "Pacemaker off: complete heart block, the ventricle beats only on its own junctional rhythm" });
  if (pacer && pacer.case === 3 && pacer.on !== 0 && num(pacer.vspCount) && pacer.vspCount > 0)
    out.push({
      key: "vsp",
      text: `Safety pacing ${pacer.vspCount}× : spikes on her own QRS that do not capture (pseudofusion, not a malfunction). The case fixed it with lower rate 65`,
    });
  if (pacer && (pacer.case === 2 || pacer.case === 3) && num(pacer.aRate) && num(pacer.url) && pacer.aRate > pacer.url)
    out.push({
      key: "utr",
      text: `Atrial rate ${Math.round(pacer.aRate)} bpm is above the upper tracking rate (${pacer.url}): not every P wave gets a ventricular beat`,
    });
  return out;
}
