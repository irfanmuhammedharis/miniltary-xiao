#include <Arduino.h>
#include <ESP32Servo.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_camera.h>

namespace {

constexpr char kWifiSsid[] = "XIAO-Surveillance";
constexpr char kWifiPassword[] = "Monitor123";
constexpr uint16_t kControlPort = 80;
constexpr uint16_t kStreamPort = 81;
constexpr uint8_t kServoPin = 13;
constexpr int kPanMin = 0;
constexpr int kPanMax = 180;
constexpr int kPanDefault = 90;
constexpr uint32_t kWifiConnectTimeoutMs = 15000;
constexpr uint32_t kWifiRetryMs = 3000;

WebServer controlServer(kControlPort);
WiFiServer streamServer(kStreamPort);
Servo panServo;
volatile int gPanDegrees = kPanDefault;
uint32_t gLastWifiAttemptMs = 0;

camera_config_t makeCameraConfig() {
  camera_config_t config{};
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = 5;
  config.pin_d1 = 18;
  config.pin_d2 = 19;
  config.pin_d3 = 21;
  config.pin_d4 = 36;
  config.pin_d5 = 39;
  config.pin_d6 = 34;
  config.pin_d7 = 35;
  config.pin_xclk = 0;
  config.pin_pclk = 22;
  config.pin_vsync = 25;
  config.pin_href = 23;
  config.pin_sccb_sda = 26;
  config.pin_sccb_scl = 27;
  config.pin_pwdn = 32;
  config.pin_reset = -1;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size = psramFound() ? FRAMESIZE_VGA : FRAMESIZE_QVGA;
  config.jpeg_quality = psramFound() ? 14 : 18;
  config.fb_count = psramFound() ? 2 : 1;
  config.grab_mode = CAMERA_GRAB_LATEST;
  return config;
}

String streamUrl() {
  return String("http://") + WiFi.localIP().toString() + ":" + String(kStreamPort) +
         "/stream";
}

void applyPanAngle(const int requested) {
  gPanDegrees = constrain(requested, kPanMin, kPanMax);
  panServo.write(gPanDegrees);
}

void handleRoot() {
  String message = "ESP32-CAM node online\nStream: " + streamUrl() +
                   "\nControl: /control?pan=<0-180>\n";
  controlServer.send(200, "text/plain", message);
}

void handleStatus() {
  char payload[256]{};
  snprintf(payload, sizeof(payload),
           "{\"ok\":true,\"pan\":%d,\"stream\":\"%s\",\"wifi\":\"%s\"}",
           gPanDegrees, streamUrl().c_str(),
           WiFi.status() == WL_CONNECTED ? "up" : "down");
  controlServer.send(200, "application/json", payload);
}

void handleControl() {
  if (!controlServer.hasArg("pan")) {
    controlServer.send(400, "application/json",
                       "{\"ok\":false,\"error\":\"missing pan\"}");
    return;
  }

  applyPanAngle(controlServer.arg("pan").toInt());

  char payload[96]{};
  snprintf(payload, sizeof(payload), "{\"ok\":true,\"pan\":%d}", gPanDegrees);
  controlServer.send(200, "application/json", payload);
}

void handleHealth() {
  controlServer.send(200, "text/plain", "OK");
}

void streamTask(void* parameter) {
  (void)parameter;

  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      vTaskDelay(pdMS_TO_TICKS(250));
      continue;
    }

    WiFiClient client = streamServer.available();
    if (!client) {
      vTaskDelay(pdMS_TO_TICKS(20));
      continue;
    }

    client.print(
        "HTTP/1.1 200 OK\r\n"
        "Cache-Control: no-cache\r\n"
        "Pragma: no-cache\r\n"
        "Connection: close\r\n"
        "Content-Type: multipart/x-mixed-replace; boundary=frame\r\n\r\n");

    while (client.connected()) {
      camera_fb_t* frame = esp_camera_fb_get();
      if (frame == nullptr) {
        Serial.println("[stream] camera frame capture failed");
        break;
      }

      client.printf("--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n",
                    frame->len);
      const size_t written = client.write(frame->buf, frame->len);
      client.print("\r\n");
      esp_camera_fb_return(frame);

      if (written == 0) {
        break;
      }

      vTaskDelay(pdMS_TO_TICKS(45));
    }

    client.stop();
  }
}

bool initCamera() {
  camera_config_t config = makeCameraConfig();
  const esp_err_t error = esp_camera_init(&config);
  if (error != ESP_OK) {
    Serial.printf("[camera] init failed: 0x%x\n", error);
    return false;
  }

  sensor_t* sensor = esp_camera_sensor_get();
  if (sensor != nullptr) {
    sensor->set_vflip(sensor, 1);
    sensor->set_brightness(sensor, 1);
    sensor->set_saturation(sensor, -1);
  }

  return true;
}

void configureWifiStation() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);
  const IPAddress localIp(192, 168, 4, 2);
  const IPAddress gateway(192, 168, 4, 1);
  const IPAddress subnet(255, 255, 255, 0);
  WiFi.config(localIp, gateway, subnet);
}

bool connectWifi(const uint32_t timeoutMs) {
  gLastWifiAttemptMs = millis();
  WiFi.disconnect(false, true);
  delay(80);
  WiFi.begin(kWifiSsid, kWifiPassword);

  Serial.printf("[wifi] joining %s", kWifiSsid);
  const uint32_t started = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - started) < timeoutMs) {
    delay(300);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[wifi] failed to join AP");
    return false;
  }

  Serial.printf("[wifi] connected ip=%s\n", WiFi.localIP().toString().c_str());
  return true;
}

void maintainWifi() {
  if (WiFi.status() == WL_CONNECTED) {
    return;
  }

  const uint32_t nowMs = millis();
  if ((nowMs - gLastWifiAttemptMs) < kWifiRetryMs) {
    return;
  }

  Serial.println("[wifi] link lost, retrying station join");
  connectWifi(kWifiConnectTimeoutMs);
}

void initServo() {
  ESP32PWM::allocateTimer(1);
  ESP32PWM::allocateTimer(2);
  ESP32PWM::allocateTimer(3);
  panServo.setPeriodHertz(50);
  panServo.attach(kServoPin, 500, 2400);
  applyPanAngle(kPanDefault);
}

void initControlServer() {
  controlServer.on("/", HTTP_GET, handleRoot);
  controlServer.on("/status", HTTP_GET, handleStatus);
  controlServer.on("/control", HTTP_GET, handleControl);
  controlServer.on("/health", HTTP_GET, handleHealth);
  controlServer.begin();
  streamServer.begin();

  xTaskCreatePinnedToCore(streamTask, "cam-stream", 6144, nullptr, 1, nullptr, 1);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(400);
  Serial.println("\n[boot] ESP32-CAM surveillance node");

  initServo();

  if (!initCamera()) {
    delay(3000);
    ESP.restart();
  }

  configureWifiStation();
  connectWifi(kWifiConnectTimeoutMs);

  initControlServer();
  Serial.printf("[ready] status=http://%s/status stream=%s\n",
                WiFi.localIP().toString().c_str(), streamUrl().c_str());
}

void loop() {
  maintainWifi();
  if (WiFi.status() == WL_CONNECTED) {
    controlServer.handleClient();
  }
  delay(2);
}
