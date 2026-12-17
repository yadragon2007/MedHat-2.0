// ECG on GPIO33: sampled at exactly 250 Hz on its own task, so WiFi / socket.io stalls
// in loop() can't make the sample timing uneven. loop() sends what it collects.
//   event "ecg", payload: [ {"t":<ms>,"ecg":<mV>}, ... ]

const uint32_t ECG_SAMPLE_MS = 4;     // 250 Hz
const int      ECG_BATCH     = 10;    // samples per "ecg" event -> 25 events/s

struct EcgSample {
  uint32_t t;     // ms = sample number * 4, evenly spaced
  uint16_t mv;    // calibrated millivolts at GPIO33
};
QueueHandle_t ecgQueue;

void ecgSampleTask(void *param) {
  uint32_t n = 0;
  TickType_t lastWake = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(ECG_SAMPLE_MS));
    EcgSample s;
    s.t  = n++ * ECG_SAMPLE_MS;
    static uint16_t lastMv = 0;
    // The pots share the ADC (Parameters.ino): wait for their read (well under 1 ms) to finish.
    // If it takes longer, repeat the last sample rather than read a half-switched ADC.
    if (xSemaphoreTake(adcMutex, pdMS_TO_TICKS(2)) == pdTRUE) {
      lastMv = (uint16_t)analogReadMilliVolts(ecgInPin);
      xSemaphoreGive(adcMutex);
    }
    s.mv = lastMv;
    caseTick(s.t, s.mv);                      // sensing + pacing on this exact 4 ms clock
    xQueueSend(ecgQueue, &s, 0);              // if loop() fell far behind, drop the sample
  }
}

void ecgSetup() {
  ecgQueue = xQueueCreate(256, sizeof(EcgSample));  // ~1 s of samples
  xTaskCreatePinnedToCore(ecgSampleTask, "ecgSample", 4096, NULL, 2, NULL, 1);
}

void ecgStreamUpdate() {
  static char msg[400];
  static int  msgLen = 0;
  static int  inBatch = 0;

  EcgSample s;
  while (xQueueReceive(ecgQueue, &s, 0) == pdTRUE) {
    if (ECG_SERIAL_PLOT) Serial.println(s.mv);

    if (inBatch == 0) msgLen = snprintf(msg, sizeof(msg), "[\"ecg\",[");
    inBatch++;
    msgLen += snprintf(msg + msgLen, sizeof(msg) - msgLen,
                       "{\"t\":%lu,\"ecg\":%u}%s", (unsigned long)s.t, (unsigned)s.mv,
                       inBatch < ECG_BATCH ? "," : "]]");
    if (inBatch == ECG_BATCH) {
      if (socketOnline()) socketIO.sendEVENT(msg, msgLen);
      inBatch = 0;                             // samples made while offline are dropped
    }
  }
}
