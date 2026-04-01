#include "Arduino.h"
#include "esp_camera.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "img_converters.h"
#include "soc/rtc_cntl_reg.h"  // brownout disable
#include "soc/soc.h"           // brownout disable
#include <ESP32Servo.h>
#include <WiFi.h>

// ---------------------------------------------------------------------------
// Camera model — AI Thinker ESP32-CAM
// ---------------------------------------------------------------------------
#define PWDN_GPIO_NUM   32
#define RESET_GPIO_NUM  -1
#define XCLK_GPIO_NUM    0
#define SIOD_GPIO_NUM   26
#define SIOC_GPIO_NUM   27
#define Y9_GPIO_NUM     35
#define Y8_GPIO_NUM     34
#define Y7_GPIO_NUM     39
#define Y6_GPIO_NUM     36
#define Y5_GPIO_NUM     21
#define Y4_GPIO_NUM     19
#define Y3_GPIO_NUM     18
#define Y2_GPIO_NUM      5
#define VSYNC_GPIO_NUM  25
#define HREF_GPIO_NUM   23
#define PCLK_GPIO_NUM   22

// ---------------------------------------------------------------------------
// Config
// ---------------------------------------------------------------------------
constexpr char     kSsid[]           = "MilSurveillance";
constexpr char     kPassword[]       = "Monitor123";
constexpr uint16_t kControlPort      = 80;
constexpr uint16_t kStreamPort       = 81;

constexpr uint8_t  kServoPin         = 13;
constexpr int      kPanMin           = 0;
constexpr int      kPanMax           = 180;
constexpr int      kPanDefault       = 90;

// Sweep: 1° every kSweepStepMs  →  0→180 in ~3.6 s
constexpr uint32_t kSweepStepMs      = 20;
// Hold a commanded angle for this long before resuming sweep
constexpr uint32_t kSweepHoldMs      = 10000;

constexpr uint32_t kWifiTimeoutMs    = 20000;
constexpr uint32_t kWifiRetryMs      = 15000;

// MJPEG stream
#define PART_BOUNDARY "mjpegframe"
static const char* kStreamContentType =
    "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char* kStreamBoundary = "\r\n--" PART_BOUNDARY "\r\n";
static const char* kStreamPart     = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

// ---------------------------------------------------------------------------
// Globals
// ---------------------------------------------------------------------------
httpd_handle_t gControlServer = nullptr;
httpd_handle_t gStreamServer  = nullptr;

Servo    panServo;
volatile int      gPanDegrees       = kPanDefault;
volatile int      gSweepDir         = 1;
volatile bool     gSweepHoldActive  = false;
volatile uint32_t gSweepHoldStartMs = 0;
uint32_t          gLastSweepStepMs  = 0;
uint32_t          gLastWifiRetryMs  = 0;

// ---------------------------------------------------------------------------
// Camera
// ---------------------------------------------------------------------------
void scanWifi() {
    Serial.println("[wifi] scanning for networks...");
    const int n = WiFi.scanNetworks();
    if (n == 0) {
        Serial.println("[wifi] scan: no networks found");
    } else {
        for (int i = 0; i < n; i++) {
            Serial.printf("[wifi] scan: %2d  %-32s  ch=%d  rssi=%d  %s\n",
                          i + 1,
                          WiFi.SSID(i).c_str(),
                          WiFi.channel(i),
                          WiFi.RSSI(i),
                          WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "open" : "enc");
        }
    }
    WiFi.scanDelete();
}

bool initCamera() {
    camera_config_t cfg = {};
    cfg.ledc_channel = LEDC_CHANNEL_0;
    cfg.ledc_timer   = LEDC_TIMER_0;
    cfg.pin_d0       = Y2_GPIO_NUM;
    cfg.pin_d1       = Y3_GPIO_NUM;
    cfg.pin_d2       = Y4_GPIO_NUM;
    cfg.pin_d3       = Y5_GPIO_NUM;
    cfg.pin_d4       = Y6_GPIO_NUM;
    cfg.pin_d5       = Y7_GPIO_NUM;
    cfg.pin_d6       = Y8_GPIO_NUM;
    cfg.pin_d7       = Y9_GPIO_NUM;
    cfg.pin_xclk     = XCLK_GPIO_NUM;
    cfg.pin_pclk     = PCLK_GPIO_NUM;
    cfg.pin_vsync    = VSYNC_GPIO_NUM;
    cfg.pin_href     = HREF_GPIO_NUM;
    cfg.pin_sccb_sda = SIOD_GPIO_NUM;
    cfg.pin_sccb_scl = SIOC_GPIO_NUM;
    cfg.pin_pwdn     = PWDN_GPIO_NUM;
    cfg.pin_reset    = RESET_GPIO_NUM;
    cfg.xclk_freq_hz = 20000000;
    cfg.pixel_format = PIXFORMAT_JPEG;

    if (psramFound()) {
        cfg.frame_size   = FRAMESIZE_VGA;
        cfg.jpeg_quality = 10;
        cfg.fb_count     = 2;
    } else {
        cfg.frame_size   = FRAMESIZE_SVGA;
        cfg.jpeg_quality = 12;
        cfg.fb_count     = 1;
    }
    cfg.grab_mode = CAMERA_GRAB_LATEST;

    esp_err_t err = esp_camera_init(&cfg);
    if (err != ESP_OK) {
        Serial.printf("[cam] init failed: 0x%x\n", err);
        return false;
    }

    sensor_t* s = esp_camera_sensor_get();
    if (s) {
        s->set_vflip(s, 1);
        s->set_brightness(s, 1);
        s->set_saturation(s, -1);
    }
    Serial.println("[cam] init OK");
    return true;
}

// ---------------------------------------------------------------------------
// Servo + sweep
// ---------------------------------------------------------------------------
void applyPan(int deg) {
    gPanDegrees = constrain(deg, kPanMin, kPanMax);
    panServo.write(gPanDegrees);
}

void initServo() {
    ESP32PWM::allocateTimer(1);
    panServo.setPeriodHertz(50);
    panServo.attach(kServoPin, 500, 2400);
    applyPan(kPanDefault);
    gLastSweepStepMs = millis();
    Serial.printf("[servo] attached pin=%d\n", kServoPin);
}

void updateSweep() {
    if (gSweepHoldActive) {
        if ((millis() - gSweepHoldStartMs) < kSweepHoldMs) return;
        gSweepHoldActive = false;
        Serial.println("[servo] hold expired — resuming sweep");
    }

    const uint32_t now = millis();
    if ((now - gLastSweepStepMs) < kSweepStepMs) return;
    gLastSweepStepMs = now;

    int next = gPanDegrees + gSweepDir;
    if (next >= kPanMax)      { next = kPanMax; gSweepDir = -1; }
    else if (next <= kPanMin) { next = kPanMin; gSweepDir =  1; }

    gPanDegrees = next;
    panServo.write(next);
}

// ---------------------------------------------------------------------------
// HTTP — stream (port 81)
// ---------------------------------------------------------------------------
static esp_err_t streamHandler(httpd_req_t* req) {
    camera_fb_t* fb        = nullptr;
    esp_err_t    res       = ESP_OK;
    size_t       jpgLen    = 0;
    uint8_t*     jpgBuf    = nullptr;
    char         partBuf[64];

    httpd_resp_set_type(req, kStreamContentType);
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store, no-cache, must-revalidate, pre-check=0, post-check=0, max-age=0");
    httpd_resp_set_hdr(req, "Pragma", "no-cache");

    Serial.println("[stream] client connected");

    while (res == ESP_OK) {
        fb = esp_camera_fb_get();
        if (!fb) {
            Serial.println("[stream] frame capture failed");
            res = ESP_FAIL;
            break;
        }

        // Convert to JPEG if the sensor returned a raw format
        bool converted = false;
        if (fb->format != PIXFORMAT_JPEG) {
            converted = frame2jpg(fb, 80, &jpgBuf, &jpgLen);
            esp_camera_fb_return(fb);
            fb = nullptr;
            if (!converted) {
                Serial.println("[stream] JPEG conversion failed");
                res = ESP_FAIL;
                break;
            }
        } else {
            jpgLen = fb->len;
            jpgBuf = fb->buf;
        }

        // Boundary → part header → JPEG payload
        res = httpd_resp_send_chunk(req, kStreamBoundary, strlen(kStreamBoundary));
        if (res == ESP_OK) {
            size_t hlen = snprintf(partBuf, sizeof(partBuf),
                                   kStreamPart, (unsigned)jpgLen);
            res = httpd_resp_send_chunk(req, partBuf, (ssize_t)hlen);
        }
        if (res == ESP_OK) {
            res = httpd_resp_send_chunk(req, (const char*)jpgBuf, (ssize_t)jpgLen);
        }

        if (fb) { esp_camera_fb_return(fb); fb = nullptr; }
        else if (converted) { free(jpgBuf); }
        jpgBuf = nullptr;
    }

    Serial.println("[stream] client disconnected");
    httpd_resp_send_chunk(req, nullptr, 0);
    return res;
}

// ---------------------------------------------------------------------------
// HTTP — control (port 80)
// ---------------------------------------------------------------------------
static esp_err_t rootHandler(httpd_req_t* req) {
    char buf[256];
    snprintf(buf, sizeof(buf),
             "ESP32-CAM online\nIP: %s\nStream: http://%s:%u/stream\n"
             "Control: /control?pan=<0-180>\nStatus: /status\n",
             WiFi.localIP().toString().c_str(),
             WiFi.localIP().toString().c_str(), kStreamPort);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, buf);
}

static esp_err_t statusHandler(httpd_req_t* req) {
    char buf[320];
    snprintf(buf, sizeof(buf),
             "{\"ok\":true,\"pan\":%d,\"holdActive\":%s,"
             "\"stream\":\"http://%s:%u/stream\","
             "\"wifi\":\"%s\",\"ip\":\"%s\"}",
             (int)gPanDegrees,
             gSweepHoldActive ? "true" : "false",
             WiFi.localIP().toString().c_str(), kStreamPort,
             WiFi.status() == WL_CONNECTED ? "up" : "down",
             WiFi.localIP().toString().c_str());
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_sendstr(req, buf);
}

static esp_err_t controlHandler(httpd_req_t* req) {
    char query[64] = {};
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "missing query");
        return ESP_FAIL;
    }
    char panStr[16] = {};
    if (httpd_query_key_value(query, "pan", panStr, sizeof(panStr)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "missing pan");
        return ESP_FAIL;
    }

    applyPan(atoi(panStr));
    gSweepHoldStartMs = millis();
    gSweepHoldActive  = true;
    Serial.printf("[servo] cmd %d° — hold %lus then sweep\n",
                  (int)gPanDegrees, kSweepHoldMs / 1000UL);

    char buf[64];
    snprintf(buf, sizeof(buf), "{\"ok\":true,\"pan\":%d}", (int)gPanDegrees);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_sendstr(req, buf);
}

static esp_err_t healthHandler(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, "OK");
}

// Single JPEG snapshot — works on iOS Safari which doesn't support MJPEG <img>
static esp_err_t snapshotHandler(httpd_req_t* req) {
    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "capture failed");
        return ESP_FAIL;
    }

    size_t   jpgLen = fb->len;
    uint8_t* jpgBuf = fb->buf;
    bool     converted = false;

    if (fb->format != PIXFORMAT_JPEG) {
        converted = frame2jpg(fb, 80, &jpgBuf, &jpgLen);
        esp_camera_fb_return(fb);
        fb = nullptr;
        if (!converted) {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "jpeg failed");
            return ESP_FAIL;
        }
    }

    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t res = httpd_resp_send(req, (const char*)jpgBuf, (ssize_t)jpgLen);

    if (fb)        { esp_camera_fb_return(fb); }
    else if (converted) { free(jpgBuf); }
    return res;
}

// ---------------------------------------------------------------------------
// Server startup
// ---------------------------------------------------------------------------
void startServers() {
    // Control server — port 80
    {
        httpd_config_t cfg   = HTTPD_DEFAULT_CONFIG();
        cfg.server_port      = kControlPort;
        cfg.ctrl_port        = 32768;
        cfg.max_open_sockets = 4;
        if (httpd_start(&gControlServer, &cfg) == ESP_OK) {
            const httpd_uri_t routes[] = {
                {"/",          HTTP_GET, rootHandler,      nullptr},
                {"/status",    HTTP_GET, statusHandler,    nullptr},
                {"/control",   HTTP_GET, controlHandler,   nullptr},
                {"/health",    HTTP_GET, healthHandler,    nullptr},
                {"/snapshot",  HTTP_GET, snapshotHandler,  nullptr},
            };
            for (const auto& r : routes)
                httpd_register_uri_handler(gControlServer, &r);
            Serial.printf("[http] control on :%u\n", kControlPort);
        } else {
            Serial.println("[http] control server FAILED");
        }
    }

    // Stream server — port 81
    {
        httpd_config_t cfg   = HTTPD_DEFAULT_CONFIG();
        cfg.server_port      = kStreamPort;
        cfg.ctrl_port        = 32769;
        cfg.max_open_sockets = 4;  // listen + active stream + reconnect headroom
        if (httpd_start(&gStreamServer, &cfg) == ESP_OK) {
            const httpd_uri_t streamRoute = {"/stream", HTTP_GET, streamHandler, nullptr};
            httpd_register_uri_handler(gStreamServer, &streamRoute);
            Serial.printf("[http] stream  on :%u/stream\n", kStreamPort);
        } else {
            Serial.println("[http] stream server FAILED");
        }
    }
}

// ---------------------------------------------------------------------------
// WiFi
// ---------------------------------------------------------------------------
void connectWifi() {
    gLastWifiRetryMs = millis();
    Serial.printf("[wifi] joining %s ...\n", kSsid);

    // Full mode cycle so WiFi.config() is the only IP config in effect
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    delay(300);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.persistent(false);
    WiFi.setAutoReconnect(false);
    delay(150);

    // Static IP — must be set AFTER mode(STA) and BEFORE begin()
    const IPAddress ip (192, 168, 4, 2);
    const IPAddress gw (192, 168, 4, 1);
    const IPAddress sn (255, 255, 255, 0);
    WiFi.config(ip, gw, sn, gw);

    WiFi.begin(kSsid, kPassword);

    const uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && (millis() - t0) < kWifiTimeoutMs) {
        delay(500);
        Serial.print(".");
    }
    Serial.println();

    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("[wifi] connected  ip=%s\n",
                      WiFi.localIP().toString().c_str());
        if (WiFi.localIP() != ip) {
            Serial.printf("[wifi] WARN expected %s got %s\n",
                          ip.toString().c_str(),
                          WiFi.localIP().toString().c_str());
        }
    } else {
        Serial.println("[wifi] failed — will retry");
    }
}

void maintainWifi() {
    if (WiFi.status() == WL_CONNECTED) return;
    if ((millis() - gLastWifiRetryMs) < kWifiRetryMs) return;

    gLastWifiRetryMs = millis();
    Serial.println("[wifi] link lost — reconnecting (STA only, servers preserved)");

    // Do NOT cycle through WIFI_OFF — that destroys the lwIP netif and
    // invalidates the httpd socket bindings on ports 80 and 81.
    // A simple disconnect + config + begin is sufficient for a re-join.
    WiFi.disconnect(false, false);
    delay(200);

    const IPAddress ip(192, 168, 4, 2);
    const IPAddress gw(192, 168, 4, 1);
    const IPAddress sn(255, 255, 255, 0);
    WiFi.config(ip, gw, sn, gw);
    WiFi.begin(kSsid, kPassword);

    // Wait up to kWifiTimeoutMs for association
    const uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && (millis() - t0) < kWifiTimeoutMs) {
        delay(500);
        Serial.print(".");
    }
    Serial.println();

    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("[wifi] reconnected ip=%s\n",
                      WiFi.localIP().toString().c_str());
    } else {
        Serial.println("[wifi] reconnect failed — will retry");
    }
}

// ---------------------------------------------------------------------------
// Entry points
// ---------------------------------------------------------------------------
void setup() {
    // Disable brownout detector — AI Thinker board has a weak 3.3 V regulator
    // that can dip during WiFi Tx bursts and trigger spurious resets.
    WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);

    Serial.begin(115200);
    delay(500);
    Serial.println("\n[boot] ESP32-CAM surveillance node");

    initServo();

    if (!initCamera()) {
        Serial.println("[boot] camera failed — restarting in 3 s");
        delay(3000);
        ESP.restart();
    }

    // Scan before connecting so we can confirm the AP is visible
    WiFi.mode(WIFI_STA);
    delay(100);
    scanWifi();

    connectWifi();
    startServers();

    Serial.printf("[ready] stream=http://%s:%u/stream  status=http://%s/status\n",
                  WiFi.localIP().toString().c_str(), kStreamPort,
                  WiFi.localIP().toString().c_str());
}

void loop() {
    maintainWifi();
    updateSweep();
    delay(10);
}
