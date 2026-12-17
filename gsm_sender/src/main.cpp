// Gets a JPEG from the camera board over UART and uploads it with an HTTP POST through a
// SIMCom A7670C modem.
//
// Commands on the USB serial port (115200):
//   s  signal, SIM and network status
//   p  take a photo and dump it to USB ("JPEG_BIN <len>" followed by the raw bytes)
//   u  take a photo and upload it once
//   g  take and upload 50 photos in a row, printing timing and heap for each
#include <Arduino.h>
#include <HardwareSerial.h>
#include "cam_frame.h"

// ---- change these for your board ----
constexpr int kCamRx = 40, kCamTx = 39;      // camera 43/T -> GPIO40, camera 44/R -> GPIO39
constexpr int kModemRx = 43, kModemTx = 44;  // ESP32 pins connected to modem TXD / RXD
constexpr uint32_t kCamBaud = 2000000;       // must match the camera firmware
constexpr uint32_t kModemBaud = 115200;
// Public test server: it only answers 200. Anything sent here leaves your network.
const char* kUrl = "http://httpbin.org/status/200";
// -------------------------------------

HardwareSerial cam(2), modem(1);
uint8_t* photo = nullptr;
camlink::Decoder* dec = nullptr;

// Returns the JPEG length, or 0 on timeout / CRC error. The bytes are in `photo`.
uint32_t take_photo() {
  while (cam.available()) cam.read();
  cam.write(camlink::kCmdCapture);
  const uint32_t t0 = millis();
  camlink::Frame f;
  while (millis() - t0 < 3000) {
    while (cam.available() > 0) {
      if (!dec->feed(cam.read(), f)) continue;
      if (!f.crc_ok) { Serial.println("camera: CRC error"); return 0; }
      if (f.type == camlink::kTypeJpeg) return f.len;
    }
    delay(1);
  }
  Serial.println("camera: timeout");
  return 0;
}

// Sends an AT command (or nothing, if cmd is empty) and waits for `token` or ERROR.
String at(const String& cmd, uint32_t wait, const char* token = "OK") {
  if (cmd.length()) {
    while (modem.available()) modem.read();
    modem.print(cmd);
    modem.print('\r');
  }
  String r;
  const uint32_t t0 = millis();
  while (millis() - t0 < wait) {
    while (modem.available()) r += (char)modem.read();
    int k = r.indexOf(token);
    if (k >= 0 && (strcmp(token, "+HTTPACTION:") || r.indexOf('\n', k) > 0)) break;
    if (r.indexOf("ERROR") >= 0) break;
    delay(5);
  }
  return r;
}

String post(const uint8_t* data, uint32_t len) {
  String r = at(String("AT+HTTPDATA=") + len + ",30", 8000, "DOWNLOAD");
  if (r.indexOf("DOWNLOAD") < 0) return "no DOWNLOAD prompt";
  modem.write(data, len);
  if (at("", 15000).indexOf("OK") < 0) return "modem did not take the data";
  r = at("AT+HTTPACTION=1", 60000, "+HTTPACTION:");
  int k = r.indexOf("+HTTPACTION:");
  return k >= 0 ? r.substring(k, r.indexOf('\r', k)) : "no HTTPACTION result";
}

void upload(int n) {
  int ok = 0;
  at("AT+HTTPTERM", 2000);
  if (at("AT+HTTPINIT", 10000).indexOf("OK") < 0) { Serial.println("modem: HTTPINIT failed"); return; }
  at(String("AT+HTTPPARA=\"URL\",\"") + kUrl + "\"", 5000);
  at("AT+HTTPPARA=\"CONTENT\",\"image/jpeg\"", 5000);
  for (int i = 1; i <= n; i++) {
    const uint32_t len = take_photo();
    if (!len) { Serial.printf("#%d no photo\n", i); continue; }
    const uint32_t t0 = millis();
    String res = post(photo, len);
    if (res.indexOf(",200,") >= 0) ok++;
    Serial.printf("#%d %u bytes %lu ms | %s | heap %u\n", i, (unsigned)len,
                  (unsigned long)(millis() - t0), res.c_str(), (unsigned)ESP.getFreeHeap());
  }
  at("AT+HTTPTERM", 3000);
  Serial.printf("DONE %d/%d uploads ok\n", ok, n);
}

void status() {
  const char* cmds[] = {"ATI", "AT+CPIN?", "AT+CSQ", "AT+COPS?", "AT+CEREG?", "AT+CGATT?", "AT+CGPADDR"};
  for (auto c : cmds) Serial.printf("--- %s\n%s\n", c, at(c, 3000).c_str());
}

void dump() {
  const uint32_t len = take_photo();
  Serial.printf("JPEG_BIN %u\n", (unsigned)len);
  if (len) Serial.write(photo, len);
  Serial.flush();
}

void setup() {
  Serial.begin(115200);
  photo = (uint8_t*)malloc(camlink::kMaxPayload);
  dec = new camlink::Decoder(photo);
  cam.setRxBufferSize(16384);
  cam.begin(kCamBaud, SERIAL_8N1, kCamRx, kCamTx);
  modem.setRxBufferSize(4096);
  modem.begin(kModemBaud, SERIAL_8N1, kModemRx, kModemTx);
}

void loop() {
  if (Serial.available()) {
    switch (Serial.read()) {
      case 's': status(); break;
      case 'p': dump(); break;
      case 'u': upload(1); break;
      case 'g': upload(50); break;
    }
  }
  delay(10);
}
