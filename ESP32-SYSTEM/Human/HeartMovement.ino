// ---------- Shared servo helpers (used by every mode) ----------

// Heart rate from the potentiometer: 40 .. 150 BPM
// (fixed HUMAN_FIXED_BPM when the board has no pots, see Human.ino)
int selectBpm() {
#if HUMAN_HAS_POTS
  int raw = analogRead(bpmPotentiometerPin);
  return map(raw, 0, 4095, 40, 150);
#else
  return HUMAN_FIXED_BPM;
#endif
}

// Move a servo smoothly from ang1 to ang2 in durationMs.
// Keeps reading the buttons and stops at once if the mode changes.
void moveServo(Servo &s, int ang1, int ang2, unsigned long durationMs) {
  if (modeChanged) return;             // abandon the beat immediately

  if (durationMs == 0 || ang1 == ang2) {
    s.write(ang2);
    return;
  }

  unsigned long start = millis();
  unsigned long elapsed;

  while ((elapsed = millis() - start) < durationMs) {
    pollButtons();
    if (modeChanged) return;           // don't finish the old mode's movement

    float t = (float)elapsed / durationMs;
    s.write(ang1 + (int)((ang2 - ang1) * t));
    ecgPlotTick();
    delay(10);
  }
  s.write(ang2);
}

// One contraction + relaxation of one chamber. Takes 2 x moveMs.
void servoBeat(Servo &s, unsigned long moveMs) {
  moveServo(s, SERVO_REST, SERVO_CONTRACT, moveMs);
  moveServo(s, SERVO_CONTRACT, SERVO_REST, moveMs);
}

// Wait durationMs without freezing the buttons or the Serial Plotter.
// Used between the atrial and the ventricular contraction (the PR interval).
void heartWait(unsigned long durationMs) {
  unsigned long start = millis();
  while (millis() - start < durationMs) {
    pollButtons();
    if (modeChanged) return;
    ecgPlotTick();
    delay(1);
  }
}
