// WiFi + socket.io connection and the status LED. Nothing here blocks.

bool socketReady   = false;   // true once the socket.io namespace is joined
bool socketStarted = false;   // socketIO.begin() runs once, after WiFi first connects

void socketIOEvent(socketIOmessageType_t type, uint8_t *payload, size_t length) {
  switch (type) {
    case sIOtype_CONNECT:
      // EIO=3: the server joins the default namespace "/" by itself. Sending a
      // namespace CONNECT here would make the server close the connection.
      socketReady = true;
      Serial.println("[IO] connected");
      break;
    case sIOtype_DISCONNECT:
      socketReady = false;
      Serial.println("[IO] disconnected");
      break;
    case sIOtype_EVENT:                        // payload: ["mode",{"mode":2}]
      if (strncmp((const char *)payload, "[\"mode\"", 7) == 0) {
        onModeEvent((const char *)payload + 7);
      } else if (strncmp((const char *)payload, "[\"pacerConfig\"", 14) == 0) {
        onPacerConfigEvent((const char *)payload + 14);   // Mode 2 settings switch (Mode2_MobitzII.ino)
        chbOnConfigEvent((const char *)payload + 14);     // Mode 3 settings switch (Mode3_CompleteHeartBlock.ino)
      }
      break;
    default:
      break;
  }
}

bool socketOnline() {
  return socketReady && socketIO.isConnected();
}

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

  // Every 2 s: shows which link in the chain is failing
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
  } else if (millis() - lastBlink >= 250) {
    lastBlink = millis();
    blinkState = !blinkState;
    digitalWrite(StatusLED, blinkState);
  }
}
