#include <Arduino.h>
#include <ESP32Servo.h>
#include <WiFi.h>
#include <esp_camera.h>
#include <esp_http_server.h>

namespace {

// ---------------------------------------------------------------------------
// Config
// ---------------------------------------------------------------------------
constexpr char     kWifiSsid[]            = "MilSurveillance";
constexpr char     kWifiPassword[]        = "Monitor123";
constexpr uint16_t kControlPort           = 80;
constexpr uint16_t kStreamPort            = 81;
constexpr uint8_t  kServoPin              = 13;
constexpr int      kPanMin                = 0;
constexpr int      kPanMax                = 180;
constexpr int      kPanDefault            = 90;
constexpr uint32_t kWifiConnectTimeoutMs  = 15000;
constexpr uint32_t kWifiRetryMs           = 3000;

constexpr char kStreamBoundary[] = "\r\n--mjpegframe\r\n";
constexpr char kStreamContentType[] =
    "multipart/x-mixed-replace;boundary=mjpegframe";
constexpr char kStreamPartHeader[] =
    "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

// ---------------------------------------------------------------------------
// Globals
// ---------------------------------------------------------------------------
httpd_handle_t gControlServer{nullptr};
httpd_handle_t gStreamServer{nullptr};
Servo          panServo;
volatile int   gPanDegrees  = kPanDefault;
uint32_t       gLastWifiAttemptMs = 0;

// ---------------------------------------------------------------------------
// Camera
// ---------------------------------------------------------------------------
camera_config_t makeCameraConfig() {
    camera_config_t cfg{};
    cfg.ledc_channel  = LEDC_CHANNEL_0;
    cfg.ledc_timer    = LEDC_TIMER_0;
    cfg.pin_d0        = 5;
    cfg.pin_d1        = 18;
    cfg.pin_d2        = 19;
    cfg.pin_d3        = 21;
    cfg.pin_d4        = 36;
    cfg.pin_d5        = 39;
    cfg.pin_d6        = 34;
    cfg.pin_d7        = 35;
    cfg.pin_xclk      = 0;
    cfg.pin_pclk      = 22;
    cfg.pin_vsync     = 25;
    cfg.pin_href      = 23;
    cfg.pin_sccb_sda  = 26;
    cfg.pin_sccb_scl  = 27;
    cfg.pin_pwdn      = 32;
    cfg.pin_reset     = -1;
    cfg.xclk_freq_hz  = 20000000;
    cfg.pixel_format  = PIXFORMAT_JPEG;
    cfg.frame_size    = psramFound() ? FRAMESIZE_VGA : FRAMESIZE_QVGA;
    cfg.jpeg_quality  = psramFound() ? 12 : 18;
    cfg.fb_count      = psramFound() ? 2 : 1;
    cfg.grab_mode     = CAMERA_GRAB_LATEST;
    return cfg;
}

bool initCamera() {
    camera_config_t cfg = makeCameraConfig();
    const esp_err_t err = esp_camera_init(&cfg);
    if (err != ESP_OK) {
        Serial.printf("[camera] init failed: 0x%x\n", err);
        return false;
    }
    sensor_t* s = esp_camera_sensor_get();
    if (s) {
        s->set_vflip(s, 1);
        s->set_brightness(s, 1);
        s->set_saturation(s, -1);
    }
    return true;
}

// ---------------------------------------------------------------------------
// Servo
// ---------------------------------------------------------------------------
void applyPanAngle(int requested) {
    gPanDegrees = constrain(requested, kPanMin, kPanMax);
    panServo.write(gPanDegrees);
}

void initServo() {
    ESP32PWM::allocateTimer(1);
    ESP32PWM::allocateTimer(2);
    ESP32PWM::allocateTimer(3);
    panServo.setPeriodHertz(50);
    panServo.attach(kServoPin, 500, 2400);
    applyPanAngle(kPanDefault);
}

// ---------------------------------------------------------------------------
// HTTP handlers — control server (port 80)
// ---------------------------------------------------------------------------
esp_err_t handleRoot(httpd_req_t* req) {
    char buf[256]{};
    snprintf(buf, sizeof(buf),
             "ESP32-CAM node online\n"
             "Stream: http://%s:%u/stream\n"
             "Control: /control?pan=<0-180>\n",
             WiFi.localIP().toString().c_str(), kStreamPort);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, buf);
}

esp_err_t handleStatus(httpd_req_t* req) {
    char buf[256]{};
    snprintf(buf, sizeof(buf),
             "{\"ok\":true,\"pan\":%d,"
             "\"stream\":\"http://%s:%u/stream\","
             "\"wifi\":\"%s\"}",
             gPanDegrees,
             WiFi.localIP().toString().c_str(), kStreamPort,
             WiFi.status() == WL_CONNECTED ? "up" : "down");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_sendstr(req, buf);
}

esp_err_t handleControl(httpd_req_t* req) {
    // Parse query string: pan=<value>
    char query[64]{};
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "missing query");
        return ESP_FAIL;
    }
    char panStr[16]{};
    if (httpd_query_key_value(query, "pan", panStr, sizeof(panStr)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "missing pan");
        return ESP_FAIL;
    }
    applyPanAngle(atoi(panStr));

    char buf[64]{};
    snprintf(buf, sizeof(buf), "{\"ok\":true,\"pan\":%d}", gPanDegrees);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_sendstr(req, buf);
}

esp_err_t handleHealth(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, "OK");
}

// ---------------------------------------------------------------------------
// HTTP handler — stream server (port 81)
// ---------------------------------------------------------------------------
esp_err_t handleStream(httpd_req_t* req) {
    httpd_resp_set_type(req, kStreamContentType);
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "X-Framerate", "20");

    char partHeader[64]{};
    esp_err_t res = ESP_OK;

    while (res == ESP_OK) {
        camera_fb_t* fb = esp_camera_fb_get();
        if (!fb) {
            Serial.println("[stream] frame capture failed");
            res = ESP_FAIL;
            break;
        }

        // Boundary
        res = httpd_resp_send_chunk(req, kStreamBoundary,
                                    strlen(kStreamBoundary));

        // Part header
        if (res == ESP_OK) {
            const size_t hlen = snprintf(partHeader, sizeof(partHeader),
                                         kStreamPartHeader,
                                         static_cast<unsigned>(fb->len));
            res = httpd_resp_send_chunk(req, partHeader,
                                        static_cast<ssize_t>(hlen));
        }

        // JPEG payload
        if (res == ESP_OK) {
            res = httpd_resp_send_chunk(req,
                                        reinterpret_cast<const char*>(fb->buf),
                                        static_cast<ssize_t>(fb->len));
        }

        esp_camera_fb_return(fb);
    }

    // Terminate chunked response
    httpd_resp_send_chunk(req, nullptr, 0);
    return res;
}

// ---------------------------------------------------------------------------
// Server startup
// ---------------------------------------------------------------------------
void startServers() {
    // Control server
    {
        httpd_config_t cfg     = HTTPD_DEFAULT_CONFIG();
        cfg.server_port        = kControlPort;
        cfg.ctrl_port          = 32768;
        cfg.max_open_sockets   = 4;

        if (httpd_start(&gControlServer, &cfg) == ESP_OK) {
            const httpd_uri_t routes[] = {
                {"/",        HTTP_GET, handleRoot,    nullptr},
                {"/status",  HTTP_GET, handleStatus,  nullptr},
                {"/control", HTTP_GET, handleControl, nullptr},
                {"/health",  HTTP_GET, handleHealth,  nullptr},
            };
            for (const auto& r : routes) {
                httpd_register_uri_handler(gControlServer, &r);
            }
            Serial.printf("[http] control server on port %u\n", kControlPort);
        } else {
            Serial.println("[http] control server start failed");
        }
    }

    // Stream server
    {
        httpd_config_t cfg     = HTTPD_DEFAULT_CONFIG();
        cfg.server_port        = kStreamPort;
        cfg.ctrl_port          = 32769;
        cfg.max_open_sockets   = 2;

        if (httpd_start(&gStreamServer, &cfg) == ESP_OK) {
            const httpd_uri_t streamRoute = {
                "/stream", HTTP_GET, handleStream, nullptr
            };
            httpd_register_uri_handler(gStreamServer, &streamRoute);
            Serial.printf("[http] stream server on port %u\n", kStreamPort);
        } else {
            Serial.println("[http] stream server start failed");
        }
    }
}

// ---------------------------------------------------------------------------
// WiFi
// ---------------------------------------------------------------------------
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

bool connectWifi(uint32_t timeoutMs) {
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
    if (WiFi.status() == WL_CONNECTED) return;

    const uint32_t nowMs = millis();
    if ((nowMs - gLastWifiAttemptMs) < kWifiRetryMs) return;

    Serial.println("[wifi] link lost, retrying station join");
    connectWifi(kWifiConnectTimeoutMs);
}

}  // namespace

// ---------------------------------------------------------------------------
// Arduino entry points
// ---------------------------------------------------------------------------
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

    startServers();

    Serial.printf("[ready] control=http://%s/status  stream=http://%s:%u/stream\n",
                  WiFi.localIP().toString().c_str(),
                  WiFi.localIP().toString().c_str(),
                  kStreamPort);
}

void loop() {
    maintainWifi();
    delay(10);
}
