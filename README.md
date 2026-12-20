# MedHat 2.0 v1.0.1

MedHat is an educational simulation of a heart and a pacemaker, built from two ESP32 boards and a website.

## Contents

1. [What the project is](#1-what-the-project-is)
2. [Hardware](#2-hardware)
3. [Wiring](#3-wiring)
4. [Software to install](#4-software-to-install)
5. [Clone the repository](#5-clone-the-repository)
6. [Flash the two ESP32 boards](#6-flash-the-two-esp32-boards)
7. [WiFi and server address](#7-wifi-and-server-address)
8. [Run the website and server](#8-run-the-website-and-server)
9. [Using the program](#9-using-the-program)
10. [Troubleshooting](#10-troubleshooting)

## 1. What the project is

- **Human ESP32** (`ESP32-SYSTEM/Human`) plays the heart. Two servos move an atrium and a ventricle, and it makes an ECG-like signal. You choose one of 4 heart cases with its buttons, or on the website.
- **MedHat ESP32** (`ESP32-SYSTEM/MedHat`) is the pacemaker. It reads the ECG, senses each beat, paces when a beat is missing, reads three pots (sweat, pressure, temperature) and sends everything to the website over WiFi.
- **Website** (`WebsiteNext`) is the monitor: the ECG and pacemaker graphs, the vitals, alarms, case studies, the team page and these docs.

> Educational simulation only. It is not a medical device, and nothing here is clinical advice.

## 2. Hardware

- 2 × ESP32 30-pin dev boards (one Human, one MedHat)
- 2 × servo motors (5 V supply, shared ground with the ESP32)
- 4 × LEDs (green, red, red, red) with 220 to 330 Ω resistors. The schematic uses 1 kΩ
- 4 × push buttons (SW1 to SW4)
- 3 × 10 kΩ potentiometers (MedHat), plus pots on the Human board (see the wiring note)
- 2 × 10 kΩ resistors (R4, R5) for the ECG summing node
- Jumper wires, a breadboard or a PCB, and a USB cable for each board

## 3. Wiring

The board schematic (EasyEDA, *MedHat 2.5*):

![MedHat 2.5 schematic](docs/schematic.png)

### Board-to-board wires

| From | To | What it carries |
|---|---|---|
| Human GPIO14 | MedHat GPIO16 | Atrial sense: a short pulse at every P wave |
| MedHat GPIO19 | Human GPIO21 | Pace the atrium (8 ms HIGH) |
| MedHat GPIO18 | Human GPIO22 | Pace the ventricle (8 ms HIGH) |
| Human GPIO25 and MedHat GPIO25 | 10 kΩ (R4 and R5) to one node, then to MedHat GPIO33 | ECG summing node: the ECG that MedHat reads |
| Human GND | MedHat GND | Common ground. Required |

### ECG summing node

```
Human GPIO25 (ECG DAC) ── R4 10k ──┬── R5 10k ── (node) ── MedHat GPIO33 (ECG in)
MedHat GPIO25 (pace DAC) ───────┘
GND ─── both boards share ground
```

Both DACs feed one node through 10 kΩ resistors, so MedHat reads about half of the Human ECG and its own pacing spikes appear on the same line. The website scale (750 counts = 1 mV) assumes this.

### Human ESP32 pins

| GPIO | Use |
|---|---|
| 18 | Atrium servo signal |
| 19 | Ventricle servo signal |
| 23 | Green LED (mode 0, normal) |
| 13, 26, 27 | Red LEDs 1 to 3 (modes 1 to 3) |
| 17, 16, 4, 33 | Buttons 1 to 4 (INPUT_PULLUP, pressed = LOW). Button 1 = mode 0, button 4 = mode 3 |
| 34, 35, 32 | Pots: BPM / sweat (34), pressure (35), temperature (32) |
| 25 | ECG output (DAC1). Goes through the 10k summing node to MedHat |
| 21 | In from MedHat GPIO19: atrium paced |
| 22 | In from MedHat GPIO18: ventricle paced |
| 14 | Out to MedHat GPIO16: atrial sense (one short pulse per P wave) |

### MedHat ESP32 pins

| GPIO | Use |
|---|---|
| 33 | ECG input from the summing node (ADC1) |
| 34 | Temperature pot (ADC1, input only) |
| 35 | Pressure pot (ADC1, input only) |
| 32 | Sweat pot (ADC1) |
| 16 | Atrial sense in, from Human GPIO14 |
| 25 | Pacing spike out (DAC1), into the ECG node |
| 19 | Out to Human GPIO21: pace the atrium |
| 18 | Out to Human GPIO22: pace the ventricle |
| 26, 27, 23 | Pace LED, sense LED, status LED |
| 17 | Pacer on/off button (not used by the code yet) |

### Wiring rules

- Pots: left leg GND, middle leg to the GPIO, right leg to **3V3**. Never 5 V on a GPIO.
- GPIO 34, 35, 36 and 39 are input only. Never use them as outputs.
- ADC2 pins (2, 4, 12 to 15, 25 to 27) cannot be read while WiFi is on. The code reads its pots on ADC1 for that reason.
- Servos: use a 5 V supply with a shared ground. Two servos can reset the ESP32 when they draw too much from USB.

> **Check before you wire:** the schematic and the code do not match in every place. The code is the reference for this guide. Compare these before you build:
> - **Buttons:** the schematic puts SW1 on GPIO33, SW2 on GPIO4, SW3 on GPIO17 and SW4 on GPIO16. The code uses button 1 = GPIO17, button 2 = GPIO16, button 3 = GPIO4, button 4 = GPIO33.
> - **Pots:** the schematic shows the three pots on the MedHat board only. The Human code also reads pots on GPIO34, 35 and 32.

## 4. Software to install

1. **Git**, to clone the repository.
2. **Arduino IDE** (2.x or 1.8.x). Open the Boards Manager and install *esp32* by Espressif.
3. **Arduino libraries** (Library Manager):
   - *ESP32Servo*, used by the Human board for the servos.
   - *WebSockets* by Markus Sattler. It provides `WebSocketsClient.h` and `SocketIOclient.h`, which MedHat uses. WiFi and `esp_timer.h` come with the ESP32 core.
4. **Node.js**, version 20.19 or newer (or 22.12 or newer). It runs the website and the server.

In Arduino IDE, choose board *ESP32 Dev Module* and baud rate 115200 for the Serial Monitor.

## 5. Clone the repository

```
git clone https://github.com/yadragon2007/MedHat-2.0.git
cd MedHat-2.0
```

The main folders are:

- `ESP32-SYSTEM/Human/`: the heart sketch. Open `Human.ino`.
- `ESP32-SYSTEM/MedHat/`: the pacemaker sketch. Open `MedHat.ino`.
- `WebsiteNext/`: the website and the server.

An Arduino sketch is the whole folder, so always open the `.ino` inside the folder that has the same name.

## 6. Flash the two ESP32 boards

1. Connect the Human ESP32 by USB. Open `ESP32-SYSTEM/Human/Human.ino` in Arduino IDE. Select the board and the COM port, then click *Upload*.
2. Connect the MedHat ESP32 the same way. Open `ESP32-SYSTEM/MedHat/MedHat.ino`. First set the WiFi and server values (section 7), then upload.
3. Open the Serial Monitor at 115200 on each board to check it.

> Upload to one board at a time. Unplug the other one or select its own COM port.

## 7. WiFi and server address

MedHat reads the WiFi name, the password and the server IP from `ESP32-SYSTEM/MedHat/secrets.h`. That file is not in the repository, so make it once:

1. In `ESP32-SYSTEM/MedHat/`, copy `secrets.example.h` and name the copy `secrets.h`.
2. Fill in your own values:

```cpp
#define WIFI_SSID_VALUE     "your-network-name"
#define WIFI_PASSWORD_VALUE "your-password"
#define SERVER_HOST_VALUE   "192.168.x.x"   // the IP of the PC running the website
```

The port (`SERVER_PORT = 3000`) is set in `MedHat.ino`.

- Use a phone hotspot or a router. Both the PC and the MedHat board must be on the same network.
- Find the PC's IP. On Windows run `ipconfig` and read the IPv4 address of the active adapter.
- The port is 3000. Allow Node.js through the Windows firewall for private networks if the boards cannot connect.
- `secrets.h` is listed in `.gitignore`, so your password stays on your PC. Never rename it or force-add it to Git.

## 8. Run the website and server

```
cd WebsiteNext
npm install
npm run dev              # development: http://localhost:3000
```

For a production build:

```
npm run build
npm start                # http://localhost:3000
```

One server does both jobs. It serves the page on port 3000, and it takes the ECG and vitals from the boards over socket.io on the same port.

- Open `http://localhost:3000` on the PC, or `http://<PC-IP>:3000` on a phone on the same network.
- Add `?demo` to the address (for example `http://localhost:3000/?demo`) to run the page with a fake ECG and pacemaker, with no boards.
- The status dot in the header shows the connection: green when the boards are sending data.

## 9. Using the program

### Heart modes

| Mode | Human button | LED | What happens |
|---|---|---|---|
| 0 Normal | 1 | Green | Normal sinus rhythm. MedHat only listens. |
| 1 Sick sinus | 2 | Red 1 | Sinus arrest. MedHat paces the atrium (AAI, to DDD if needed). |
| 2 Mobitz II | 3 | Red 2 | Fixed 4:3 block: every 4th P wave has no QRS. MedHat (DDD) paces the ventricle only after that blocked P. Rate 70 BPM at rest, up to 100 with the vitals pots (MedHat paces the atrium faster). |
| 3 Complete heart block | 4 | Red 3 | Atria and ventricle beat separately. MedHat paces both (DDDR). |

Pick a mode with the four buttons at the top of the website, or press a button on the Human board. Both change the mode for every open page and for MedHat.

### Pots

- **Sweat** (0 to 100 %), **pressure** (70 to 180 mmHg) and **temperature** (35 to 40.5 °C) are shown as meters under the graphs.
- In modes 1 and 3 the pacing rate rises with sweat, fever and low blood pressure (rate response).

### The website, top to bottom

1. **The four mode buttons.** Pick the heart case.
2. **Case study dropdown.** Opens the patient, findings, treatment and settings for the selected mode.
3. **ECG graph.** Drawn on ECG paper (25 mm/s, 10 mm/mV). The big number is the heart rate in bpm.
4. **Pacemaker pulses graph.** Tall lines are the pulses MedHat fires (blue atrial, orange ventricular). Grey ticks are what MedHat sensed.
5. **Vitals.** Temperature, blood pressure and sweat.
6. **Alarms.** Fever above 38.5 °C, systolic pressure below 90 mmHg, or heart rate below 40 or above 130 bpm. The alarm box turns red.
7. **Pacer card.** The settings for the selected mode. In mode 2 and mode 3 you can switch the pacing options on or off here.

### Buttons in the header

- **Dark mode / Light mode** switches the colours. The choice is saved in the browser.
- **Pause / Resume** freezes the graphs so you can read them. **Clear** empties them.
- **Case studies** opens `/cases`: every case, its use cases and what to try on the model.
- **Team** opens `/team`: the people who worked on the project.
- **Docs** opens `/docs`: this guide, on the website.

### A first run

1. Power the Human board and the MedHat board. The MedHat status LED blinks until the socket connects, then stays on.
2. Open the website. The status dot turns green.
3. Press mode 0 (Normal). The ECG shows a steady rhythm and the pulses graph stays empty.
4. Press mode 1 (Sick sinus). Watch for the pauses, and for the blue atrial pulses that fill them.
5. Turn the sweat pot up. The pacing rate rises on the rate response card.

## 10. Troubleshooting

| Problem | What to check |
|---|---|
| The website says "Waiting for data" | Is the server running? Are the PC and MedHat on the same WiFi? Does `SERVER_HOST_VALUE` in `secrets.h` match the PC's IP? |
| MedHat does not connect | The Serial Monitor shows the WiFi and socket status. Set `ECG_SERIAL_PLOT` to `false` in `MedHat.ino` to see those lines, since the default hides them. Check the SSID, the password, and the firewall for port 3000. |
| The ECG is flat or wrong | Check that the Human and MedHat GND are joined, and the two 10 kΩ resistors and the node wiring. |
| The boards reset when the servos move | Power the servos from a separate 5 V supply with a shared ground. |
| A button does nothing or does the wrong mode | Compare the button wiring with the pin list in section 3, and the schematic note. |
| Analog reads are wrong while WiFi is on | Pots must be on ADC1 pins (32 to 39), not ADC2. |
| Port 3000 is in use | Stop the other program, or start the server with another port, for example `PORT=3001 npm run dev`. Then change `SERVER_PORT` in MedHat.ino to match. |
| Nothing shows the cases | Open the page with `?demo` to check the website without the boards. |

## License and copyright

- **Code** (`ESP32-SYSTEM`, `WebsiteNext`, and the rest of the code): [PolyForm Noncommercial 1.0.0](LICENSE). You may use, copy and change it for noncommercial purposes. Commercial use is not allowed.
- **Documentation, case-study text, team text and images** (this README, `/docs`, `/cases`, `docs/schematic.png`): [CC BY-NC-ND 4.0](LICENSE-DOCS.md).
- **Published case reports** cited in the case studies remain under their original authors' and publishers' rights.

**Using MedHat in research?** Please cite the MedHat team (Yousef Amr, Malak Aly, Merna Osama, Mohamed Medhat, Seif-Elden Tarek). The citation details are in [CITATION.cff](CITATION.cff), and GitHub's "Cite this repository" button gives them ready to copy.

**Cite:** Amr, Y., Aly, M., Osama, M., Medhat, M., & Tarek, S. (2026). *MedHat 2.0* [Computer software]. Zenodo. DOI: [10.5281/zenodo.25416865](https://doi.org/10.5281/zenodo.25416865)

Copyright (c) 2026 the MedHat team: Yousef Amr, Malak Aly, Merna Osama, Mohamed Medhat, Seif-Elden Tarek.

Educational simulation only. Not a medical device, and nothing here is clinical advice.
