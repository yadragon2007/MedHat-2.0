// Heart rate (BPM) from the ECG samples, worked out in the browser.
//
//   BPM = 60 / mean of the last 4 RR intervals (s)
//
// The RR interval is the time between two R peaks (the tall spike of each QRS).
// Every mode on the Human ESP32 draws the same shape: R peak ~0.60 above the
// baseline, P and T waves at most ~0.15 (see the Mode*.ino files). So a beat is
// any rise above half of the recent R height, and the R peak is the highest
// sample of that rise. P and T waves never get that high.
// Pacemaker spikes from MedHat are a single sample tall, so every sample first goes
// through a median of the last 3 samples: one-sample spikes (pacing, ADC noise) vanish,
// a real R wave (several samples wide) stays. So pacing does not count as a beat, except in
// Mode 3 (complete heart block): there the ventricular spike is 2 samples wide and as tall as an R
// (Mode3_CompleteHeartBlock.ino), so each paced beat is counted once (its QRS is in the refractory).

const BPM = {
  threshold: 0.5,      // beat = signal above this fraction of the recent R height
  minRiseMv: 60,       // smaller rises are noise (no mode selected = flat line)
  refractoryMs: 250,   // ignore anything this soon after a beat (max 240 BPM)
  peakHalfLifeMs: 5000, // how fast the remembered R height fades (survives a 3 s sinus pause)
  baselineTauMs: 2000,  // how slowly the baseline follows the signal
  timeoutMs: 4000,     // no beat for this long -> show "--" (below 15 BPM)
  averageBeats: 4,     // BPM from the mean of the last 4 RR intervals, like a bedside monitor,
                       // so a long-short rhythm (paced + own beats) doesn't make it jump around
};

// The function itself: RR interval in seconds -> beats per minute
export function calcBpm(rrSeconds) {
  if (!(rrSeconds > 0)) return null;
  return 60 / rrSeconds;
}

// Feeds on samples {t (ms), ecg (mV)} one at a time and finds the R peaks.
//   const det = createBeatDetector();
//   det.add(t, mv)   -> BPM of the beat that just ended, or null
//   det.bpm(tNow)    -> latest BPM, or null if no beat for BPM.timeoutMs
//   det.reset()
export function createBeatDetector() {
  let baseline, peakHeight, lastT, inBeat, best, lastBeatT, lastBeatHeight, beats, rrSeconds, lastBpm;
  let win; // last 3 raw samples [{t, mv}] for the median
  let rrList; // last few RR intervals, s

  const reset = () => {
    baseline = null;    // mV
    peakHeight = 0;     // remembered R height above baseline, mV
    lastT = null;
    inBeat = false;     // currently above the threshold
    best = null;        // {t, mv} highest sample of the current rise
    lastBeatT = null;   // ms, time of the last R peak
    lastBeatHeight = 0; // its height above the baseline, mV
    beats = 0;          // peaks found since the last reset
    rrSeconds = null;
    lastBpm = null;
    win = [];
    rrList = [];
  };
  reset();

  const add = (tRaw, mvRaw) => {
    if (lastT !== null && tRaw < lastT) reset();          // ESP32 rebooted: its clock restarted
    // median of 3: drop one-sample spikes (pacing pulses, ADC glitches). Uses the middle sample's time.
    win.push({ t: tRaw, mv: mvRaw });
    if (win.length > 3) win.shift();
    if (win.length < 3) return null;
    const sorted = [win[0].mv, win[1].mv, win[2].mv].sort((a, b) => a - b);
    const t = win[1].t;
    const mv = sorted[1];
    const dt = lastT === null ? 0 : t - lastT;
    lastT = t;

    if (baseline === null) baseline = mv;
    const height = mv - baseline;

    // remembered R height: jumps up to any taller sample, fades slowly otherwise
    peakHeight *= Math.pow(0.5, dt / BPM.peakHalfLifeMs);
    if (height > peakHeight) peakHeight = height;

    const level = Math.max(BPM.threshold * peakHeight, BPM.minRiseMv);
    let result = null;

    if (height > level) {
      if (!inBeat) { inBeat = true; best = { t, mv }; }
      else if (mv > best.mv) best = { t, mv };
    } else {
      if (inBeat) {
        inBeat = false;
        // the rise is over: its highest sample is the R peak
        const h = best.mv - baseline;
        if (lastBeatT === null || best.t - lastBeatT >= BPM.refractoryMs) {
          beats++;
          // the very first rises can be P waves (no R height known yet), so the
          // first RR interval is skipped: BPM shows from the third peak on
          if (beats >= 3) {
            rrSeconds = (best.t - lastBeatT) / 1000;
            rrList.push(rrSeconds);
            if (rrList.length > BPM.averageBeats) rrList.shift();
            lastBpm = calcBpm(rrList.reduce((a, b) => a + b, 0) / rrList.length);
            result = lastBpm;
          }
          lastBeatT = best.t;
          lastBeatHeight = h;
        } else if (h > lastBeatHeight) {
          // a taller rise right after the last "beat": that one was really a P wave,
          // so this is the R peak and it takes its place
          lastBeatT = best.t;
          lastBeatHeight = h;
        }
      }
      // baseline only follows the signal outside the QRS, so R peaks don't drag it up
      baseline += (mv - baseline) * Math.min(1, dt / BPM.baselineTauMs);
    }
    return result;
  };

  const bpm = (tNow) => {
    if (lastBpm === null || lastBeatT === null) return null;
    if (tNow - lastBeatT > BPM.timeoutMs) return null;
    return lastBpm;
  };

  return { add, bpm, reset, rr: () => rrSeconds };
}
