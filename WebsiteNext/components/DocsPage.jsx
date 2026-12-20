// /docs: how to install and use the MedHat system, from cloning the repo to using the program.
// Server component (no state). Every command, pin and setting is taken from the code in ESP32-SYSTEM and WebsiteNext.
import Link from "next/link";
import SiteFooter from "./SiteFooter";

const SECTIONS = [
  ["overview", "1. What the project is"],
  ["hardware", "2. Hardware"],
  ["wiring", "3. Wiring"],
  ["install", "4. Software to install"],
  ["clone", "5. Clone the repository"],
  ["flash", "6. Flash the two ESP32 boards"],
  ["wifi", "7. WiFi and server address"],
  ["website", "8. Run the website and server"],
  ["usage", "9. Using the program"],
  ["trouble", "10. Troubleshooting"],
];

// Pins, from ESP32-SYSTEM/Human/Human.ino and ESP32-SYSTEM/MedHat/Pins.h
const HUMAN_PINS = [
  ["18", "Atrium servo signal"],
  ["19", "Ventricle servo signal"],
  ["23", "Green LED (mode 0, normal)"],
  ["13, 26, 27", "Red LEDs 1 to 3 (modes 1 to 3)"],
  ["17, 16, 4, 33", "Buttons 1 to 4 (INPUT_PULLUP, pressed = LOW). Button 1 = mode 0, button 4 = mode 3"],
  ["34, 35, 32", "Pots: BPM / sweat (34), pressure (35), temperature (32)"],
  ["25", "ECG output (DAC1). Goes through the 10k summing node to MedHat"],
  ["21", "In from MedHat GPIO19: atrium paced"],
  ["22", "In from MedHat GPIO18: ventricle paced"],
  ["14", "Out to MedHat GPIO16: atrial sense (one short pulse per P wave)"],
];
const MEDHAT_PINS = [
  ["33", "ECG input from the summing node (ADC1)"],
  ["34", "Temperature pot (ADC1, input only)"],
  ["35", "Pressure pot (ADC1, input only)"],
  ["32", "Sweat pot (ADC1)"],
  ["16", "Atrial sense in, from Human GPIO14"],
  ["25", "Pacing spike out (DAC1), into the ECG node"],
  ["19", "Out to Human GPIO21: pace the atrium"],
  ["18", "Out to Human GPIO22: pace the ventricle"],
  ["26, 27, 23", "Pace LED, sense LED, status LED"],
  ["17", "Pacer on/off button (not used by the code yet)"],
];

const CODE = (text) => <pre className="docs-code"><code>{text}</code></pre>;

export default function DocsPage() {
  return (
    <>
      <header className="docs-head">
        <h1>MedHat docs</h1>
        <div className="tools">
          <Link className="btn" href="/">Back to monitor</Link>
          <Link className="btn" href="/cases">Case studies</Link>
        </div>
      </header>

      <div className="docs-layout">
        <nav className="docs-toc" aria-label="Contents">
          <p className="docs-toc-title">Contents</p>
          <ol>
            {SECTIONS.map(([id, title]) => (
              <li key={id}><a href={"#" + id}>{title}</a></li>
            ))}
          </ol>
        </nav>

        <main className="docs-main">
          <section id="overview" className="card docs-section">
            <h2>1. What the project is</h2>
            <p>
              MedHat is an educational simulation of a heart and a pacemaker, built from two ESP32 boards and a website.
            </p>
            <ul>
              <li><strong>Human ESP32</strong> (<code>ESP32-SYSTEM/Human</code>) plays the heart. Two servos move an atrium and a ventricle, and it makes an ECG-like signal. You choose one of 4 heart cases with its buttons, or on the website.</li>
              <li><strong>MedHat ESP32</strong> (<code>ESP32-SYSTEM/MedHat</code>) is the pacemaker. It reads the ECG, senses each beat, paces when a beat is missing, reads three pots (sweat, pressure, temperature) and sends everything to the website over WiFi.</li>
              <li><strong>Website</strong> (<code>WebsiteNext</code>) is the monitor: the ECG and pacemaker graphs, the vitals, alarms, case studies, and this page.</li>
            </ul>
            <p className="docs-note">
              Educational simulation only. It is not a medical device, and nothing here is clinical advice.
            </p>
          </section>

          <section id="hardware" className="card docs-section">
            <h2>2. Hardware</h2>
            <ul>
              <li>2 × ESP32 30-pin dev boards (one Human, one MedHat)</li>
              <li>2 × servo motors (5 V supply, shared ground with the ESP32)</li>
              <li>4 × LEDs (green, red, red, red) with 220 to 330 Ω resistors. The schematic uses 1 kΩ</li>
              <li>4 × push buttons (SW1 to SW4)</li>
              <li>3 × 10 kΩ potentiometers (MedHat), plus pots on the Human board (see the wiring note)</li>
              <li>2 × 10 kΩ resistors (R4, R5) for the ECG summing node</li>
              <li>Jumper wires, a breadboard or a PCB, and a USB cable for each board</li>
            </ul>
          </section>

          <section id="wiring" className="card docs-section">
            <h2>3. Wiring</h2>
            <p>
              The board schematic (EasyEDA, <em>MedHat 2.5</em>) is below. Tap it to open it full size. Zoom and scroll on small screens.
            </p>
            <figure className="docs-figure">
              <a href="/docs/schematic.png" target="_blank" rel="noopener noreferrer">
                {/* Plain img: a static file in public/docs */}
                <img src="/docs/schematic.png" alt="MedHat 2.5 schematic: Human ESP32 and MedHat ESP32, LEDs, buttons, servos, pots and the 10k ECG summing node" />
              </a>
              <figcaption>MedHat 2.5 schematic (EasyEDA, Board1, page P1). Tap to open full size.</figcaption>
            </figure>

            <h3>Board-to-board wires</h3>
            <div className="docs-table-wrap">
              <table className="docs-table">
              <thead><tr><th>From</th><th>To</th><th>What it carries</th></tr></thead>
              <tbody>
                <tr><td>Human GPIO14</td><td>MedHat GPIO16</td><td>Atrial sense: a short pulse at every P wave</td></tr>
                <tr><td>MedHat GPIO19</td><td>Human GPIO21</td><td>Pace the atrium (8 ms HIGH)</td></tr>
                <tr><td>MedHat GPIO18</td><td>Human GPIO22</td><td>Pace the ventricle (8 ms HIGH)</td></tr>
                <tr><td>Human GPIO25 and MedHat GPIO25</td><td>10 kΩ (R4 and R5) to one node, then to MedHat GPIO33</td><td>ECG summing node: the ECG that MedHat reads</td></tr>
                <tr><td>Human GND</td><td>MedHat GND</td><td>Common ground. Required</td></tr>
              </tbody>
            </table>
            </div>

            <h3>ECG summing node</h3>
            {CODE(`Human GPIO25 (ECG DAC) ── R4 10k ──┬── R5 10k ── (node) ── MedHat GPIO33 (ECG in)
MedHat GPIO25 (pace DAC) ───────┘
GND ─── both boards share ground`)}
            <p>
              Both DACs feed one node through 10 kΩ resistors, so MedHat reads about half of the Human ECG and its own pacing spikes appear on the same line. The website scale (750 counts = 1 mV) assumes this.
            </p>

            <h3>Human ESP32 pins</h3>
            <div className="docs-table-wrap">
              <table className="docs-table">
              <thead><tr><th>GPIO</th><th>Use</th></tr></thead>
              <tbody>{HUMAN_PINS.map(([p, u]) => <tr key={p}><td>{p}</td><td>{u}</td></tr>)}</tbody>
            </table>
            </div>

            <h3>MedHat ESP32 pins</h3>
            <div className="docs-table-wrap">
              <table className="docs-table">
              <thead><tr><th>GPIO</th><th>Use</th></tr></thead>
              <tbody>{MEDHAT_PINS.map(([p, u]) => <tr key={p}><td>{p}</td><td>{u}</td></tr>)}</tbody>
            </table>
            </div>

            <h3>Wiring rules</h3>
            <ul>
              <li>Pots: left leg GND, middle leg to the GPIO, right leg to <strong>3V3</strong>. Never 5 V on a GPIO.</li>
              <li>GPIO 34, 35, 36 and 39 are input only. Never use them as outputs.</li>
              <li>ADC2 pins (2, 4, 12 to 15, 25 to 27) cannot be read while WiFi is on. The code reads its pots on ADC1 for that reason.</li>
              <li>Servos: use a 5 V supply with a shared ground. Two servos can reset the ESP32 when they draw too much from USB.</li>
            </ul>

            <div className="docs-warn">
              <strong>Check before you wire:</strong> the schematic and the code do not match in every place. The code is the reference for this guide. Compare these before you build:
              <ul>
                <li>Buttons: the schematic puts SW1 on GPIO33, SW2 on GPIO4, SW3 on GPIO17 and SW4 on GPIO16. The code uses button 1 = GPIO17, button 2 = GPIO16, button 3 = GPIO4, button 4 = GPIO33.</li>
                <li>Pots: the schematic shows the three pots on the MedHat board only. The Human code also reads pots on GPIO34, 35 and 32.</li>
              </ul>
            </div>
          </section>

          <section id="install" className="card docs-section">
            <h2>4. Software to install</h2>
            <ol>
              <li><strong>Git</strong>, to clone the repository.</li>
              <li><strong>Arduino IDE</strong> (2.x or 1.8.x). Open the Boards Manager and install <em>esp32</em> by Espressif.</li>
              <li><strong>Arduino libraries</strong> (Library Manager):
                <ul>
                  <li><em>ESP32Servo</em>, used by the Human board for the servos.</li>
                  <li><em>WebSockets</em> by Markus Sattler. It provides <code>WebSocketsClient.h</code> and <code>SocketIOclient.h</code>, which MedHat uses. WiFi and <code>esp_timer.h</code> come with the ESP32 core.</li>
                </ul>
              </li>
              <li><strong>Node.js</strong>, version 20.19 or newer (or 22.12 or newer). It runs the website and the server.</li>
            </ol>
            <p>In Arduino IDE, choose board <em>ESP32 Dev Module</em> and baud rate 115200 for the Serial Monitor.</p>
          </section>

          <section id="clone" className="card docs-section">
            <h2>5. Clone the repository</h2>
            {CODE(`git clone https://github.com/yadragon2007/MedHat-2.0.git
cd MedHat-2.0`)}
            <p>The main folders are:</p>
            <ul>
              <li><code>ESP32-SYSTEM/Human/</code>: the heart sketch. Open <code>Human.ino</code>.</li>
              <li><code>ESP32-SYSTEM/MedHat/</code>: the pacemaker sketch. Open <code>MedHat.ino</code>.</li>
              <li><code>WebsiteNext/</code>: the website and the server.</li>
            </ul>
            <p>
              An Arduino sketch is the whole folder, so always open the <code>.ino</code> inside the folder that has the same name.
            </p>
          </section>

          <section id="flash" className="card docs-section">
            <h2>6. Flash the two ESP32 boards</h2>
            <ol>
              <li>Connect the Human ESP32 by USB. Open <code>ESP32-SYSTEM/Human/Human.ino</code> in Arduino IDE. Select the board and the COM port, then click <em>Upload</em>.</li>
              <li>Connect the MedHat ESP32 the same way. Open <code>ESP32-SYSTEM/MedHat/MedHat.ino</code>. First set the WiFi and server values (section 7), then upload.</li>
              <li>Open the Serial Monitor at 115200 on each board to check it.</li>
            </ol>
            <p className="docs-note">
              Upload to one board at a time. Unplug the other one or select its own COM port.
            </p>
          </section>

          <section id="wifi" className="card docs-section">
            <h2>7. WiFi and server address</h2>
            <p>
              MedHat reads the WiFi name, the password and the server IP from <code>ESP32-SYSTEM/MedHat/secrets.h</code>. That file is not in the repository: copy <code>secrets.example.h</code> in the same folder, name the copy <code>secrets.h</code>, and fill in your values. The port (<code>SERVER_PORT = 3000</code>) is set in <code>MedHat.ino</code>.
            </p>
            {CODE(`#define WIFI_SSID_VALUE     "your-network-name"
#define WIFI_PASSWORD_VALUE "your-password"
#define SERVER_HOST_VALUE   "192.168.x.x"   // the IP of the PC running the website`)}
            <ul>
              <li>Use a phone hotspot or a router. Both the PC and the MedHat board must be on the same network.</li>
              <li>Find the PC&apos;s IP. On Windows run <code>ipconfig</code> and read the IPv4 address of the active adapter.</li>
              <li>The port is 3000. Allow Node.js through the Windows firewall for private networks if the boards cannot connect.</li>
              <li><code>secrets.h</code> is listed in <code>.gitignore</code>, so your password stays on your PC. Never rename it or force-add it to Git.</li>
            </ul>
          </section>

          <section id="website" className="card docs-section">
            <h2>8. Run the website and server</h2>
            {CODE(`cd WebsiteNext
npm install
npm run dev              # development: http://localhost:3000`)}
            <p>For a production build:</p>
            {CODE(`npm run build
npm start                # http://localhost:3000`)}
            <p>
              One server does both jobs. It serves the page on port 3000, and it takes the ECG and vitals from the boards over socket.io on the same port.
            </p>
            <ul>
              <li>Open <code>http://localhost:3000</code> on the PC, or <code>http://&lt;PC-IP&gt;:3000</code> on a phone on the same network.</li>
              <li>Add <code>?demo</code> to the address (for example <code>http://localhost:3000/?demo</code>) to run the page with a fake ECG and pacemaker, with no boards.</li>
              <li>The status dot in the header shows the connection: green when the boards are sending data.</li>
            </ul>
          </section>

          <section id="usage" className="card docs-section">
            <h2>9. Using the program</h2>

            <h3>Heart modes</h3>
            <div className="docs-table-wrap">
              <table className="docs-table">
              <thead><tr><th>Mode</th><th>Human button</th><th>LED</th><th>What happens</th></tr></thead>
              <tbody>
                <tr><td>0 Normal</td><td>1</td><td>Green</td><td>Normal sinus rhythm. MedHat only listens.</td></tr>
                <tr><td>1 Sick sinus</td><td>2</td><td>Red 1</td><td>Sinus arrest. MedHat paces the atrium (AAI, to DDD if needed).</td></tr>
                <tr><td>2 Mobitz II</td><td>3</td><td>Red 2</td><td>Fixed 4:3 block: every 4th P wave has no QRS. MedHat (DDD) paces the ventricle only after that blocked P. Rate 70 BPM at rest, up to 100 with the vitals pots (MedHat paces the atrium faster).</td></tr>
                <tr><td>3 Complete heart block</td><td>4</td><td>Red 3</td><td>Atria and ventricle beat separately. MedHat paces the ventricle after every P wave (DDDR).</td></tr>
              </tbody>
            </table>
            </div>
            <p>Pick a mode with the four buttons at the top of the website, or press a button on the Human board. Both change the mode for every open page and for MedHat.</p>

            <h3>Pots</h3>
            <ul>
              <li><strong>Sweat</strong> (0 to 100 %), <strong>pressure</strong> (70 to 180 mmHg) and <strong>temperature</strong> (35 to 40.5 °C) are shown as meters under the graphs.</li>
              <li>In modes 1 and 3 the pacing rate rises with sweat, fever and low blood pressure (rate response).</li>
            </ul>

            <h3>The website, top to bottom</h3>
            <ol>
              <li><strong>The four mode buttons.</strong> Pick the heart case.</li>
              <li><strong>Case study dropdown.</strong> Opens the patient, findings, treatment and settings for the selected mode.</li>
              <li><strong>ECG graph.</strong> Drawn on ECG paper (25 mm/s, 10 mm/mV). The big number is the heart rate in bpm.</li>
              <li><strong>Pacemaker pulses graph.</strong> Tall lines are the pulses MedHat fires (blue atrial, orange ventricular). Grey ticks are what MedHat sensed.</li>
              <li><strong>Vitals.</strong> Temperature, blood pressure and sweat.</li>
              <li><strong>Alarms.</strong> Fever above 38.5 °C, systolic pressure below 90 mmHg, or heart rate below 40 or above 130 bpm. The alarm box turns red.</li>
              <li><strong>Pacer card.</strong> The settings for the selected mode. In mode 2 and mode 3 you can switch the pacing options on or off here.</li>
            </ol>

            <h3>Buttons in the header</h3>
            <ul>
              <li><strong>Dark mode / Light mode</strong> switches the colours. The choice is saved in the browser.</li>
              <li><strong>Pause / Resume</strong> freezes the graphs so you can read them. <strong>Clear</strong> empties them.</li>
              <li><strong>Case studies</strong> opens <Link href="/cases">/cases</Link>: every case, its use cases and what to try on the model.</li>
              <li><strong>Team</strong> opens <Link href="/team">/team</Link>: the people who worked on the project.</li>
            </ul>

            <h3>A first run</h3>
            <ol>
              <li>Power the Human board and the MedHat board. The MedHat status LED blinks until the socket connects, then stays on.</li>
              <li>Open the website. The status dot turns green.</li>
              <li>Press mode 0 (Normal). The ECG shows a steady rhythm and the pulses graph stays empty.</li>
              <li>Press mode 1 (Sick sinus). Watch for the pauses, and for the blue atrial pulses that fill them.</li>
              <li>Turn the sweat pot up. The pacing rate rises on the rate response card.</li>
            </ol>
          </section>

          <section id="trouble" className="card docs-section">
            <h2>10. Troubleshooting</h2>
            <div className="docs-table-wrap">
              <table className="docs-table">
              <thead><tr><th>Problem</th><th>What to check</th></tr></thead>
              <tbody>
                <tr><td>The website says &quot;Waiting for data&quot;</td><td>Is the server running? Are the PC and MedHat on the same WiFi? Does <code>SERVER_HOST_VALUE</code> in <code>secrets.h</code> match the PC&apos;s IP?</td></tr>
                <tr><td>MedHat does not connect</td><td>The Serial Monitor shows the WiFi and socket status. Set <code>ECG_SERIAL_PLOT</code> to <code>false</code> in <code>MedHat.ino</code> to see those lines, since the default hides them. Check the SSID, the password, and the firewall for port 3000.</td></tr>
                <tr><td>The ECG is flat or wrong</td><td>Check that the Human and MedHat GND are joined, and the two 10 kΩ resistors and the node wiring.</td></tr>
                <tr><td>The boards reset when the servos move</td><td>Power the servos from a separate 5 V supply with a shared ground.</td></tr>
                <tr><td>A button does nothing or does the wrong mode</td><td>Compare the button wiring with the pin list in section 3, and the schematic note.</td></tr>
                <tr><td>Analog reads are wrong while WiFi is on</td><td>Pots must be on ADC1 pins (32 to 39), not ADC2.</td></tr>
                <tr><td>Port 3000 is in use</td><td>Stop the other program, or start the server with another port, for example <code>PORT=3001 npm run dev</code>. Then change <code>SERVER_PORT</code> in MedHat.ino to match.</td></tr>
                <tr><td>Nothing shows the cases</td><td>Open the page with <code>?demo</code> to check the website without the boards.</td></tr>
              </tbody>
            </table>
            </div>
          </section>
        </main>
      </div>

      <SiteFooter />
    </>
  );
}
