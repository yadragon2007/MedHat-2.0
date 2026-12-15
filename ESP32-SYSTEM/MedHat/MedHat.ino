// ============================================================
//  MedHat ESP32 (pacemaker side)
//  For now: reads the REAL ECG coming from the Human ESP32 (GPIO25 DAC on the
//  Human board -> summing node -> GPIO33 here) and streams it to the Node
//  socket.io server, which forwards it to the website. Also reads the sweat,
//  pressure and temperature pots and sends them on a separate "vitals" event.
//  Pacing detection and pulses come in a later phase (see pacingUpdate()).
//
//  The server runs with allowEIO3 and this sketch connects with EIO=3: the
//  library's EIO=4 handshake ("2probe") is rejected by socket.io v4 servers.
//
//  Libraries (Arduino IDE > Library Manager):
//    - "WebSockets" by Markus Sattler (2.4.0 or newer)
//
//  socket.io events sent:
//    "ecg"    [ {"t":<ms>,"ecg":<mV at GPIO33>}, ... 10 samples ]   25 events/s
//    "vitals" {"t":<ms>,"sweat":<0-4095>,"pressure":<0-4095>,"temp":<0-4095>}  2 events/s
//
//  Educational simulation only. This is not a medical device.
// ============================================================

#include <WiFi.h>
#include <WebSocketsClient.h>
#include <SocketIOclient.h>

// ---------- Settings: edit these ----------
const char *WIFI_SSID     = "your-network-name";
const char *WIFI_PASSWORD = "REMOVED";
const char *SERVER_HOST   = "192.168.100.9";   // IP of the PC running the server
const uint16_t SERVER_PORT = 3000;

const bool ECG_SERIAL_PLOT = true;             // true: print each ECG sample (mV) for the Serial Plotter
                                               //       and hide the [status] lines so the plot stays clean

// ---------- Pins (see MedHatEspPins.md) ----------
// Inputs (all ADC1, so they work with WiFi on)
const int ecgInPin    = 33;  // ECG from the summing node (Human GPIO25 + our GPIO25)
const int sweatPot    = 34;  // Pot 1: sweat        (input only)
const int pressurePot = 35;  // Pot 2: pressure     (input only)
const int tempPot     = 32;  // Pot 3: temperature
const int btnPacer    = 17;  // optional: pacemaker on/off, INPUT_PULLUP - not used yet

// Outputs
const int paceOutPin  = 25;  // pacing pulse, DAC1 - held at PACE_IDLE_DAC for now
const int PaceLED     = 26;  // flashes on every paced beat     - not used yet
const int SenseLED    = 27;  // flashes on every sensed beat    - not used yet
const int StatusLED   = 23;  // blinks while connecting, solid when socket.io is connected
const int LEDs[3]     = { PaceLED, SenseLED, StatusLED };

const uint8_t PACE_IDLE_DAC = 0;  // steady level on the pace output while not pacing

// ---------- ECG sampling ----------
const uint32_t ECG_SAMPLE_MS = 4;     // 250 Hz
const int      ECG_BATCH     = 10;    // 10 samples per "ecg" event -> 25 events/s
const unsigned long VITALS_MS = 500;  // "vitals" every 0.5 s

struct EcgSample {
  uint32_t t;     // ms, = sample number * 4 (evenly spaced, no jitter)
  uint16_t mv;    // calibrated millivolts at GPIO33
};
QueueHandle_t ecgQueue;

SocketIOclient socketIO;
bool socketReady   = false;   // true once the socket.io namespace is joined
bool socketStarted = false;   // socketIO.begin() is called once, after WiFi first connects

// Samples GPIO33 at exactly 250 Hz on its own task, so WiFi / socket.io stalls
// in loop() can't make the sample timing uneven. loop() sends what it collects.
void ecgSampleTask(void *param) {
  uint32_t n = 0;
  TickType_t lastWake = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(ECG_SAMPLE_MS));
    EcgSample s;
    s.t  = n++ * ECG_SAMPLE_MS;
    s.mv = (uint16_t)analogReadMilliVolts(ecgInPin);
    xQueueSend(ecgQueue, &s, 0);              // if loop() fell far behind, drop the sample
  }
}

// ---------- socket.io events ----------
void socketIOEvent(socketIOmessageType_t type, uint8_t *payload, size_t length) {
  switch (type) {
    case sIOtype_CONNECT:
      // EIO=3 mode: the server joins the default namespace "/" by itself, so do NOT
      // send a namespace CONNECT here (the server would close the connection).
      socketReady = true;
      Serial.println("[IO] connected");
      break;
    case sIOtype_DISCONNECT:
      socketReady = false;
      Serial.println("[IO] disconnected");
      break;
    default:
      break;                                   // the server does not send anything we need yet
  }
}

bool socketOnline() {
  return socketReady && socketIO.isConnected();
}

// ---------- WiFi + status LED, no blocking waits ----------
void networkUpdate() {
  static unsigned long lastBlink = 0;
  static bool blinkState = false;

  if (WiFi.status() == WL_CONNECTED && !socketStarted) {
    Serial.print("[WiFi] connected, IP ");
    Serial.println(WiFi.localIP());
    socketIO.begin(SERVER_HOST, SERVER_PORT, "/socket.io/?EIO=3");
    socketIO.onEvent(socketIOEvent);
    socketIO.setReconnectInterval(2000);
    socketStarted = true;
  }
  if (socketStarted) socketIO.loop();

  // Debug line every 2 s: tells you which link in the chain is failing
  static unsigned long lastInfo = 0;
  if (!ECG_SERIAL_PLOT && millis() - lastInfo >= 2000) {
    lastInfo = millis();
    Serial.printf("[status] WiFi=%s socket.io=%s server=%s:%u\n",
                  WiFi.status() == WL_CONNECTED ? "OK" : "NOT connected",
                  socketOnline() ? "OK" : "NOT connected",
                  SERVER_HOST, SERVER_PORT);
  }

  if (socketOnline()) {
    digitalWrite(StatusLED, HIGH);
  } else if (millis() - lastBlink >= 250) {    // blink while connecting
    lastBlink = millis();
    blinkState = !blinkState;
    digitalWrite(StatusLED, blinkState);
  }
}

// ---------- ECG: drain the sample queue and send batches ----------
//   event "ecg", payload: [ {"t":<ms>,"ecg":<mV>}, ... ]  (same shape the website already reads)
void ecgStreamUpdate() {
  static char msg[400];
  static int  msgLen = 0;
  static int  inBatch = 0;

  EcgSample s;
  while (xQueueReceive(ecgQueue, &s, 0) == pdTRUE) {
    if (ECG_SERIAL_PLOT) Serial.println(s.mv);

    pacingUpdate(s);                           // later phase: sensing + pacing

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

// ---------- Vitals: the 3 pots, raw 0-4095, on their own event ----------
void vitalsUpdate() {
  static unsigned long lastSend = 0;
  if (millis() - lastSend < VITALS_MS) return;
  lastSend = millis();

  int sweat    = analogRead(sweatPot);
  int pressure = analogRead(pressurePot);
  int temp     = analogRead(tempPot);

  char msg[120];
  int len = snprintf(msg, sizeof(msg),
                     "[\"vitals\",{\"t\":%lu,\"sweat\":%d,\"pressure\":%d,\"temp\":%d}]",
                     millis(), sweat, pressure, temp);
  if (socketOnline()) socketIO.sendEVENT(msg, len);
}

// ---------- Pacing (placeholder, later phase) ----------
// Will: detect beats on the ECG samples (light SenseLED), find the abnormal part,
// fire a pulse with dacWrite(paceOutPin, ...) (light PaceLED), then go back to
// PACE_IDLE_DAC, and blank detection briefly after each pulse so our own pulse
// is not counted as a natural beat. Nothing is done here yet.
void pacingUpdate(const EcgSample &s) {
  (void)s;
}

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);

  pinMode(btnPacer, INPUT_PULLUP);
  dacWrite(paceOutPin, PACE_IDLE_DAC);          // steady level so it doesn't disturb the ECG node
  for (int i = 0; i < 3; i++) {
    pinMode(LEDs[i], OUTPUT);
    digitalWrite(LEDs[i], LOW);
  }

  ecgQueue = xQueueCreate(256, sizeof(EcgSample));  // ~1 s of samples
  xTaskCreatePinnedToCore(ecgSampleTask, "ecgSample", 4096, NULL, 2, NULL, 1);

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);                        // lower latency for streaming
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);        // connects in the background
  if (!ECG_SERIAL_PLOT) Serial.println("MedHat: ECG on GPIO33 -> socket.io");
}

void loop() {
  networkUpdate();
  ecgStreamUpdate();
  vitalsUpdate();
}
