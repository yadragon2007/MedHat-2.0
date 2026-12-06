// ---------- Synthetic NORMAL ECG, streamed over socket.io ----------
// Same idea as Human/EcgSignals.ino: each wave (P, Q, R, S, T) is a Gaussian bump.
// Output is in millivolts (baseline 0 mV, R peak about 1.2 mV), like lead II.
//
// Every ECG_SAMPLE_MS a sample is made. Every ECG_BATCH samples one socket.io
// event is sent:
//   event "ecg", payload: [ {"t":<ms>,"ecg":<mV>}, ..., {"t":<ms>,"ecg":<mV>,"hr":<bpm>} ]
// The field names match the website's existing format ({t, hr, ...} objects,
// arrays allowed), with one new field "ecg".

const unsigned long ECG_SAMPLE_US = 4000;      // 250 Hz sampling
const int   ECG_BATCH        = 10;             // 10 samples per event -> 25 events/s
const float ECG_DEFAULT_BPM  = 72.0f;          // normal resting rate
const bool  ECG_USE_RATE_POT = false;          // true: pot on GPIO32 sets 60-100 BPM
const bool  ECG_SERIAL_PLOT  = false;          // true: also print samples for the Serial Plotter

static inline float ecgGauss(float t, float amp, float center, float sigma) {
  float d = (t - center) / sigma;
  return amp * expf(-0.5f * d * d);
}

// One normal PQRST beat. t = ms since the beat started, rr = ms per beat.
// Returns millivolts. Intervals are in the normal adult range:
// PR ~160 ms, QRS ~90 ms, QT ~400 ms at 60 BPM (shortened with rate, Bazett).
float normalEcgSample(float t, float rr) {
  const float rPos = 250.0f;                          // R peak 250 ms into the beat
  float qt = 400.0f * sqrtf(rr / 1000.0f);            // QT shortens as the rate rises
  float v = 0.0f;
  v += ecgGauss(t,  0.15f, rPos - 160.0f, 22.0f);     // P wave (atrial depolarization)
  v += ecgGauss(t, -0.10f, rPos - 28.0f,   8.0f);     // Q wave
  v += ecgGauss(t,  1.20f, rPos,          10.0f);     // R wave
  v += ecgGauss(t, -0.25f, rPos + 28.0f,   9.0f);     // S wave
  v += ecgGauss(t,  0.30f, rPos + 0.70f * qt, 0.10f * qt);  // T wave (repolarization)
  return v;
}

float ecgReadBpm() {
  if (!ECG_USE_RATE_POT) return ECG_DEFAULT_BPM;
  return 60.0f + 40.0f * analogRead(ratePot) / 4095.0f; // 60-100 BPM, ADC1 (OK with WiFi)
}

// Call every loop(). Non-blocking: catches up on the samples that are due.
void normalEcgUpdate() {
  static unsigned long nextSampleUs = micros();
  static uint32_t sampleCount = 0;               // t = sampleCount * 4 ms (evenly spaced)
  static float beatT = 0.0f;                     // ms into the current beat
  static float bpm = ECG_DEFAULT_BPM;
  static float rr  = 60000.0f / ECG_DEFAULT_BPM;
  static unsigned long senseLedOff = 0;
  static char  msg[600];
  static int   msgLen = 0;
  static int   inBatch = 0;

  // If loop() stalled for a long time, skip ahead instead of bursting old samples
  if ((long)(micros() - nextSampleUs) > 200000L) nextSampleUs = micros();

  while ((long)(micros() - nextSampleUs) >= 0) {
    nextSampleUs += ECG_SAMPLE_US;
    const float dt = ECG_SAMPLE_US / 1000.0f;

    beatT += dt;
    if (beatT >= rr) {                           // new beat: pick up any rate change here
      beatT -= rr;
      bpm = ecgReadBpm();
      rr  = 60000.0f / bpm;
    }

    // Small baseline noise so it doesn't look perfectly synthetic
    float noise = ((float)random(-100, 101)) * 0.0001f;  // +-0.01 mV
    float mv = normalEcgSample(beatT, rr) + noise;
    uint32_t t = sampleCount++ * (ECG_SAMPLE_US / 1000);

    // Sense LED flashes on each R peak
    if (beatT >= 250.0f && beatT < 250.0f + dt) {
      digitalWrite(SenseLED, HIGH);
      senseLedOff = millis() + 60;
    }

    if (ECG_SERIAL_PLOT) Serial.println(mv, 3);

    // Build the event text: ["ecg",[{...},{...}]]
    if (inBatch == 0) msgLen = snprintf(msg, sizeof(msg), "[\"ecg\",[");
    inBatch++;
    if (inBatch < ECG_BATCH) {
      msgLen += snprintf(msg + msgLen, sizeof(msg) - msgLen,
                         "{\"t\":%lu,\"ecg\":%.3f},", (unsigned long)t, mv);
    } else {                                     // last sample also carries the BPM
      msgLen += snprintf(msg + msgLen, sizeof(msg) - msgLen,
                         "{\"t\":%lu,\"ecg\":%.3f,\"hr\":%.0f}]]", (unsigned long)t, mv, bpm);
      if (socketReady && socketIO.isConnected()) socketIO.sendEVENT(msg, msgLen);
      inBatch = 0;                               // samples made while offline are dropped
    }
  }

  if (senseLedOff && (long)(millis() - senseLedOff) >= 0) {
    digitalWrite(SenseLED, LOW);
    senseLedOff = 0;
  }
}
