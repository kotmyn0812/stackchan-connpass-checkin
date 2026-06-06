#include <M5Unified.h>
#include <M5StackChan.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <esp_camera.h>
#include <vector>
#include "config.h"
#include "audio/prompt_wav.h"
#include "audio/read_wav.h"
#include "audio/complete_wav.h"

extern "C" {
#include "quirc/quirc.h"
}

const bool ENABLE_POST_AFTER_QR_READ = true;
const unsigned long PROMPT_INTERVAL_MS = 10000;
const unsigned long MOTION_MIN_INTERVAL_MS = 6000;
const unsigned long MOTION_MAX_INTERVAL_MS = 14000;

static camera_config_t cameraConfig = {
  .pin_pwdn = -1,
  .pin_reset = -1,
  .pin_xclk = -1,
  .pin_sscb_sda = 12,
  .pin_sscb_scl = 11,
  .pin_d7 = 47,
  .pin_d6 = 48,
  .pin_d5 = 16,
  .pin_d4 = 15,
  .pin_d3 = 42,
  .pin_d2 = 41,
  .pin_d1 = 40,
  .pin_d0 = 39,
  .pin_vsync = 46,
  .pin_href = 38,
  .pin_pclk = 45,
  .xclk_freq_hz = 20000000,
  .ledc_timer = LEDC_TIMER_0,
  .ledc_channel = LEDC_CHANNEL_0,
  .pixel_format = PIXFORMAT_GRAYSCALE,
  .frame_size = FRAMESIZE_QVGA,
  .jpeg_quality = 0,
  .fb_count = 2,
  .fb_location = CAMERA_FB_IN_PSRAM,
  .grab_mode = CAMERA_GRAB_LATEST,
  .sccb_i2c_port = -1,
};

struct quirc *qrDecoder = nullptr;
struct quirc_code qrCodeWork;
struct quirc_data qrDataWork;
String lastQrPayload = "";
unsigned long lastQrMillis = 0;
uint16_t qrDecoderWidth = 0;
uint16_t qrDecoderHeight = 0;
uint8_t frameCounter = 0;
unsigned long lastQrDebugMillis = 0;
String lastDecodeVariant = "";
unsigned long lastPromptMillis = 0;
unsigned long nextMotionMillis = 0;
bool isProcessingQr = false;

void showStatus(const String &line1, const String &line2 = "") {
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setTextSize(2);
  M5.Display.setCursor(10, 20);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.println(line1);
  if (line2.length()) {
    M5.Display.setCursor(10, 60);
    M5.Display.println(line2);
  }
}

void showStatus3(const String &line1, const String &line2, const String &line3) {
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setTextSize(2);
  M5.Display.setCursor(10, 20);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.println(line1);
  M5.Display.setCursor(10, 60);
  M5.Display.println(line2);
  M5.Display.setCursor(10, 100);
  M5.Display.println(line3);
}

void showReceiptReadMessage() {
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.setFont(&fonts::efontJA_24);
  M5.Display.setTextSize(1);
  M5.Display.setCursor(52, 78);
  M5.Display.println("受付票を");
  M5.Display.setCursor(28, 118);
  M5.Display.println("読み取りました！");
  M5.Display.setFont(&fonts::Font0);
  M5.Display.setTextSize(2);
}

void showCheckinCompleteMessage() {
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.setFont(&fonts::efontJA_24);
  M5.Display.setTextSize(1);
  M5.Display.setCursor(52, 78);
  M5.Display.println("受付が");
  M5.Display.setCursor(52, 118);
  M5.Display.println("完了しました");
  M5.Display.setFont(&fonts::Font0);
  M5.Display.setTextSize(2);
}

void playPromptVoice() {
  M5.Speaker.playWav(prompt_wav, prompt_wav_len, 1, -1, true);
}

void playReceiptReadVoice() {
  M5.Speaker.playWav(read_wav, read_wav_len, 1, -1, true);
}

void playCheckinCompleteVoice() {
  M5.Speaker.playWav(complete_wav, complete_wav_len, 1, -1, true);
}

void scheduleNextMotion() {
  nextMotionMillis = millis() + random(MOTION_MIN_INTERVAL_MS, MOTION_MAX_INTERVAL_MS);
}

void randomMotion() {
  int action = random(0, 5);
  switch (action) {
    case 0:
      M5StackChan.Motion.move(random(-350, 351), random(250, 651), 350);
      break;
    case 1:
      M5StackChan.Motion.moveX(random(-500, 501), 350);
      break;
    case 2:
      M5StackChan.Motion.moveY(random(250, 651), 300);
      break;
    case 3:
      M5StackChan.Motion.rotateX(random(0, 2) == 0 ? -250 : 250);
      delay(350);
      M5StackChan.Motion.stop();
      break;
    default:
      M5StackChan.Motion.goHome(350);
      break;
  }
}

void runIdleFeatures() {
  if (isProcessingQr) {
    return;
  }

  unsigned long now = millis();
  if (now - lastPromptMillis >= PROMPT_INTERVAL_MS) {
    playPromptVoice();
    lastPromptMillis = now;
  }

  if (nextMotionMillis == 0 || now >= nextMotionMillis) {
    randomMotion();
    scheduleNextMotion();
  }
}

bool connectWiFi(unsigned long timeoutMs = 15000) {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - start) < timeoutMs) {
    String dots = ".";
    showStatus("Connecting to Wi-Fi", dots);
    delay(500);
    M5.update();
  }

  if (WiFi.status() == WL_CONNECTED) {
    showStatus("Wi-Fi Connected", WiFi.localIP().toString());
    return true;
  } else {
    showStatus("Wi-Fi Connect Failed", "Check credentials");
    return false;
  }
}

struct ParsedURL {
  String event_id;
  String middle_id;
  String checkin_no;
};

ParsedURL parseConnpassUrl(const String &url) {
  ParsedURL r;
  // 単純な分割解析
  String s = url;
  if (s.endsWith("/")) s.remove(s.length() - 1);
  // split by '/'
  std::vector<String> parts;
  int start = 0;
  for (int i = 0; i <= s.length(); ++i) {
    if (i == s.length() || s[i] == '/') {
      parts.push_back(s.substring(start, i));
      start = i + 1;
    }
  }

  // find "event" and "qr_checkin"
  int eventIdx = -1, qrIdx = -1;
  for (size_t i = 0; i < parts.size(); ++i) {
    if (parts[i] == "event") eventIdx = i;
    if (parts[i] == "qr_checkin") qrIdx = i;
  }

  if (eventIdx >= 0 && (size_t)eventIdx + 1 < parts.size()) {
    r.event_id = parts[eventIdx + 1];
  }
  if (qrIdx >= 0) {
    if ((size_t)qrIdx + 1 < parts.size()) r.middle_id = parts[qrIdx + 1];
    if ((size_t)qrIdx + 2 < parts.size()) r.checkin_no = parts[qrIdx + 2];
  }
  return r;
}

bool isValidConnpassCheckin(const ParsedURL &p) {
  return p.event_id.length() > 0 && p.middle_id.length() > 0 && p.checkin_no.length() > 0;
}

String urlEncode(const String &value) {
  String encoded = "";
  const char *hex = "0123456789ABCDEF";
  for (size_t i = 0; i < value.length(); ++i) {
    char c = value[i];
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      encoded += c;
    } else if (c == ' ') {
      encoded += "%20";
    } else {
      encoded += '%';
      encoded += hex[(c >> 4) & 0x0F];
      encoded += hex[c & 0x0F];
    }
  }
  return encoded;
}

bool postToGAS(const ParsedURL &p, const String &qrUrl, String &responseBody) {
  if (WiFi.status() != WL_CONNECTED) return false;

  String requestUrl = String(GAS_URL);
  requestUrl += "?event_id=" + urlEncode(p.event_id);
  requestUrl += "&middle_id=" + urlEncode(p.middle_id);
  requestUrl += "&checkin_no=" + urlEncode(p.checkin_no);
  requestUrl += "&qr_url=" + urlEncode(qrUrl);

  WiFiClientSecure client;
  client.setInsecure();
  client.setTimeout(20000);

  HTTPClient http;
  http.setTimeout(20000);
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
  http.useHTTP10(true);

  Serial.println("GET URL: " + requestUrl);
  if (!http.begin(client, requestUrl)) {
    responseBody = "HTTP begin failed";
    Serial.println(responseBody);
    return false;
  }

  http.addHeader("Accept", "application/json");
  http.addHeader("User-Agent", "ESP32-StackChan");

  int statusCode = http.GET();
  responseBody = http.getString();
  String errorText = http.errorToString(statusCode);
  http.end();

  Serial.println("HTTP code: " + String(statusCode));
  Serial.println("HTTP error: " + errorText);
  Serial.println("HTTP body: " + responseBody);

  if (statusCode >= 200 && statusCode < 300) {
    return true;
  }

  String bodyLower = responseBody;
  bodyLower.toLowerCase();
  return bodyLower.indexOf("\"status\":\"ok\"") >= 0 || bodyLower.indexOf("status\":\"ok\"") >= 0;
}

bool setupQrReader() {
  showStatus("QR Camera Setup", "Please wait...");

  M5.In_I2C.release();
  esp_err_t err = esp_camera_init(&cameraConfig);
  if (err != ESP_OK) {
    String message = "Camera init failed";
    showStatus("QR Setup Failed", message);
    Serial.printf("Camera init failed: 0x%x\n", err);
    return false;
  }

  sensor_t *sensor = esp_camera_sensor_get();
  if (sensor) {
    sensor->set_framesize(sensor, FRAMESIZE_QVGA);
    sensor->set_hmirror(sensor, 0);
    sensor->set_vflip(sensor, 0);
  }

  qrDecoder = quirc_new();
  if (!qrDecoder) {
    showStatus("QR Setup Failed", "No QR memory");
    Serial.println("quirc_new failed");
    return false;
  }

  showStatus("QR Ready", "Show connpass QR");
  Serial.println("QR reader started");
  return true;
}

bool ensureQrDecoderSize(camera_fb_t *fb) {
  if (qrDecoderWidth != fb->width || qrDecoderHeight != fb->height) {
    if (quirc_resize(qrDecoder, fb->width, fb->height) < 0) {
      Serial.println("quirc_resize failed");
      return false;
    }
    qrDecoderWidth = fb->width;
    qrDecoderHeight = fb->height;
  }
  return true;
}

String decodeQrVariant(camera_fb_t *fb, bool mirrorX, bool mirrorY, const char *variantName) {
  uint8_t *image = quirc_begin(qrDecoder, nullptr, nullptr);
  const int width = fb->width;
  const int height = fb->height;

  if (!mirrorX && !mirrorY) {
    memcpy(image, fb->buf, width * height);
  } else {
    for (int y = 0; y < height; ++y) {
      int srcY = mirrorY ? (height - 1 - y) : y;
      for (int x = 0; x < width; ++x) {
        int srcX = mirrorX ? (width - 1 - x) : x;
        image[y * width + x] = fb->buf[srcY * width + srcX];
      }
      if ((y % 32) == 0) {
        yield();
      }
    }
  }

  quirc_end(qrDecoder);

  int count = quirc_count(qrDecoder);
  unsigned long now = millis();
  if (count > 0 || now - lastQrDebugMillis > 1000) {
    Serial.printf("QR candidates: %d (%s)\n", count, variantName);
    lastQrDebugMillis = now;
  }

  for (int i = 0; i < count; ++i) {
    quirc_extract(qrDecoder, i, &qrCodeWork);

    quirc_decode_error_t decodeErr = quirc_decode(&qrCodeWork, &qrDataWork);
    if (decodeErr) {
      if (count > 0) {
        Serial.printf("QR decode failed: %s (%s)\n", quirc_strerror(decodeErr), variantName);
      }
      continue;
    }

    qrDataWork.payload[qrDataWork.payload_len] = '\0';
    lastDecodeVariant = String(variantName);
    return String((const char *)qrDataWork.payload);
  }

  return "";
}

String readQrFromCamera() {
  if (!qrDecoder) {
    return "";
  }

  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) {
    Serial.println("Camera capture failed");
    return "";
  }

  M5.Display.pushGrayscaleImage(0, 0, fb->width, fb->height, fb->buf, lgfx::color_depth_t::grayscale_8bit, TFT_WHITE, TFT_BLACK);

  frameCounter++;
  if ((frameCounter % 5) != 0) {
    esp_camera_fb_return(fb);
    return "";
  }

  if (!ensureQrDecoderSize(fb)) {
    esp_camera_fb_return(fb);
    return "";
  }

  String decoded = decodeQrVariant(fb, true, false, "mirror-x");
  if (!decoded.length()) decoded = decodeQrVariant(fb, false, false, "normal");
  if (!decoded.length()) decoded = decodeQrVariant(fb, false, true, "mirror-y");
  if (!decoded.length()) decoded = decodeQrVariant(fb, true, true, "rotate-180");

  esp_camera_fb_return(fb);
  return decoded;
}

void handleQrPayload(const String &qrPayload) {
  isProcessingQr = true;
  Serial.println("QR payload: " + qrPayload);
  Serial.println("QR decode variant: " + lastDecodeVariant);

  ParsedURL parsed = parseConnpassUrl(qrPayload);
  if (!isValidConnpassCheckin(parsed)) {
    showStatus("Invalid QR", "Not connpass checkin");
    Serial.println("Invalid connpass QR");
    delay(1500);
    showStatus("QR Ready", "Show connpass QR");
    isProcessingQr = false;
    return;
  }

  showReceiptReadMessage();
  playReceiptReadVoice();
  M5StackChan.Motion.move(0, 450, 450);

  if (!ENABLE_POST_AFTER_QR_READ) {
    delay(3000);
    showStatus("QR Ready", "Show connpass QR");
    isProcessingQr = false;
    return;
  }

  if (WiFi.status() != WL_CONNECTED) {
    if (!connectWiFi()) {
      showStatus("POST Skipped", "No Wi-Fi");
      delay(1500);
      showStatus("QR Ready", "Show connpass QR");
      isProcessingQr = false;
      return;
    }
  }

  String resp;
  bool ok = postToGAS(parsed, qrPayload, resp);
  if (ok) {
    showCheckinCompleteMessage();
    playCheckinCompleteVoice();
  } else {
    showStatus3("POST Failed", "No:" + parsed.checkin_no, resp);
  }
  delay(3000);
  showStatus("QR Ready", "Show connpass QR");
  lastPromptMillis = millis();
  scheduleNextMotion();
  isProcessingQr = false;
}

void setup() {
  M5StackChan.begin();

  Serial.begin(115200);
  randomSeed((uint32_t)esp_random());
  M5.Speaker.setVolume(180);
  M5.Speaker.begin();
  M5StackChan.Motion.goHome(350);

  showStatus("connpass Checker", "Initializing...");
  delay(800);

  connectWiFi();
  delay(800);

  setupQrReader();
  playPromptVoice();
  lastPromptMillis = millis();
  scheduleNextMotion();
}

void loop() {
  M5StackChan.update();
  runIdleFeatures();

  String qrPayload = readQrFromCamera();
  qrPayload.trim();
  if (qrPayload.length() == 0) {
    delay(80);
    return;
  }

  // 同じQRをカメラが連続検出するため、短時間の重複POSTを防ぐ
  unsigned long now = millis();
  if (qrPayload == lastQrPayload && (now - lastQrMillis) < 10000) {
    return;
  }
  lastQrPayload = qrPayload;
  lastQrMillis = now;

  handleQrPayload(qrPayload);
}
