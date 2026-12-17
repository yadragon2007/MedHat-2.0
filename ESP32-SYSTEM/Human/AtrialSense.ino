// ---------- Atrial sense output to the MedHat ESP32 (its "atrial lead") ----------
//   GPIO14 -> MedHat GPIO16 (INPUT_PULLDOWN there, rising-edge interrupt). Common GND.
// A real DDD pacemaker senses the atrium through its own lead, not from the surface ECG.
// On the ECG, the blocked P waves of 2:1 block sit on the T wave, so the MedHat could not find them.
// So Mode 3 (Mobitz II) and Mode 4 (complete heart block) send a 4 ms HIGH pulse at the onset of every sinus P wave,
// conducted or blocked (Mode 4: every sinus P, not the paced ones). The line is LOW the rest of the time
// and in every other mode.
// The pulse is ended by a one-shot esp_timer, so nothing waits for it.

#include <esp_timer.h>

const uint64_t ATRIAL_SENSE_PULSE_US = 4000;
esp_timer_handle_t atrialSenseTimer = NULL;
esp_timer_handle_t atrialSenseStartTimer = NULL;   // fires the pulse at a scheduled time

void atrialSensePulse();
volatile bool atrialSenseArmed = false;          // a scheduled pulse has not fired yet
volatile unsigned long atrialSenseArmedAt = 0;   // its millis()

void atrialSenseStartCb(void *arg) {
  atrialSenseArmed = false;
  atrialSensePulse();
}

void atrialSenseEnd(void *arg) {
  digitalWrite(atrialSenseOutPin, LOW);
}

void atrialSenseSetup() {
  pinMode(atrialSenseOutPin, OUTPUT);
  digitalWrite(atrialSenseOutPin, LOW);
  esp_timer_create_args_t args = {};
  args.callback = atrialSenseEnd;
  args.name = "atrialSense";
  esp_timer_create(&args, &atrialSenseTimer);
  esp_timer_create_args_t args2 = {};
  args2.callback = atrialSenseStartCb;
  args2.name = "atrialSenseAt";
  esp_timer_create(&args2, &atrialSenseStartTimer);
}

// Start one pulse now (call at the P wave onset)
void atrialSensePulse() {
  if (atrialSenseTimer == NULL) return;
  esp_timer_stop(atrialSenseTimer);              // in case the last pulse is still running
  digitalWrite(atrialSenseOutPin, HIGH);
  esp_timer_start_once(atrialSenseTimer, ATRIAL_SENSE_PULSE_US);
}

// Send the pulse at millis() == atMs, on time even while the main loop is busy moving a servo
// (the loop used to send it late, after the servo move, so the MedHat paced late).
// A new call replaces the pending one. atMs already passed -> pulse now.
void atrialSensePulseAt(unsigned long atMs) {
  if (atrialSenseStartTimer == NULL) return;
  esp_timer_stop(atrialSenseStartTimer);
  // The loop arms the NEXT P in the same millisecond the timer should fire for THIS P.
  // Stopping the timer then cancelled this P's pulse (MedHat missed it and paced the atrium).
  // So if the pending pulse is due already, send it now before re-arming.
  if (atrialSenseArmed && (long)(millis() - atrialSenseArmedAt) >= 0) {
    atrialSenseArmed = false;
    atrialSensePulse();
  }
  atrialSenseArmed = true;
  atrialSenseArmedAt = atMs;
  long waitMs = (long)(atMs - millis());
  if (waitMs <= 0) { atrialSenseArmed = false; atrialSensePulse(); return; }
  esp_timer_start_once(atrialSenseStartTimer, (uint64_t)waitMs * 1000ULL);
}

// Force the line LOW (on every mode change)
void atrialSenseOff() {
  if (atrialSenseStartTimer != NULL) esp_timer_stop(atrialSenseStartTimer);
  atrialSenseArmed = false;
  if (atrialSenseTimer != NULL) esp_timer_stop(atrialSenseTimer);
  digitalWrite(atrialSenseOutPin, LOW);
}
