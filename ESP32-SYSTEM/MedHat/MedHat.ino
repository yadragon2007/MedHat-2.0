// MedHat ESP32: reads the ECG, sends it and the vitals to the website over socket.io,
// and runs the pacemaker for the case picked on the website.
//
// Files:
//   MedHat.ino                    settings, shared state, setup() and loop()
//   Pins.h                        every pin (see MedHatEspPins.md)
//   Network.ino                   WiFi, socket.io connection, status LED
//   CaseMode.ino                  receives the case picked on the website, runs that mode
//   EcgSampling.ino               samples GPIO33 at 250 Hz, sends "ecg" batches
//   Parameters.ino                the 3 pots in real units, sends "vitals"
//   Mode0_Normal.ino              case 0: no pacing
//   Mode1_SickSinus.ino           case 1: AAI <-> DDD pacemaker with sensor-driven rate (rate response)
//   Mode2_MobitzII.ino            case 2: no pacing
//   Mode3_CompleteHeartBlock.ino  case 3: no pacing
// Case numbers are the website's (0..3). The Human sketch numbers the same cases 1..4.

#include <WiFi.h>
#include <WebSocketsClient.h>
#include <SocketIOclient.h>
#include "Pins.h"

// ---------- Settings ----------
const char *WIFI_SSID     = "your-network-name";
const char *WIFI_PASSWORD = "REMOVED";
const char *SERVER_HOST   = "192.168.100.9";   // IP of the PC running the server
const uint16_t SERVER_PORT = 3000;

const bool ECG_SERIAL_PLOT = true;   // print each ECG sample (mV) for the Serial Plotter and hide the [status] lines
const bool PACER_LOG = true;         // always print [case] and [pacer] lines

// ---------- Shared state ----------
SocketIOclient socketIO;
volatile int caseMode = -1;          // case picked on the website, -1 = none yet (read by ecgSampleTask)

// Latest smoothed pot values (Parameters.ino writes them 5 times a second, NAN = no reading yet).
// The pacemaker rate response (Mode1_SickSinus.ino) reads them. Declared here because Arduino
// joins the .ino files alphabetically and Mode1 comes before Parameters.
volatile float vitalSweat    = NAN;  // %
volatile float vitalPressure = NAN;  // mmHg systolic
volatile float vitalTemp     = NAN;  // degC

// Pulse lines to the Human ESP32 (it reads GPIO21 / GPIO22 with INPUT_PULLUP)
void setHumanSignal1(bool on) {      // atrium paced
  digitalWrite(toHumanPin1, on ? HIGH : LOW);
}

void setHumanSignal2(bool on) {      // ventricle paced
  digitalWrite(toHumanPin2, on ? HIGH : LOW);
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
  pinMode(toHumanPin1, OUTPUT);
  pinMode(toHumanPin2, OUTPUT);
  setHumanSignal1(false);
  setHumanSignal2(false);

  pacemakerSetup();
  ecgSetup();

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);                        // lower latency for streaming
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);        // connects in the background
  if (!ECG_SERIAL_PLOT) Serial.println("MedHat: ECG on GPIO33 -> socket.io");
}

void loop() {
  networkUpdate();
  ecgStreamUpdate();
  vitalsUpdate();
  pacemakerReportUpdate();
}
