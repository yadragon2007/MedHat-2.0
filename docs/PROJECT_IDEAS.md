# MedHat 2.0: Project Ideas Plan

> Educational simulation only. This is not a medical device.
> Status: **draft for team review** (2026-12-15). Items marked **[OPEN]** need a team decision.

## 1. The idea in one paragraph

We simulate a **pacemaker** with two ESP32 boards. The **Human ESP32** plays the patient: it moves a servo-driven heart model (atrium + ventricle) and outputs an analog ECG signal for the selected heart condition. The **MedHat ESP32** is the pacemaker: it reads that ECG, decides when the heart missed a beat, and fires a pacing pulse. Both boards have the **same 4 modes**, because a real pacemaker is programmed for a specific condition. MedHat streams everything to a **server**, and a **website** shows the live ECG, heart rate, and every pacemaker pulse.

## 2. System blocks

```
 +--------------------+   ECG (analog, DAC)    +--------------------+   socket.io   +---------+   socket.io   +---------+
 |   Human ESP32      | ---------------------> |   MedHat ESP32     | ------------> | Server  | ------------> | Website |
 |  (the patient)     |                        |  (the pacemaker)   |               | Node.js |               |         |
 | servos, ECG out,   | <--- pacing pulse ---- | reads ECG, paces,  |               | relay   |               | charts  |
 | buttons, LEDs, pot |   (same summing node)  | LEDs, vitals pots  |               |         |               |         |
 +--------------------+                        +--------------------+               +---------+               +---------+
```

| Block | Job | Where the code is today |
|---|---|---|
| Human ESP32 | Simulate the heart: servo motion + ECG for each mode | `ESP32-SYSTEM/Human/` |
| MedHat ESP32 | Sense the ECG, pace when needed, send data | `ESP32-SYSTEM/MedHat/` (currently a synthetic normal ECG only) |
| Server | Relay data from MedHat to the browsers | `Server/server.js` |
| Website | Live dashboard | `Website/` (React + Vite) and `WebsiteNext/` (Next.js) **[OPEN: keep one]** |

Wiring is documented in `HumanEspPins.md` and `MedHatEspPins.md`.

## 3. The 4 modes (same order on both boards)

| # | Mode | Atrium (P waves) | Ventricle (QRS) | What is missing | ECG look |
|---|---|---|---|---|---|
| 1 | **Normal** | Regular, rate from the pot (slower when turned down) | Follows every P | Nothing | Normal PQRST |
| 2 | **Sick sinus syndrome** | Slow, 35 to 45 BPM, with a ~3 s pause every 8 to 10 beats | Follows every P | Whole beats (sinus pauses) | Slow rhythm with flat gaps |
| 3 | **Mobitz II (2nd degree AV block)** | Regular | Drops one beat every 3 or 4 (3:2 or 4:3) | Some QRS after a normal P | P wave with no QRS after it |
| 4 | **Complete heart block** | Regular, rate from the pot | Independent escape rhythm, ~40 BPM | AV link completely | P and QRS unrelated (already built) |

> **Superseded:** the old `CLAUDE.md` lists Mode 1 as *low blood pressure* and Mode 2 as *ventricular fibrillation*. Those are replaced by the table above. `lowHeartPressure.ino` and the VF stub will be removed or archived.

## 4. Human ESP32 (the patient)

For every mode, the board must do two things in sync:
1. **Move the servos** (atrium then ventricle, 0 to 25 degrees, never more).
2. **Output the matching ECG** on GPIO25 (DAC) through the ECG task.

| Mode | Work needed |
|---|---|
| 1 Normal | Exists. Check the pot really slows the beat, and remove the blocking `delay(50)` in `selectBpm()`. |
| 2 Sick sinus | New. Slow beat + random pause every 8 to 10 beats. Servos stop during the pause, ECG flat. |
| 3 Mobitz II | New. Atrium always beats; ventricle skips every 3rd or 4th beat. ECG shows a P with no QRS. |
| 4 Complete block | Exists. Keep as reference for `millis()` scheduling. |

Shared rules: buttons 1 to 4 pick the mode, the green LED is Mode 1, the red LEDs are Modes 2 to 4. Use `millis()` scheduling, not long `delay()` calls.

## 5. MedHat ESP32 (the pacemaker)

### 5.1 Sensing
Read the ECG on GPIO33 (ADC1, ~250 Hz) and detect:
- **R wave** (QRS peak) by threshold + slope.
- **RR interval** (time between beats) and heart rate.
- **Missing beat**: no R wave inside the expected window.
- **P wave** (needed only for dual-chamber pacing, see the open question).
- **Blanking**: ignore the ECG for a short time after each own pulse, so a pulse is not counted as a heartbeat.

### 5.2 Pacing logic per mode

| Mode | Pacemaker type | Rule |
|---|---|---|
| 1 Normal | Inhibited | Senses normal beats, never paces. Proves it does not interfere. |
| 2 Sick sinus | AAI (atrial demand) | If no beat for more than ~1.2 s (below ~50 BPM), fire a pulse. |
| 3 Mobitz II | VVI or DDD | If a P wave is not followed by a QRS in time, pace the ventricle. |
| 4 Complete block | VVI or DDD | Pace the ventricle at a safe rate (e.g. 60 to 70 BPM); DDD would track the P waves. |

### 5.3 Controls and outputs
- Mode select on MedHat: a button or switch **[OPEN: which pin and how]**.
- Pace LED (GPIO26) flashes on each pulse, Sense LED (GPIO27) on each natural beat, Status LED (GPIO23) for WiFi.
- Pacing pulse on GPIO25 (DAC) into the summing node, so the pulse appears on the ECG trace.
- Optional on/off button (GPIO17) to show the heart with and without the pacemaker.

### 5.4 Vitals
Three MedHat pots: sweat (GPIO32), pressure (GPIO35), temperature (GPIO34), sent as simulated vitals.

## 6. Data and website

MedHat sends over socket.io (server relays to browsers):

| Key | Meaning |
|---|---|
| `t` | Device time in ms |
| `ecg` | Raw ECG samples |
| `hr` | Heart rate (BPM) |
| `pm` | Pacemaker output (pulse markers) |
| `comb` | Heart + pacemaker combined |
| `mode` | Current mode (1 to 4) **(new)** |
| `temp`, `sweat`, `pressure` | Vitals from the pots |

The website should show:
- Live ECG with a **marker on every paced beat**.
- Current **mode name** and heart rate.
- Vitals cards.
- Demo mode (`?demo`) so the UI can be built without hardware.

## 7. Phases

| Phase | Goal | Output |
|---|---|---|
| 1. Define | Agree on the 4 modes on paper (this file) | Final mode table, open questions answered |
| 2. Human ESP32 | Modes 2 and 3 built, Mode 1 checked | Servo + ECG for all 4 modes |
| 3. MedHat ESP32 | Sensing + pacing per mode | Pacemaker that fixes only the matching condition |
| 4. Data + website | Send `hr`, `pm`, `comb`, `mode`, vitals; show them | Live dashboard |
| 5. Test | Every Human mode x every MedHat mode (4 x 4 = 16 cases) | Test table with pass/fail |

Phases 2, 3 and 4 can run in parallel once Phase 1 is agreed (MedHat can be tested with recorded or synthetic ECG, the website with `?demo`).

### Phase 5 test matrix (expected result)

| Human \ MedHat | 1 Normal | 2 SSS | 3 Mobitz II | 4 CHB |
|---|---|---|---|---|
| 1 Normal | No pacing | No pacing | No pacing | No pacing |
| 2 SSS | No pacing | **Paces the pauses** | ? | ? |
| 3 Mobitz II | No pacing | ? | **Paces dropped beats** | ? |
| 4 CHB | No pacing | ? | ? | **Paces at safe rate** |

The `?` cells are where a pacemaker set to the wrong condition may still pace: fill them in during testing.

## 8. Open questions [OPEN]

1. **Pacing chamber:** does the pacemaker pace the atrium, the ventricle, or both? This decides AAI / VVI / DDD per mode and whether MedHat must detect P waves.
2. **Does the heart respond to the pulse (capture)?** Today the pulse only appears on the ECG line; the Human servos do not react. Option: Human reads the pacing pulse on a free input (e.g. GPIO36 or 39) and contracts the ventricle, so the model visibly "gets fixed".
3. **Mode select on MedHat:** buttons, a rotary switch, or set from the website?
4. **Which website** do we keep: `Website/` (React + Vite) or `WebsiteNext/` (Next.js)?
5. **Sensors:** stay as pots for the demo, or real temperature/sweat sensors later?
6. **Timing numbers:** confirm 35 to 45 BPM + 3 s pause (SSS), 3:2 or 4:3 (Mobitz II), 40 BPM escape (CHB), and the pacing lower rate.

## 9. Next step

After the team agrees on this file: a second plan for the **code structure**, so the 5 team members can work on the same repo without conflicts (folders, ownership per block, branch rules, shared constants for modes and pins).
