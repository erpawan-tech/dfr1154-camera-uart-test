// Camera board test firmware (DFRobot ESP32-S3 AI Camera). Works with OV3660 (JPEG) and GC2145 (RGB565 -> JPEG).
//
// When the main board sends 'C' on the UART, it grabs a frame and sends it as a
// camlink frame (see cam_frame.h) on GPIO43(TX)/GPIO44(RX). USB serial is only for logs.
#include <Arduino.h>
#include <HardwareSerial.h>
#include "esp_camera.h"
#include "cam_frame.h"

// DFR1154 pin map, from DFRobot/DFR1154_Examples "5.3 CameraWebServer".
#define PWDN_GPIO_NUM  -1
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM   5
#define SIOD_GPIO_NUM   8
#define SIOC_GPIO_NUM   9
#define Y9_GPIO_NUM     4
#define Y8_GPIO_NUM     6
#define Y7_GPIO_NUM     7
#define Y6_GPIO_NUM    14
#define Y5_GPIO_NUM    17
#define Y4_GPIO_NUM    21
#define Y3_GPIO_NUM    18
#define Y2_GPIO_NUM    16
#define VSYNC_GPIO_NUM  1
#define HREF_GPIO_NUM   2
#define PCLK_GPIO_NUM  15
#define LED_GPIO_NUM   47   // IR/flash illumination; kept OFF

constexpr int kLinkRx = 44, kLinkTx = 43;
constexpr uint32_t kLinkBaud = 2000000;      // must match the main board
constexpr framesize_t kFrameSize = FRAMESIZE_VGA;
constexpr int kJpegQuality = 10;            // 10 best .. 63 smallest

HardwareSerial g_link(1);
uint16_t g_seq = 0;

bool init_camera(pixformat_t fmt) {
  camera_config_t c = {};
  c.ledc_channel = LEDC_CHANNEL_0; c.ledc_timer = LEDC_TIMER_0;
  c.pin_d0 = Y2_GPIO_NUM; c.pin_d1 = Y3_GPIO_NUM; c.pin_d2 = Y4_GPIO_NUM; c.pin_d3 = Y5_GPIO_NUM;
  c.pin_d4 = Y6_GPIO_NUM; c.pin_d5 = Y7_GPIO_NUM; c.pin_d6 = Y8_GPIO_NUM; c.pin_d7 = Y9_GPIO_NUM;
  c.pin_xclk = XCLK_GPIO_NUM; c.pin_pclk = PCLK_GPIO_NUM; c.pin_vsync = VSYNC_GPIO_NUM; c.pin_href = HREF_GPIO_NUM;
  c.pin_sccb_sda = SIOD_GPIO_NUM; c.pin_sccb_scl = SIOC_GPIO_NUM;
  c.pin_pwdn = PWDN_GPIO_NUM; c.pin_reset = RESET_GPIO_NUM;
  c.xclk_freq_hz = 20000000;
  c.pixel_format = fmt;
  c.frame_size = kFrameSize;
  c.jpeg_quality = kJpegQuality;
  c.fb_count = 2;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_LATEST;
  return esp_camera_init(&c) == ESP_OK;
}

void send_frame(uint8_t type, const uint8_t* data, uint32_t len) {
  uint8_t h[camlink::kHeaderSize];
  camlink::put_header(h, type, g_seq++, len);
  const uint32_t crc = camlink::crc32(data, len);
  g_link.write(h, sizeof(h));
  g_link.write(data, len);
  uint8_t t[4] = {uint8_t(crc), uint8_t(crc >> 8), uint8_t(crc >> 16), uint8_t(crc >> 24)};
  g_link.write(t, 4);
  g_link.flush();
}

void send_text(const char* fmt, ...) {
  char buf[120];
  va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof(buf), fmt, ap); va_end(ap);
  Serial.println(buf);
  send_frame(camlink::kTypeText, reinterpret_cast<uint8_t*>(buf), strlen(buf));
}

void capture_and_send() {
  camera_fb_t* fb = esp_camera_fb_get();
  if (!fb) { send_text("capture failed"); return; }
  uint8_t* jpg = fb->buf; size_t jlen = fb->len; uint8_t* owned = nullptr;
  if (fb->format != PIXFORMAT_JPEG) {                      // GC2145 path
    if (!frame2jpg(fb, 60, &owned, &jlen)) { esp_camera_fb_return(fb); send_text("jpeg convert failed"); return; }
    jpg = owned;
  }
  if (jlen > camlink::kMaxPayload) send_text("frame too big %u > %u", (unsigned)jlen, (unsigned)camlink::kMaxPayload);
  else { send_frame(camlink::kTypeJpeg, jpg, jlen); Serial.printf("sent jpeg %u bytes (%ux%u)\n", (unsigned)jlen, fb->width, fb->height); }
  if (owned) free(owned);
  esp_camera_fb_return(fb);
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_GPIO_NUM, OUTPUT); digitalWrite(LED_GPIO_NUM, LOW);
  g_link.setRxBufferSize(256);
  g_link.begin(kLinkBaud, SERIAL_8N1, kLinkRx, kLinkTx);
  delay(300);

  bool rgb = false;
  if (!init_camera(PIXFORMAT_JPEG)) {                      // GC2145 cannot do JPEG: retry as RGB565
    esp_camera_deinit();
    rgb = true;
    if (!init_camera(PIXFORMAT_RGB565)) { send_text("camera init FAILED"); return; }
  }
  sensor_t* s = esp_camera_sensor_get();
  send_text("camera ok pid=0x%04x %s psram=%d", s ? s->id.PID : 0, rgb ? "rgb565->jpeg" : "jpeg", psramFound());
  if (s && s->id.PID == OV3660_PID) { s->set_vflip(s, 1); s->set_brightness(s, 1); s->set_saturation(s, -2); }
}

void loop() {
  bool now = false;
  while (g_link.available()) if (g_link.read() == camlink::kCmdCapture) now = true;
  if (now && esp_camera_sensor_get()) capture_and_send();   // on request only, no auto timer
  delay(5);
}
