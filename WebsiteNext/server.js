// One server for everything: Next.js (the page) + socket.io (ESP32 -> browsers).
//   npm run dev      development (hot reload)
//   npm run build && npm start      production
// Listens on port 3000 (or PORT), the same port MedHat.ino already uses.
//   ESP32  --emit("ecg", [samples])-->  this server  --emit("data", [samples])-->  browsers
const { createServer } = require("node:http");
const next = require("next");
const { Server } = require("socket.io");

const dev = process.env.NODE_ENV !== "production";
const port = Number(process.env.PORT) || 3000;

const app = next({ dev, hostname: "0.0.0.0", port });
const handle = app.getRequestHandler();

app.prepare().then(() => {
  const httpServer = createServer((req, res) => handle(req, res));

  const io = new Server(httpServer, {
    cors: { origin: "*" },
    // The Arduino SocketIOclient library sends an EIO=3 style "2probe" that EIO=4 servers reject,
    // so MedHat.ino connects with EIO=3.
    allowEIO3: true,
  });

  // Selected heart case (0 normal, 1 sick sinus, 2 Mobitz II, 3 complete heart block).
  // A page picks it with "setMode"; everyone (pages + MedHat ESP32) gets "mode".
  let currentMode = null;
  // Mode 2 (Mobitz II) pacemaker settings: exact = the case's own settings (sensed AV 150 ms),
  // false = pace blocked P waves only. vip = the case's VIP algorithm (pseudo-fusion every 30 s).
  // Mode 3 (complete heart block): chbLrl = lower rate 60 (the case as first programmed) or 65 (the case's fix),
  // chbVsp = ventricular safety pacing (on in the case), chbOn = pacemaker on/off.
  let pacerConfig = { exact: false, vip: true, chbLrl: 60, chbVsp: true, chbOn: true };

  io.on("connection", (socket) => {
    console.log(`connected: ${socket.id} (${socket.handshake.address})`);
    socket.emit("mode", { mode: currentMode }); // late joiners see the current case
    socket.emit("pacerConfig", pacerConfig); // ... and the Mode 2 settings (MedHat gets them on connect too)
    socket.on("setPacerConfig", (c) => {
      if (!c || typeof c !== "object") return;
      if (typeof c.exact === "boolean") pacerConfig.exact = c.exact;
      if (typeof c.vip === "boolean") pacerConfig.vip = c.vip;
      if (c.chbLrl === 60 || c.chbLrl === 65) pacerConfig.chbLrl = c.chbLrl;
      if (typeof c.chbVsp === "boolean") pacerConfig.chbVsp = c.chbVsp;
      if (typeof c.chbOn === "boolean") pacerConfig.chbOn = c.chbOn;
      console.log(
        `pacerConfig -> exact=${pacerConfig.exact} vip=${pacerConfig.vip} chbLrl=${pacerConfig.chbLrl} chbVsp=${pacerConfig.chbVsp} chbOn=${pacerConfig.chbOn}`,
      );
      io.emit("pacerConfig", pacerConfig);
    });
    socket.on("setMode", (m) => {
      const id = Number(m && typeof m === "object" ? m.mode : m);
      if (!Number.isInteger(id) || id < 0 || id > 3) return;
      currentMode = id;
      console.log(`mode -> ${id}`);
      io.emit("mode", { mode: id });
    });
    socket.on("ecg", (samples) => socket.broadcast.emit("data", samples));
    socket.on("vitals", (v) => socket.broadcast.emit("vitals", v)); // pots: sweat, pressure, temp
    socket.on("pace", (e) => socket.broadcast.emit("pace", e)); // pacemaker events: AP/VP pulses, AS/VS, MD
    socket.on("pacer", (p) => socket.broadcast.emit("pacer", p)); // pacemaker status, once a second
    socket.on("disconnect", (reason) => console.log(`disconnected: ${socket.id} (${reason})`));
  });

  httpServer.listen(port, "0.0.0.0", () => {
    console.log(`MedHat on http://localhost:${port}  (ESP32 connects to port ${port} too)`);
  });
});
