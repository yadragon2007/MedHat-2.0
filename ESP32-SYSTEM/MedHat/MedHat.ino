// ============================================================
//  MedHat ESP32 (pacemaker side)
//  For now: generates a synthetic NORMAL ECG and streams it to the
//  Node socket.io server (Server/server.js), which forwards it to the website.
//
//  The server (Server/server.js) runs with allowEIO3 and this sketch connects with
//  EIO=3: the library's EIO=4 handshake ("2probe") is rejected by socket.io v4 servers.
//
//  Libraries (Arduino IDE > Library Manager):
//    - "WebSockets" by Markus Sattler (2.4.0 or newer, for Socket.IO v4 / EIO=4)
//
//  Educational simulation only. This is not a medical device.
// ============================================================

#include <WiFi.h>
#include <WebSocketsClient.h>
#include <SocketIOclient.h>

// ---------- Settings: edit these ----------
const char *WIFI_SSID     = "your-network-name";
const char *WIFI_PASSWORD = "REMOVED";
const char *SERVER_HOST   = "192.168.100.9";   // IP of the PC running Server/server.js
const uint16_t SERVER_PORT = 3000;

// ---------- Pins (see MedHatESP32Connections.md) ----------
// Inputs
const int ecgInPin   = 34;  // ECG from Human ESP32 (ADC1, input only)   - not used yet
const int sweatPin   = 35;  // GSR sweat sensor     (ADC1, input only)   - not used yet
const int ratePot    = 32;  // pacing lower-rate pot (ADC1)              - optional BPM for the synthetic ECG
const int tempPin    = 4;   // DS18B20 one-wire data (digital)           - not used yet
const int btnPacer   = 17;  // pacemaker on/off, INPUT_PULLUP            - not used yet

// Outputs
const int paceOutPin = 25;  // pacing pulse                              - not used yet
const int PaceLED    = 26;  // flashes on every paced beat
const int SenseLED   = 27;  // flashes on every generated (sensed) beat
const int StatusLED  = 23;  // blinks while connecting, solid when socket.io is connected
const int LEDs[3]    = { PaceLED, SenseLED, StatusLED };

SocketIOclient socketIO;
bool socketReady   = false;   // true once the socket.io namespace is joined
bool socketStarted = false;   // socketIO.begin() is called once, after WiFi first connects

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
  if (millis() - lastInfo >= 2000) {
    lastInfo = millis();
    Serial.printf("[status] WiFi=%s socket.io=%s server=%s:%u\n",
                  WiFi.status() == WL_CONNECTED ? "OK" : "NOT connected",
                  (socketReady && socketIO.isConnected()) ? "OK" : "NOT connected",
                  SERVER_HOST, SERVER_PORT);
  }

  if (socketReady && socketIO.isConnected()) {
    digitalWrite(StatusLED, HIGH);
  } else if (millis() - lastBlink >= 250) {    // blink while connecting
    lastBlink = millis();
    blinkState = !blinkState;
    digitalWrite(StatusLED, blinkState);
  }
}

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);

  pinMode(btnPacer, INPUT_PULLUP);
  pinMode(paceOutPin, OUTPUT);
  digitalWrite(paceOutPin, LOW);
  for (int i = 0; i < 3; i++) {
    pinMode(LEDs[i], OUTPUT);
    digitalWrite(LEDs[i], LOW);
  }

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);                        // lower latency for streaming
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);        // connects in the background
  Serial.println("MedHat: normal ECG -> socket.io");
}

void loop() {
  networkUpdate();
  normalEcgUpdate();                           // NormalEcg.ino
}
