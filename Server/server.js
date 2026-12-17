// socket.io relay between the MedHat ESP32 and the website.
//   ESP32  --emit("ecg", [samples])-->  server  --emit("data", [samples])-->  browsers
// Run: npm install && npm start   (listens on port 3000, or PORT)
import { createServer } from "node:http";
import { Server } from "socket.io";

const PORT = Number(process.env.PORT) || 3000;

const httpServer = createServer((req, res) => {
  res.writeHead(200, { "Content-Type": "text/plain" });
  res.end("MedHat socket.io server is running\n");
});

const io = new Server(httpServer, {
  cors: { origin: "*" }, // the website runs on a different port (Vite dev server)
  allowEIO3: true, // the Arduino SocketIOclient library sends an EIO=3 style "2probe" that EIO=4 servers reject
});

// Selected heart case (0 normal, 1 sick sinus, 2 Mobitz II, 3 complete heart block).
// A page picks it with "setMode"; everyone (pages + MedHat ESP32) gets "mode".
let currentMode = null;

io.on("connection", (socket) => {
  const who = socket.handshake.address;
  console.log(`connected: ${socket.id} (${who})`);
  socket.emit("mode", { mode: currentMode }); // late joiners see the current case

  socket.on("setMode", (m) => {
    const id = Number(m && typeof m === "object" ? m.mode : m);
    if (!Number.isInteger(id) || id < 0 || id > 3) return;
    currentMode = id;
    console.log(`mode -> ${id}`);
    io.emit("mode", { mode: id });
  });

  // Samples from the ESP32. Forward them to every other client (the browsers).
  socket.on("ecg", (samples) => {
    socket.broadcast.emit("data", samples);
  });

  // Pot readings from the ESP32 (sweat, pressure, temperature). Forwarded as "vitals".
  socket.on("vitals", (v) => {
    socket.broadcast.emit("vitals", v);
  });

  // Pacemaker (Pacemaker.ino): "pace" per event (AP/VP pulses, AS/VS sensed, MD mode change)
  // and "pacer" status once a second. Forwarded unchanged.
  socket.on("pace", (e) => {
    socket.broadcast.emit("pace", e);
  });
  socket.on("pacer", (p) => {
    socket.broadcast.emit("pacer", p);
  });

  socket.on("disconnect", (reason) => {
    console.log(`disconnected: ${socket.id} (${reason})`);
  });
});

httpServer.listen(PORT, "0.0.0.0", () => {
  console.log(`MedHat socket.io server on port ${PORT}`);
});
