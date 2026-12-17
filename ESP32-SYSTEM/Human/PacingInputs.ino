// ---------- Pacing pulses from the MedHat ESP32 (the pacemaker) ----------
//   GPIO21 <- MedHat GPIO19: atrial pace
//   GPIO22 <- MedHat GPIO18: ventricular pace
// A pace is a short HIGH pulse (the MedHat sends 4 ms). Only a pulse 1 .. 30 ms long counts,
// so a line that just floats HIGH (MedHat unplugged or rebooting, INPUT_PULLUP) never paces.
// The interrupt only notes the time; the mode code (Mode2_SickSinus.ino) decides what the
// heart does with it, so modes that don't support pacing simply ignore it.

const unsigned long PACE_MIN_US = 1000;
const unsigned long PACE_MAX_US = 30000;

volatile unsigned long paceARiseUs = 0, paceVRiseUs = 0;
volatile unsigned long paceAAtMs = 0, paceVAtMs = 0;   // millis() of the rising edge
volatile bool paceAPending = false, paceVPending = false;

void IRAM_ATTR paceAtrialIsr() {
  unsigned long now = micros();
  if (digitalRead(paceAtrialInPin) == HIGH) {
    paceARiseUs = now;
  } else if (paceARiseUs != 0) {
    unsigned long width = now - paceARiseUs;
    if (width >= PACE_MIN_US && width <= PACE_MAX_US) {
      paceAAtMs = millis() - width / 1000;
      paceAPending = true;
    }
    paceARiseUs = 0;
  }
}

void IRAM_ATTR paceVentIsr() {
  unsigned long now = micros();
  if (digitalRead(paceVentInPin) == HIGH) {
    paceVRiseUs = now;
  } else if (paceVRiseUs != 0) {
    unsigned long width = now - paceVRiseUs;
    if (width >= PACE_MIN_US && width <= PACE_MAX_US) {
      paceVAtMs = millis() - width / 1000;
      paceVPending = true;
    }
    paceVRiseUs = 0;
  }
}

void pacingInputsSetup() {
  pinMode(paceAtrialInPin, INPUT_PULLUP);
  pinMode(paceVentInPin, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(paceAtrialInPin), paceAtrialIsr, CHANGE);
  attachInterrupt(digitalPinToInterrupt(paceVentInPin), paceVentIsr, CHANGE);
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
