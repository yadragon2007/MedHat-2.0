#pragma once
// MedHat pins, from the MedHat 2.5 schematic (see MedHatEspPins.md)

// Inputs, all on ADC1 so they work with WiFi on
const int ecgInPin    = 33;  // ECG from the summing node (Human GPIO25 + our GPIO25)
const int tempPot     = 34;  // R1 10k pot: temperature (input only pin)
const int pressurePot = 35;  // R2 10k pot: pressure (input only pin)
const int sweatPot    = 32;  // R3 10k pot: sweat
const int atrialLeadInPin = 16; // <- Human GPIO14: short HIGH pulse at every P wave ("atrial lead"), Mode 2 and Mode 3
const int btnPacer    = 17;  // pacemaker on/off button, INPUT_PULLUP, not used yet. NOT on the 2.5 schematic (pin left unconnected)

// Outputs
// The 3 LEDs below are NOT on the MedHat 2.5 schematic: the pins are driven but left unconnected (harmless).
const int paceOutPin  = 25;  // pacing spike into the ECG line through R5 10k (DAC1): one 4 ms sample per pace, small (A) / a bit bigger (V)
const int PaceLED     = 26;  // flashes on every paced beat
const int SenseLED    = 27;  // flashes on every sensed beat
const int StatusLED   = 23;  // blinks while connecting, solid when socket.io is connected
const int LEDs[3]     = { PaceLED, SenseLED, StatusLED };

// Lines to the Human ESP32
const int toHumanPin1 = 19;  // -> Human GPIO21: "atrium paced", 8 ms HIGH
const int toHumanPin2 = 18;  // -> Human GPIO22: "ventricle paced", 8 ms HIGH

const uint8_t PACE_IDLE_DAC = 0;  // level on paceOutPin while not pacing
