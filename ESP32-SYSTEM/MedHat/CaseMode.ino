// The case picked on the website.
// The website sends "mode" as {"mode":0..3}, or null when nothing is picked:
//   0 Normal, 1 Sick sinus, 2 Mobitz II, 3 Complete heart block.

const char *CASE_NAMES[4] = { "Normal", "Sick sinus", "Mobitz II", "Complete heart block" };

void onModeEvent(const char *json) {
  const char *p = strstr(json, "\"mode\":");
  if (!p) return;
  p += 7;
  int m = (*p >= '0' && *p <= '9') ? atoi(p) : -1;   // null -> -1
  if (m > 3) m = -1;
  if (m == caseMode) return;
  caseMode = m;
  if (PACER_LOG || !ECG_SERIAL_PLOT) {
    Serial.print("[case] ");
    Serial.println(caseMode < 0 ? "none" : CASE_NAMES[caseMode]);
  }
}

// Called for every ECG sample (every 4 ms) from ecgSampleTask.
void caseTick(uint32_t now, uint16_t mv) {
  // Runs in every case: its detector keeps learning, and it starts/stops itself on case 1.
  pacemakerTick(now, mv);

  switch (caseMode) {
    case 0: normalTick(now, mv); break;
    case 2: mobitzIITick(now, mv); break;
    case 3: completeHeartBlockTick(now, mv); break;
    default: break;
  }
}
