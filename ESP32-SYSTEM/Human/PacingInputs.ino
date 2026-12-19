// ---------- Pacing pulses from the MedHat ESP32 (the pacemaker) ----------
//   GPIO21 <- MedHat GPIO19: atrial pace
//   GPIO22 <- MedHat GPIO18: ventricular pace
// A pace is a short HIGH pulse (the MedHat sends 8 ms). Only a pulse 2 .. 30 ms long counts,
// so a line that just floats HIGH (MedHat unplugged or rebooting, INPUT_PULLUP) never paces.
// The sampler only notes the time; the mode code (Mode2_SickSinus.ino, Mode3_MobitzII.ino) decides what the
// heart does with it, so modes that don't support pacing simply ignore it.

volatile unsigned long paceAAtMs = 0, paceVAtMs = 0;   // millis() of the rising edge
volatile bool paceAPending = false, paceVPending = false;
volatile uint32_t paceVCount = 0;   // accepted ventricular pulses (Mode 3 flashes the green LED on each)
volatile uint32_t paceACount = 0;   // accepted atrial pulses (for PACE_DEBUG)

// How the pulses are read: a 1 ms esp_timer samples both lines (like the MedHat samples its
// atrial lead). A pace = the line HIGH for 2 .. 30 samples in a row. One LOW sample inside a
// pulse is a glitch (servo current on the ground) and does not end it; it ends after 2 LOW
// samples. A line that stays HIGH longer than 30 ms (MedHat unplugged / rebooting with
// INPUT_PULLUP) never paces. On the board, the old edge interrupt lost most ventricular
// pulses sent 150 ms after the P, while the atrium servo moves.
#include <esp_timer.h>

const int PACE_MIN_SAMPLES = 2;      // 2 ms (the MedHat sends 8 ms)
const int PACE_MAX_SAMPLES = 30;     // 30 ms
const bool PACE_DEBUG = true;        // print "[pace] ..." every 5 s on the Serial Monitor (Mode 3)

// struct PaceLine is declared in Human.ino (before the prototypes Arduino generates)
PaceLine paceALine = { 0, 2, false }, paceVLine = { 0, 2, false };
volatile uint32_t paceVShort = 0, paceVLong = 0, paceVHighSamples = 0;   // for PACE_DEBUG
esp_timer_handle_t paceSampleTimer = NULL;

// One sample of one line. Returns the pulse width in ms when a pulse just ended, else 0.
int paceSample(PaceLine &l, bool high, bool vent) {
  if (high) {
    if (vent) paceVHighSamples++;
    l.lowRun = 0;
    if (!l.tooLong && ++l.highRun > PACE_MAX_SAMPLES) {
      l.tooLong = true;
      if (vent) paceVLong++;
    }
    return 0;
  }
  if (l.lowRun < 1000) l.lowRun++;
  if (l.lowRun < 2 || l.highRun == 0) return 0;   // still inside the pulse (1 LOW = glitch), or idle
  int w = l.highRun;
  bool wasLong = l.tooLong;
  l.highRun = 0;
  l.tooLong = false;
  if (wasLong) return 0;
  if (w < PACE_MIN_SAMPLES) {
    if (vent) paceVShort++;
    return 0;
  }
  return w;
}

void paceSampleCb(void *arg) {
  unsigned long now = millis();
  int w = paceSample(paceALine, digitalRead(paceAtrialInPin) == HIGH, false);
  if (w) {
    paceAAtMs = now - (unsigned long)(w + 2);          // rising edge = 2 LOW samples + width ago
    paceAPending = true;
    paceACount++;
  }
  w = paceSample(paceVLine, digitalRead(paceVentInPin) == HIGH, true);
  if (w) {
    paceVAtMs = now - (unsigned long)(w + 2);
    paceVPending = true;
    paceVCount++;
  }
}

void pacingInputsSetup() {
  pinMode(paceAtrialInPin, INPUT_PULLUP);
  pinMode(paceVentInPin, INPUT_PULLUP);
  esp_timer_create_args_t args = {};
  args.callback = paceSampleCb;
  args.name = "paceSample";
  esp_timer_create(&args, &paceSampleTimer);
  esp_timer_start_periodic(paceSampleTimer, 1000);   // every 1 ms
}

// PACE_DEBUG: call from the mode loop. Every 5 s: ventricular pulses accepted / too short /
// too long, and how many ms the line was HIGH. MedHat sends 8 ms per pulse, so HIGH ms should
// be about 8 x accepted. HIGH ms = 0 -> nothing arrives on GPIO22 (wire / common GND).
void pacingInputsDebug() {
  if (!PACE_DEBUG) return;
  static unsigned long last = 0;
  if (millis() - last < 5000) return;
  last = millis();
  Serial.printf("[pace] V accepted %lu, too short %lu, too long %lu, line HIGH %lu ms, GPIO22 now %s | A (GPIO21) accepted %lu\n",
                (unsigned long)paceVCount, (unsigned long)paceVShort, (unsigned long)paceVLong,
                (unsigned long)paceVHighSamples, digitalRead(paceVentInPin) == HIGH ? "HIGH" : "LOW",
                (unsigned long)paceACount);
}

// Is an atrial pace waiting? at = its millis(). Does not clear it.
bool peekAtrialPace(unsigned long &at) {
  if (!paceAPending) return false;
  at = paceAAtMs;
  return true;
}

void clearAtrialPace() {
  paceAPending = false;
}

// Is a ventricular pace waiting? at = its millis(). Does not clear it.
// Ventricular pulses accepted so far (a function, so files joined before this one can use it)
uint32_t ventPaceCount() {
  return paceVCount;
}

// millis() of the last ventricular pulse (its rising edge), whether or not it was used
unsigned long lastVentPaceAt() {
  return paceVAtMs;
}

bool peekVentricularPace(unsigned long &at) {
  if (!paceVPending) return false;
  at = paceVAtMs;
  return true;
}

// Take a waiting ventricular pace (clears it). at = its millis().
bool takeVentricularPace(unsigned long &at) {
  if (!paceVPending) return false;
  at = paceVAtMs;
  paceVPending = false;
  return true;
}

// Drop anything that came in before the mode started
void clearPacingInputs() {
  paceAPending = false;
  paceVPending = false;
}
