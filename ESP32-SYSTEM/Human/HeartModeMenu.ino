// ---------- Mode menu: buttons, LEDs, and which mode runs ----------
// To add a mode: give it a file with <mode>Heart(), <mode>Ecg() and <mode>Reset(),
// then add it to resetModeState() and HeartMode() here, and to ecgCurrentLevel()
// in EcgSignals.ino.

unsigned long lastPressMs[4] = { 0, 0, 0, 0 };

// Safe to call from anywhere, including inside moveServo()
void pollButtons() {
  for (int i = 0; i < NUM_MODES; i++) {
    bool now = digitalRead(BTNs[i]);
    if (lastState[i] == HIGH && now == LOW && millis() - lastPressMs[i] > 30) {
      lastPressMs[i] = millis();
      if (i != currentMode) {
        currentMode = i;
        modeChanged = true;
        for (int j = 0; j < NUM_MODES; j++) digitalWrite(LEDs[j], j == i ? HIGH : LOW);
      }
    }
    lastState[i] = now;
  }
}

// Put everything back to a clean state when switching modes
void resetModeState() {
  atriumServo.write(SERVO_REST);
  ventricleServo.write(SERVO_REST);

  normalReset();
  sickSinusReset();
  mobitzReset();
  heartBlockReset();
  atrialSenseOff();                    // atrial sense line LOW until Mode 3 / Mode 4 arms it again
}

void HeartMode() {
  pollButtons();
  if (modeChanged) {
    modeChanged = false;
    resetModeState();
  }

  switch (currentMode) {
    case MODE_NORMAL:      normalHeart();     break;
    case MODE_SICK_SINUS:  sickSinusHeart();  break;
    case MODE_MOBITZ_II:   mobitzHeart();     break;
    case MODE_HEART_BLOCK: heartBlockHeart(); break;
  }

  ecgPlotTick();
}
