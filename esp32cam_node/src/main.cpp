#include "Arduino.h"
#include "esp_camera.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "img_converters.h"   // frame2jpg, frame2jpg_cb, frame2bmp
#include "soc/rtc_cntl_reg.h" // brownout disable
#include "soc/soc.h"          // brownout disable
#include <ESP32Servo.h>
#include <WiFi.h>

// ---------------------------------------------------------------------------
// Camera model — AI Thinker ESP32-CAM (OV2640)
// ---------------------------------------------------------------------------
#define PWDN_GPIO_NUM    32
#define RESET_GPIO_NUM   -1
#define XCLK_GPIO_NUM     0
#define SIOD_GPIO_NUM    26
#define SIOC_GPIO_NUM    27
#define Y9_GPIO_NUM      35
#define Y8_GPIO_NUM      34
#define Y7_GPIO_NUM      39
#define Y6_GPIO_NUM      36
#define Y5_GPIO_NUM      21
#define Y4_GPIO_NUM      19
#define Y3_GPIO_NUM      18
#define Y2_GPIO_NUM       5
#define VSYNC_GPIO_NUM   25
#define HREF_GPIO_NUM    23
#define PCLK_GPIO_NUM    22

// GPIO 4 = flash LED on AI Thinker board
#define LED_GPIO_NUM      4

// ---------------------------------------------------------------------------
// Config
// ---------------------------------------------------------------------------
constexpr char     kSsid[]        = "MilSurveillance";
constexpr char     kPassword[]    = "Monitor123";
constexpr uint16_t kControlPort   = 80;
constexpr uint16_t kStreamPort    = 81;

constexpr uint8_t  kServoPin      = 13;
constexpr int      kPanMin        = 0;
constexpr int      kPanMax        = 180;
constexpr int      kPanDefault    = 90;

// Sweep: 1° per step, hold a commanded angle for kSweepHoldMs before resuming
constexpr uint32_t kSweepStepMs   = 20;
constexpr uint32_t kSweepHoldMs   = 10000;

constexpr uint32_t kWifiTimeoutMs = 20000;
constexpr uint32_t kWifiRetryMs   = 15000;

// MJPEG stream — timestamp added to each part header (same as reference)
#define PART_BOUNDARY "mjpegframe"
static const char* kStreamContentType =
    "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char* kStreamBoundary = "\r\n--" PART_BOUNDARY "\r\n";
static const char* kStreamPart     =
    "Content-Type: image/jpeg\r\nContent-Length: %u\r\nX-Timestamp: %d.%06d\r\n\r\n";

// ---------------------------------------------------------------------------
// LED flash (reference pattern)
// ---------------------------------------------------------------------------
#define CONFIG_LED_MAX_INTENSITY 255
static int  sLedDuty   = 0;
static bool sStreaming  = false;

static void enableLed(bool on) {
    int duty = on ? sLedDuty : 0;
    // Cap duty during streaming to avoid overheating the flash LED
    if (on && sStreaming && duty > CONFIG_LED_MAX_INTENSITY)
        duty = CONFIG_LED_MAX_INTENSITY;
    ledcWrite(LED_GPIO_NUM, duty);
}

static void setupLedFlash() {
    ledcAttach(LED_GPIO_NUM, 5000, 8);
}

// ---------------------------------------------------------------------------
// Globals
// ---------------------------------------------------------------------------
static httpd_handle_t gControlServer = nullptr;
static httpd_handle_t gStreamServer  = nullptr;

static Servo            panServo;
static volatile int     gPanDegrees      = kPanDefault;
static volatile int     gSweepDir        = 1;
static volatile bool    gSweepHoldActive = false;
static volatile uint32_t gSweepHoldStartMs = 0;
static uint32_t          gLastSweepStepMs  = 0;
static uint32_t          gLastWifiRetryMs  = 0;

// ---------------------------------------------------------------------------
// Rolling-average FPS filter (from reference — used in stream handler)
// ---------------------------------------------------------------------------
typedef struct {
    size_t size;
    size_t index;
    size_t count;
    int    sum;
    int*   values;
} ra_filter_t;

static ra_filter_t sRaFilter;

static ra_filter_t* raFilterInit(ra_filter_t* f, size_t n) {
    memset(f, 0, sizeof(*f));
    f->values = (int*)malloc(n * sizeof(int));
    if (!f->values) return nullptr;
    memset(f->values, 0, n * sizeof(int));
    f->size = n;
    return f;
}

static int raFilterRun(ra_filter_t* f, int val) {
    if (!f->values) return val;
    f->sum -= f->values[f->index];
    f->values[f->index] = val;
    f->sum += val;
    f->index = (f->index + 1) % f->size;
    if (f->count < f->size) f->count++;
    return f->sum / (int)f->count;
}

// ---------------------------------------------------------------------------
// Camera initialisation (reference pattern with PSRAM detection)
// ---------------------------------------------------------------------------
static bool initCamera() {
    camera_config_t cfg = {};
    cfg.ledc_channel  = LEDC_CHANNEL_0;
    cfg.ledc_timer    = LEDC_TIMER_0;
    cfg.pin_d0        = Y2_GPIO_NUM;
    cfg.pin_d1        = Y3_GPIO_NUM;
    cfg.pin_d2        = Y4_GPIO_NUM;
    cfg.pin_d3        = Y5_GPIO_NUM;
    cfg.pin_d4        = Y6_GPIO_NUM;
    cfg.pin_d5        = Y7_GPIO_NUM;
    cfg.pin_d6        = Y8_GPIO_NUM;
    cfg.pin_d7        = Y9_GPIO_NUM;
    cfg.pin_xclk      = XCLK_GPIO_NUM;
    cfg.pin_pclk      = PCLK_GPIO_NUM;
    cfg.pin_vsync     = VSYNC_GPIO_NUM;
    cfg.pin_href      = HREF_GPIO_NUM;
    cfg.pin_sccb_sda  = SIOD_GPIO_NUM;
    cfg.pin_sccb_scl  = SIOC_GPIO_NUM;
    cfg.pin_pwdn      = PWDN_GPIO_NUM;
    cfg.pin_reset     = RESET_GPIO_NUM;
    cfg.xclk_freq_hz  = 20000000;
    cfg.pixel_format  = PIXFORMAT_JPEG;
    // Defaults — overridden by PSRAM branch below
    cfg.frame_size    = FRAMESIZE_UXGA;
    cfg.jpeg_quality  = 12;
    cfg.fb_count      = 1;
    cfg.fb_location   = CAMERA_FB_IN_PSRAM;
    cfg.grab_mode     = CAMERA_GRAB_WHEN_EMPTY;

    if (psramFound()) {
        // PSRAM: larger pre-allocated frame buffer, double-buffer for lower
        // latency, GRAB_LATEST discards stale frames during streaming.
        cfg.jpeg_quality = 10;
        cfg.fb_count     = 2;
        cfg.grab_mode    = CAMERA_GRAB_LATEST;
    } else {
        // No PSRAM: limit frame size and store in DRAM
        cfg.frame_size  = FRAMESIZE_SVGA;
        cfg.fb_location = CAMERA_FB_IN_DRAM;
    }

    const esp_err_t err = esp_camera_init(&cfg);
    if (err != ESP_OK) {
        Serial.printf("[cam] init failed: 0x%x\n", err);
        return false;
    }

    sensor_t* s = esp_camera_sensor_get();
    if (s) {
        // OV3660 ships flipped and over-saturated
        if (s->id.PID == OV3660_PID) {
            s->set_vflip(s, 1);
            s->set_brightness(s, 1);
            s->set_saturation(s, -2);
        }
        // Drop to QVGA initially for higher frame rate, user can increase via /control
        s->set_framesize(s, FRAMESIZE_QVGA);
        // OV2640 (AI Thinker) — slight brightness boost, mild colour correction
        if (s->id.PID == OV2640_PID) {
            s->set_vflip(s, 1);
            s->set_brightness(s, 1);
            s->set_saturation(s, -1);
        }
    }

    Serial.printf("[cam] init OK  psram=%s\n", psramFound() ? "yes" : "no");
    return true;
}

// ---------------------------------------------------------------------------
// BMP snapshot handler (from reference — useful for clients that can't do JPEG)
// ---------------------------------------------------------------------------
static esp_err_t bmpHandler(httpd_req_t* req) {
    const int64_t t0 = esp_timer_get_time();
    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) { httpd_resp_send_500(req); return ESP_FAIL; }

    httpd_resp_set_type(req, "image/x-windows-bmp");
    httpd_resp_set_hdr(req, "Content-Disposition", "inline; filename=capture.bmp");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    char ts[32];
    snprintf(ts, sizeof(ts), "%lld.%06ld",
             (long long)fb->timestamp.tv_sec, (long)fb->timestamp.tv_usec);
    httpd_resp_set_hdr(req, "X-Timestamp", ts);

    uint8_t* buf = nullptr;
    size_t   len = 0;
    const bool ok = frame2bmp(fb, &buf, &len);
    esp_camera_fb_return(fb);
    if (!ok) { httpd_resp_send_500(req); return ESP_FAIL; }

    const esp_err_t res = httpd_resp_send(req, (const char*)buf, (ssize_t)len);
    free(buf);
    Serial.printf("[bmp] %uB %lldms\n", (unsigned)len, (esp_timer_get_time() - t0) / 1000);
    return res;
}

// ---------------------------------------------------------------------------
// JPEG capture handler (reference capture_handler + LED flash)
// Registered at both /capture and /snapshot for backwards compatibility.
// ---------------------------------------------------------------------------
typedef struct { httpd_req_t* req; size_t len; } jpg_chunk_t;

static size_t jpgChunkCb(void* arg, size_t index, const void* data, size_t len) {
    jpg_chunk_t* j = (jpg_chunk_t*)arg;
    if (!index) j->len = 0;
    if (httpd_resp_send_chunk(j->req, (const char*)data, len) != ESP_OK) return 0;
    j->len += len;
    return len;
}

static esp_err_t captureHandler(httpd_req_t* req) {
    const int64_t t0 = esp_timer_get_time();

    // Turn on LED ~150 ms before capture so it appears in the frame
    enableLed(true);
    vTaskDelay(pdMS_TO_TICKS(150));
    camera_fb_t* fb = esp_camera_fb_get();
    enableLed(false);

    if (!fb) { httpd_resp_send_500(req); return ESP_FAIL; }

    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Content-Disposition", "inline; filename=capture.jpg");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    char ts[32];
    snprintf(ts, sizeof(ts), "%lld.%06ld",
             (long long)fb->timestamp.tv_sec, (long)fb->timestamp.tv_usec);
    httpd_resp_set_hdr(req, "X-Timestamp", ts);

    esp_err_t res  = ESP_OK;
    size_t    fb_len = 0;
    if (fb->format == PIXFORMAT_JPEG) {
        fb_len = fb->len;
        res    = httpd_resp_send(req, (const char*)fb->buf, (ssize_t)fb->len);
    } else {
        jpg_chunk_t jchunk = {req, 0};
        res    = frame2jpg_cb(fb, 80, jpgChunkCb, &jchunk) ? ESP_OK : ESP_FAIL;
        fb_len = jchunk.len;
        httpd_resp_send_chunk(req, nullptr, 0);
    }
    esp_camera_fb_return(fb);
    Serial.printf("[capture] %uB %lldms\n", (unsigned)fb_len,
                  (esp_timer_get_time() - t0) / 1000);
    return res;
}

// ---------------------------------------------------------------------------
// MJPEG stream handler (reference stream_handler: timestamps + FPS filter + LED)
// ---------------------------------------------------------------------------
static esp_err_t streamHandler(httpd_req_t* req) {
    camera_fb_t*   fb      = nullptr;
    struct timeval ts      = {};
    esp_err_t      res     = ESP_OK;
    size_t         jpgLen  = 0;
    uint8_t*       jpgBuf  = nullptr;
    char           partBuf[128];

    static int64_t lastFrame = 0;
    if (!lastFrame) lastFrame = esp_timer_get_time();

    res = httpd_resp_set_type(req, kStreamContentType);
    if (res != ESP_OK) return res;
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control",
                       "no-store, no-cache, must-revalidate, pre-check=0, post-check=0, max-age=0");
    httpd_resp_set_hdr(req, "Pragma",      "no-cache");
    httpd_resp_set_hdr(req, "X-Framerate", "60");

    sStreaming = true;
    enableLed(true);
    Serial.println("[stream] client connected");

    while (res == ESP_OK) {
        fb = esp_camera_fb_get();
        if (!fb) {
            Serial.println("[stream] capture failed");
            res = ESP_FAIL;
            break;
        }
        ts.tv_sec  = fb->timestamp.tv_sec;
        ts.tv_usec = fb->timestamp.tv_usec;

        if (fb->format != PIXFORMAT_JPEG) {
            const bool ok = frame2jpg(fb, 80, &jpgBuf, &jpgLen);
            esp_camera_fb_return(fb);
            fb = nullptr;
            if (!ok) { res = ESP_FAIL; break; }
        } else {
            jpgLen = fb->len;
            jpgBuf = fb->buf;
        }

        if (res == ESP_OK)
            res = httpd_resp_send_chunk(req, kStreamBoundary, strlen(kStreamBoundary));
        if (res == ESP_OK) {
            const size_t hlen = snprintf(partBuf, sizeof(partBuf), kStreamPart,
                                         (unsigned)jpgLen,
                                         (int)ts.tv_sec, (int)ts.tv_usec);
            res = httpd_resp_send_chunk(req, partBuf, (ssize_t)hlen);
        }
        if (res == ESP_OK)
            res = httpd_resp_send_chunk(req, (const char*)jpgBuf, (ssize_t)jpgLen);

        if (fb)          { esp_camera_fb_return(fb); fb = nullptr; }
        else if (jpgBuf) { free(jpgBuf); }
        jpgBuf = nullptr;

        if (res != ESP_OK) { Serial.println("[stream] send failed"); break; }

        const int64_t now  = esp_timer_get_time();
        const int64_t ms   = (now - lastFrame) / 1000;
        lastFrame          = now;
        const int avg      = raFilterRun(&sRaFilter, (int)ms);
        if (avg > 0)
            Serial.printf("[stream] %uB %lldms %.1ffps avg %.1ffps\n",
                          (unsigned)jpgLen, ms, 1000.0f / ms, 1000.0f / avg);
    }

    sStreaming = false;
    enableLed(false);
    Serial.println("[stream] client disconnected");
    httpd_resp_send_chunk(req, nullptr, 0);
    return res;
}

// ---------------------------------------------------------------------------
// Combined control handler
//   GET /control?pan=<0-180>           → servo pan  (PortalManager-compatible)
//   GET /control?var=<name>&val=<int>  → camera sensor parameter (reference API)
// ---------------------------------------------------------------------------
static void applyPan(int deg);  // forward declaration

static esp_err_t controlHandler(httpd_req_t* req) {
    char query[128] = {};
    httpd_req_get_url_query_str(req, query, sizeof(query));

    // ── Servo pan (project-specific) ─────────────────────────────────────
    char panStr[16] = {};
    if (httpd_query_key_value(query, "pan", panStr, sizeof(panStr)) == ESP_OK) {
        applyPan(atoi(panStr));
        gSweepHoldStartMs = millis();
        gSweepHoldActive  = true;
        Serial.printf("[servo] cmd %d° hold %lus then sweep\n",
                      (int)gPanDegrees, kSweepHoldMs / 1000UL);
        char buf[64];
        snprintf(buf, sizeof(buf), "{\"ok\":true,\"pan\":%d}", (int)gPanDegrees);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
        return httpd_resp_sendstr(req, buf);
    }

    // ── Camera sensor parameters (reference cmd_handler) ─────────────────
    char variable[32] = {};
    char value[32]    = {};
    if (httpd_query_key_value(query, "var", variable, sizeof(variable)) != ESP_OK ||
        httpd_query_key_value(query, "val", value,    sizeof(value))    != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                            "expected ?pan=<deg>  OR  ?var=<name>&val=<int>");
        return ESP_FAIL;
    }

    const int val = atoi(value);
    sensor_t* s   = esp_camera_sensor_get();
    int       rc  = 0;

    if      (!strcmp(variable, "framesize"))      { if (s->pixformat == PIXFORMAT_JPEG)
                                                        rc = s->set_framesize(s, (framesize_t)val); }
    else if (!strcmp(variable, "quality"))        rc = s->set_quality(s, val);
    else if (!strcmp(variable, "contrast"))       rc = s->set_contrast(s, val);
    else if (!strcmp(variable, "brightness"))     rc = s->set_brightness(s, val);
    else if (!strcmp(variable, "saturation"))     rc = s->set_saturation(s, val);
    else if (!strcmp(variable, "gainceiling"))    rc = s->set_gainceiling(s, (gainceiling_t)val);
    else if (!strcmp(variable, "colorbar"))       rc = s->set_colorbar(s, val);
    else if (!strcmp(variable, "awb"))            rc = s->set_whitebal(s, val);
    else if (!strcmp(variable, "agc"))            rc = s->set_gain_ctrl(s, val);
    else if (!strcmp(variable, "aec"))            rc = s->set_exposure_ctrl(s, val);
    else if (!strcmp(variable, "hmirror"))        rc = s->set_hmirror(s, val);
    else if (!strcmp(variable, "vflip"))          rc = s->set_vflip(s, val);
    else if (!strcmp(variable, "awb_gain"))       rc = s->set_awb_gain(s, val);
    else if (!strcmp(variable, "agc_gain"))       rc = s->set_agc_gain(s, val);
    else if (!strcmp(variable, "aec_value"))      rc = s->set_aec_value(s, val);
    else if (!strcmp(variable, "aec2"))           rc = s->set_aec2(s, val);
    else if (!strcmp(variable, "dcw"))            rc = s->set_dcw(s, val);
    else if (!strcmp(variable, "bpc"))            rc = s->set_bpc(s, val);
    else if (!strcmp(variable, "wpc"))            rc = s->set_wpc(s, val);
    else if (!strcmp(variable, "raw_gma"))        rc = s->set_raw_gma(s, val);
    else if (!strcmp(variable, "lenc"))           rc = s->set_lenc(s, val);
    else if (!strcmp(variable, "special_effect")) rc = s->set_special_effect(s, val);
    else if (!strcmp(variable, "wb_mode"))        rc = s->set_wb_mode(s, val);
    else if (!strcmp(variable, "ae_level"))       rc = s->set_ae_level(s, val);
    else if (!strcmp(variable, "led_intensity"))  {
        sLedDuty = constrain(val, 0, CONFIG_LED_MAX_INTENSITY);
        if (sStreaming) enableLed(true);
    }
    else {
        Serial.printf("[cam] unknown var: %s\n", variable);
        rc = -1;
    }

    if (rc < 0) return httpd_resp_send_500(req);
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, nullptr, 0);
}

// ---------------------------------------------------------------------------
// Status handler — full sensor state (reference) + project pan/stream fields
// PortalManager parses "pan" and "stream" from this response.
// ---------------------------------------------------------------------------
static esp_err_t statusHandler(httpd_req_t* req) {
    static char json[1280];
    sensor_t* s = esp_camera_sensor_get();
    char* p = json;
    *p++ = '{';

    // Sensor register values — OV5640/OV3660 (from reference)
    if (s->id.PID == OV5640_PID || s->id.PID == OV3660_PID) {
        for (int reg = 0x3400; reg < 0x3406; reg += 2)
            p += sprintf(p, "\"0x%x\":%u,", reg, s->get_reg(s, reg, 0xFFF));
        p += sprintf(p, "\"0x%x\":%u,", 0x3406, s->get_reg(s, 0x3406, 0xFF));
        p += sprintf(p, "\"0x%x\":%u,", 0x3500, s->get_reg(s, 0x3500, 0xFFFF0));
        p += sprintf(p, "\"0x%x\":%u,", 0x3503, s->get_reg(s, 0x3503, 0xFF));
        p += sprintf(p, "\"0x%x\":%u,", 0x350a, s->get_reg(s, 0x350a, 0x3FF));
        p += sprintf(p, "\"0x%x\":%u,", 0x350c, s->get_reg(s, 0x350c, 0xFFFF));
        for (int reg = 0x5480; reg <= 0x5490; reg++)
            p += sprintf(p, "\"0x%x\":%u,", reg, s->get_reg(s, reg, 0xFF));
        for (int reg = 0x5380; reg <= 0x538b; reg++)
            p += sprintf(p, "\"0x%x\":%u,", reg, s->get_reg(s, reg, 0xFF));
        for (int reg = 0x5580; reg < 0x558a; reg++)
            p += sprintf(p, "\"0x%x\":%u,", reg, s->get_reg(s, reg, 0xFF));
        p += sprintf(p, "\"0x%x\":%u,", 0x558a, s->get_reg(s, 0x558a, 0x1FF));
    } else if (s->id.PID == OV2640_PID) {
        // OV2640 (AI Thinker) — three key registers
        p += sprintf(p, "\"0x%x\":%u,", 0xd3,  s->get_reg(s, 0xd3,  0xFF));
        p += sprintf(p, "\"0x%x\":%u,", 0x111, s->get_reg(s, 0x111, 0xFF));
        p += sprintf(p, "\"0x%x\":%u,", 0x132, s->get_reg(s, 0x132, 0xFF));
    }

    // Standard sensor status fields (reference)
    p += sprintf(p, "\"xclk\":%u,",           s->xclk_freq_hz / 1000000);
    p += sprintf(p, "\"pixformat\":%u,",       s->pixformat);
    p += sprintf(p, "\"framesize\":%u,",       s->status.framesize);
    p += sprintf(p, "\"quality\":%u,",         s->status.quality);
    p += sprintf(p, "\"brightness\":%d,",      s->status.brightness);
    p += sprintf(p, "\"contrast\":%d,",        s->status.contrast);
    p += sprintf(p, "\"saturation\":%d,",      s->status.saturation);
    p += sprintf(p, "\"sharpness\":%d,",       s->status.sharpness);
    p += sprintf(p, "\"special_effect\":%u,",  s->status.special_effect);
    p += sprintf(p, "\"wb_mode\":%u,",         s->status.wb_mode);
    p += sprintf(p, "\"awb\":%u,",             s->status.awb);
    p += sprintf(p, "\"awb_gain\":%u,",        s->status.awb_gain);
    p += sprintf(p, "\"aec\":%u,",             s->status.aec);
    p += sprintf(p, "\"aec2\":%u,",            s->status.aec2);
    p += sprintf(p, "\"ae_level\":%d,",        s->status.ae_level);
    p += sprintf(p, "\"aec_value\":%u,",       s->status.aec_value);
    p += sprintf(p, "\"agc\":%u,",             s->status.agc);
    p += sprintf(p, "\"agc_gain\":%u,",        s->status.agc_gain);
    p += sprintf(p, "\"gainceiling\":%u,",     s->status.gainceiling);
    p += sprintf(p, "\"bpc\":%u,",             s->status.bpc);
    p += sprintf(p, "\"wpc\":%u,",             s->status.wpc);
    p += sprintf(p, "\"raw_gma\":%u,",         s->status.raw_gma);
    p += sprintf(p, "\"lenc\":%u,",            s->status.lenc);
    p += sprintf(p, "\"hmirror\":%u,",         s->status.hmirror);
    p += sprintf(p, "\"vflip\":%u,",           s->status.vflip);
    p += sprintf(p, "\"dcw\":%u,",             s->status.dcw);
    p += sprintf(p, "\"colorbar\":%u,",        s->status.colorbar);
    p += sprintf(p, "\"led_intensity\":%d,",   sLedDuty);

    // Project-specific fields — PortalManager expects "pan" and "stream"
    char ip[20];
    WiFi.localIP().toString().toCharArray(ip, sizeof(ip));
    p += sprintf(p, "\"ok\":true,");
    p += sprintf(p, "\"pan\":%d,",         (int)gPanDegrees);
    p += sprintf(p, "\"holdActive\":%s,",  gSweepHoldActive ? "true" : "false");
    p += sprintf(p, "\"stream\":\"http://%s:%u/stream\",", ip, kStreamPort);
    p += sprintf(p, "\"wifi\":\"%s\",",    WiFi.status() == WL_CONNECTED ? "up" : "down");
    p += sprintf(p, "\"ip\":\"%s\"",       ip);
    *p++ = '}';
    *p   = '\0';

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_sendstr(req, json);
}

// ---------------------------------------------------------------------------
// Root + health handlers
// ---------------------------------------------------------------------------
static esp_err_t rootHandler(httpd_req_t* req) {
    char ip[20];
    WiFi.localIP().toString().toCharArray(ip, sizeof(ip));
    char buf[320];
    snprintf(buf, sizeof(buf),
             "ESP32-CAM surveillance node\n"
             "IP      : %s\n"
             "Stream  : http://%s:%u/stream\n"
             "Capture : http://%s/capture\n"
             "BMP     : http://%s/bmp\n"
             "Status  : http://%s/status\n"
             "Control : GET /control?pan=<0-180>\n"
             "          GET /control?var=<name>&val=<int>\n",
             ip, ip, kStreamPort, ip, ip, ip);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, buf);
}

static esp_err_t healthHandler(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, "OK");
}

// ---------------------------------------------------------------------------
// Servo + sweep
// ---------------------------------------------------------------------------
static void applyPan(int deg) {
    gPanDegrees = constrain(deg, kPanMin, kPanMax);
    panServo.write(gPanDegrees);
}

static void initServo() {
    ESP32PWM::allocateTimer(1);
    panServo.setPeriodHertz(50);
    panServo.attach(kServoPin, 500, 2400);
    applyPan(kPanDefault);
    gLastSweepStepMs = millis();
    Serial.printf("[servo] attached pin=%d default=%d\n", kServoPin, kPanDefault);
}

static void updateSweep() {
    if (gSweepHoldActive) {
        if ((millis() - gSweepHoldStartMs) < kSweepHoldMs) return;
        gSweepHoldActive = false;
        Serial.println("[servo] hold expired — resuming sweep");
    }
    const uint32_t now = millis();
    if ((now - gLastSweepStepMs) < kSweepStepMs) return;
    gLastSweepStepMs = now;

    int next = gPanDegrees + gSweepDir;
    if      (next >= kPanMax) { next = kPanMax; gSweepDir = -1; }
    else if (next <= kPanMin) { next = kPanMin; gSweepDir =  1; }
    gPanDegrees = next;
    panServo.write(next);
}

// ---------------------------------------------------------------------------
// HTTP server startup
// ---------------------------------------------------------------------------
static void startServers() {
    raFilterInit(&sRaFilter, 20);

    // Control server — port 80
    {
        httpd_config_t cfg   = HTTPD_DEFAULT_CONFIG();
        cfg.server_port      = kControlPort;
        cfg.ctrl_port        = 32768;
        cfg.max_open_sockets = 5;
        cfg.max_uri_handlers = 10;
        if (httpd_start(&gControlServer, &cfg) == ESP_OK) {
            const httpd_uri_t routes[] = {
                {"/",         HTTP_GET, rootHandler,    nullptr},
                {"/status",   HTTP_GET, statusHandler,  nullptr},
                {"/control",  HTTP_GET, controlHandler, nullptr},
                {"/capture",  HTTP_GET, captureHandler, nullptr},
                {"/snapshot", HTTP_GET, captureHandler, nullptr},  // alias
                {"/bmp",      HTTP_GET, bmpHandler,     nullptr},
                {"/health",   HTTP_GET, healthHandler,  nullptr},
            };
            for (const auto& r : routes)
                httpd_register_uri_handler(gControlServer, &r);
            Serial.printf("[http] control on :%u\n", kControlPort);
        } else {
            Serial.println("[http] control server FAILED");
        }
    }

    // Stream server — port 81 (separate httpd instance keeps stream from
    // blocking control requests)
    {
        httpd_config_t cfg   = HTTPD_DEFAULT_CONFIG();
        cfg.server_port      = kStreamPort;
        cfg.ctrl_port        = 32769;
        cfg.max_open_sockets = 4;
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
static void connectWifi() {
    gLastWifiRetryMs = millis();
    Serial.printf("[wifi] joining %s ...\n", kSsid);

    // Full mode cycle ensures clean state on first connect
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    delay(300);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.persistent(false);
    WiFi.setAutoReconnect(false);
    delay(150);

    // Static IP — must be set after mode(STA) and before begin()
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
        Serial.printf("[wifi] connected ip=%s\n", WiFi.localIP().toString().c_str());
        if (WiFi.localIP() != ip)
            Serial.printf("[wifi] WARN expected %s got %s\n",
                          ip.toString().c_str(), WiFi.localIP().toString().c_str());
    } else {
        Serial.println("[wifi] failed — will retry");
    }
}

static void maintainWifi() {
    if (WiFi.status() == WL_CONNECTED) return;
    if ((millis() - gLastWifiRetryMs) < kWifiRetryMs) return;
    gLastWifiRetryMs = millis();
    Serial.println("[wifi] link lost — reconnecting (servers preserved)");

    // Do NOT cycle through WIFI_OFF — that invalidates the lwIP netif and
    // destroys the httpd socket bindings on ports 80 and 81.
    WiFi.disconnect(false, false);
    delay(200);
    const IPAddress ip(192, 168, 4, 2);
    const IPAddress gw(192, 168, 4, 1);
    const IPAddress sn(255, 255, 255, 0);
    WiFi.config(ip, gw, sn, gw);
    WiFi.begin(kSsid, kPassword);

    const uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && (millis() - t0) < kWifiTimeoutMs) {
        delay(500);
        Serial.print(".");
    }
    Serial.println();

    if (WiFi.status() == WL_CONNECTED)
        Serial.printf("[wifi] reconnected ip=%s\n", WiFi.localIP().toString().c_str());
    else
        Serial.println("[wifi] reconnect failed — will retry");
}

// ---------------------------------------------------------------------------
// Entry points
// ---------------------------------------------------------------------------
void setup() {
    // Disable brownout detector — AI Thinker has a weak 3.3 V regulator that
    // can dip during WiFi Tx bursts and trigger spurious resets.
    WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);

    Serial.begin(115200);
    delay(500);
    Serial.println("\n[boot] ESP32-CAM surveillance node");

    setupLedFlash();
    initServo();

    if (!initCamera()) {
        Serial.println("[boot] camera failed — restarting in 3 s");
        delay(3000);
        ESP.restart();
    }

    connectWifi();
    startServers();

    char ip[20];
    WiFi.localIP().toString().toCharArray(ip, sizeof(ip));
    Serial.printf("[ready] stream=http://%s:%u/stream  status=http://%s/status\n",
                  ip, kStreamPort, ip);
}

void loop() {
    maintainWifi();
    updateSweep();
    delay(10);
}
