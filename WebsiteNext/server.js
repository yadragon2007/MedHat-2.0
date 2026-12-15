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

  io.on("connection", (socket) => {
    console.log(`connected: ${socket.id} (${socket.handshake.address})`);
    socket.on("ecg", (samples) => socket.broadcast.emit("data", samples));
    socket.on("vitals", (v) => socket.broadcast.emit("vitals", v)); // pots: sweat, pressure, temp
    socket.on("disconnect", (reason) => console.log(`disconnected: ${socket.id} (${reason})`));
  });

  httpServer.listen(port, "0.0.0.0", () => {
    console.log(`MedHat on http://localhost:${port}  (ESP32 connects to port ${port} too)`);
  });
});
