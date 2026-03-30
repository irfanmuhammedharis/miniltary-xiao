#include "PortalManager.hpp"

#include <HTTPClient.h>
#include <WiFi.h>

namespace {

int findJsonNumberValue(const String& payload, const char* key) {
  const String marker = String("\"") + key + "\":";
  const int start = payload.indexOf(marker);
  if (start < 0) {
    return -1;
  }

  return payload.substring(start + marker.length()).toInt();
}

bool extractJsonStringValue(const String& payload, const char* key, char* output,
                            const size_t outputLength) {
  if (output == nullptr || outputLength == 0U) {
    return false;
  }

  const String marker = String("\"") + key + "\":\"";
  const int start = payload.indexOf(marker);
  if (start < 0) {
    return false;
  }

  const int valueStart = start + marker.length();
  const int valueEnd = payload.indexOf('"', valueStart);
  if (valueEnd < 0) {
    return false;
  }

  strlcpy(output, payload.substring(valueStart, valueEnd).c_str(), outputLength);
  return true;
}

const char kPortalPage[] PROGMEM = R"html(
<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>XAIO Surveillance Portal</title>
  <style>
    :root {
      --ink: #f4efe6;
      --panel: rgba(16, 21, 29, 0.78);
      --panel-strong: rgba(10, 14, 20, 0.92);
      --line: rgba(255, 255, 255, 0.08);
      --accent: #f7a94b;
      --accent-soft: #ffd8a0;
      --danger: #ff6d67;
      --ok: #8dd4a8;
      --muted: #9fb0c2;
      --glow: 0 24px 48px rgba(0, 0, 0, 0.28);
    }

    * { box-sizing: border-box; }

    body {
      margin: 0;
      min-height: 100vh;
      color: var(--ink);
      font-family: "Trebuchet MS", "Segoe UI", sans-serif;
      background:
        radial-gradient(circle at top left, rgba(247, 169, 75, 0.26), transparent 35%),
        radial-gradient(circle at top right, rgba(90, 160, 255, 0.16), transparent 30%),
        linear-gradient(160deg, #11161d 0%, #17212b 48%, #0d1117 100%);
    }

    .shell {
      width: min(1180px, calc(100% - 32px));
      margin: 0 auto;
      padding: 24px 0 40px;
    }

    .hero {
      display: grid;
      gap: 18px;
      padding: 24px;
      border: 1px solid var(--line);
      border-radius: 28px;
      background:
        linear-gradient(135deg, rgba(255,255,255,0.08), rgba(255,255,255,0.02)),
        rgba(10, 14, 20, 0.74);
      box-shadow: var(--glow);
      backdrop-filter: blur(16px);
    }

    .eyebrow {
      letter-spacing: 0.22em;
      text-transform: uppercase;
      color: var(--accent-soft);
      font-size: 11px;
    }

    .titlebar {
      display: flex;
      flex-wrap: wrap;
      justify-content: space-between;
      align-items: center;
      gap: 14px;
    }

    h1 {
      margin: 0;
      font-size: clamp(30px, 4vw, 52px);
      line-height: 0.95;
      letter-spacing: -0.04em;
      max-width: 12ch;
    }

    .subtitle {
      margin: 0;
      color: var(--muted);
      max-width: 60ch;
      line-height: 1.5;
    }

    .pillrow, .statgrid, .actionrow, .controlrow, .telemetry {
      display: grid;
      gap: 14px;
    }

    .pillrow { grid-template-columns: repeat(auto-fit, minmax(160px, 1fr)); }
    .statgrid { grid-template-columns: repeat(auto-fit, minmax(180px, 1fr)); }
    .actionrow { grid-template-columns: repeat(auto-fit, minmax(140px, 1fr)); }
    .controlrow { grid-template-columns: 1.15fr 0.85fr; align-items: start; }
    .telemetry { grid-template-columns: repeat(auto-fit, minmax(220px, 1fr)); }

    .card, .metric, .panel {
      border: 1px solid var(--line);
      background: var(--panel);
      border-radius: 22px;
      box-shadow: var(--glow);
      overflow: hidden;
    }

    .metric, .panel, .card { padding: 18px; }

    .metric-label {
      color: var(--muted);
      font-size: 12px;
      text-transform: uppercase;
      letter-spacing: 0.18em;
    }

    .metric-value {
      margin-top: 10px;
      font-size: clamp(24px, 3vw, 38px);
      font-weight: 700;
      letter-spacing: -0.03em;
    }

    .metric-sub {
      margin-top: 8px;
      color: var(--muted);
      font-size: 14px;
    }

    .status-pill {
      display: flex;
      align-items: center;
      justify-content: space-between;
      gap: 10px;
      padding: 14px 16px;
      border-radius: 18px;
      border: 1px solid var(--line);
      background: rgba(255,255,255,0.04);
      font-size: 14px;
    }

    .dot {
      width: 11px;
      height: 11px;
      border-radius: 999px;
      background: var(--muted);
      box-shadow: 0 0 18px rgba(255,255,255,0.18);
    }

    .dot.ok { background: var(--ok); box-shadow: 0 0 18px rgba(141,212,168,0.5); }
    .dot.warn { background: var(--accent); box-shadow: 0 0 18px rgba(247,169,75,0.5); }
    .dot.danger { background: var(--danger); box-shadow: 0 0 18px rgba(255,109,103,0.48); }

    button {
      width: 100%;
      padding: 14px 16px;
      border: 0;
      border-radius: 18px;
      cursor: pointer;
      font: inherit;
      font-weight: 700;
      color: #11161d;
      background: linear-gradient(135deg, var(--accent) 0%, #ffd899 100%);
      transition: transform 140ms ease, filter 140ms ease;
    }

    button:hover { transform: translateY(-1px); filter: brightness(1.05); }
    button.danger { background: linear-gradient(135deg, var(--danger) 0%, #ffb1aa 100%); }
    button.ghost {
      color: var(--ink);
      border: 1px solid var(--line);
      background: rgba(255,255,255,0.05);
    }

    .camera-shell {
      position: relative;
      min-height: 360px;
      border-radius: 22px;
      overflow: hidden;
      border: 1px solid var(--line);
      background: linear-gradient(160deg, rgba(255,255,255,0.05), rgba(0,0,0,0.26));
    }

    .camera-feed {
      display: block;
      width: 100%;
      min-height: 360px;
      object-fit: cover;
      background: #090d12;
    }

    .camera-overlay {
      position: absolute;
      inset: auto 14px 14px 14px;
      display: flex;
      justify-content: space-between;
      align-items: center;
      gap: 10px;
      padding: 10px 12px;
      border-radius: 16px;
      background: rgba(4, 8, 12, 0.72);
      backdrop-filter: blur(10px);
      font-size: 14px;
    }

    .range-wrap {
      display: grid;
      gap: 12px;
    }

    input[type="range"] {
      width: 100%;
      accent-color: var(--accent);
    }

    .mini-meta {
      display: flex;
      justify-content: space-between;
      gap: 10px;
      color: var(--muted);
      font-size: 13px;
    }

    .footer-note {
      margin-top: 16px;
      color: var(--muted);
      font-size: 13px;
      text-align: center;
    }

    @media (max-width: 900px) {
      .controlrow { grid-template-columns: 1fr; }
      .shell { width: min(100% - 18px, 1180px); padding-top: 16px; }
      .hero { padding: 18px; border-radius: 22px; }
    }
  </style>
</head>
<body>
  <main class="shell">
    <section class="hero">
      <div class="eyebrow">Field monitoring / __DEVICE__</div>
      <div class="titlebar">
        <div>
          <h1>XAIO mission portal</h1>
          <p class="subtitle">
            Local surveillance, pulse oximeter telemetry, and SOS escalation live on one page.
            Join <strong>__SSID__</strong> and open <strong>http://__AP__</strong>.
          </p>
        </div>
      </div>

      <div class="pillrow">
        <div class="status-pill"><span>Portal link</span><span id="portalState">Starting</span></div>
        <div class="status-pill"><span>Camera node</span><span id="cameraState">Checking</span></div>
        <div class="status-pill"><span>Network bridge</span><span id="networkState">Booting</span></div>
        <div class="status-pill"><span>Active SOS</span><span id="alertState">None</span></div>
      </div>

      <div class="telemetry">
        <div class="metric">
          <div class="metric-label">Pulse Rate</div>
          <div class="metric-value"><span id="heartRate">--</span> <span style="font-size:18px;">BPM</span></div>
          <div class="metric-sub" id="sensorMeta">Waiting for sensor</div>
        </div>
        <div class="metric">
          <div class="metric-label">SpO2</div>
          <div class="metric-value"><span id="spo2">--</span> <span style="font-size:18px;">%</span></div>
          <div class="metric-sub">Oxygen saturation</div>
        </div>
        <div class="metric">
          <div class="metric-label">Servo pan</div>
          <div class="metric-value"><span id="panValue">90</span><span style="font-size:18px;">&deg;</span></div>
          <div class="metric-sub" id="cameraMeta">Awaiting camera status</div>
        </div>
      </div>

      <div class="controlrow">
        <div class="card">
          <div class="camera-shell">
            <img id="cameraFeed" class="camera-feed" alt="Camera stream" src="__STREAM__">
            <div class="camera-overlay">
              <span>Live stream</span>
              <span id="streamLabel">__STREAM__</span>
            </div>
          </div>
          <div class="footer-note">If the live image is blank, power the ESP32-CAM node and confirm it joined the XAIO access point.</div>
        </div>

        <div class="panel">
          <div class="metric-label">Servo control</div>
          <div class="range-wrap" style="margin-top:14px;">
            <input id="panSlider" type="range" min="0" max="180" value="90">
            <div class="mini-meta">
              <span>Left sweep</span>
              <span id="sliderEcho">90&deg;</span>
              <span>Right sweep</span>
            </div>
          </div>

          <div class="actionrow" style="margin-top:18px;">
            <button class="ghost" data-pan="45">Scan left</button>
            <button class="ghost" data-pan="90">Center</button>
            <button class="ghost" data-pan="135">Scan right</button>
          </div>

          <div class="metric-label" style="margin-top:26px;">SOS controls</div>
          <div class="actionrow" style="margin-top:14px;">
            <button data-sos="low">Send low SOS</button>
            <button class="danger" data-sos="high">Send high SOS</button>
            <button class="ghost" data-sos="clear">Clear alert</button>
          </div>
        </div>
      </div>

      <div class="statgrid">
        <div class="status-pill"><span>Heap</span><span id="heapValue">--</span></div>
        <div class="status-pill"><span>Alert count</span><span id="alertCount">0</span></div>
        <div class="status-pill"><span>Network messages</span><span id="messageCount">0 / 0</span></div>
        <div class="status-pill"><span>Uptime</span><span id="uptimeValue">0s</span></div>
      </div>
    </section>
  </main>

  <script>
    const ui = {
      heartRate: document.getElementById('heartRate'),
      spo2: document.getElementById('spo2'),
      sensorMeta: document.getElementById('sensorMeta'),
      panValue: document.getElementById('panValue'),
      cameraMeta: document.getElementById('cameraMeta'),
      portalState: document.getElementById('portalState'),
      cameraState: document.getElementById('cameraState'),
      networkState: document.getElementById('networkState'),
      alertState: document.getElementById('alertState'),
      heapValue: document.getElementById('heapValue'),
      alertCount: document.getElementById('alertCount'),
      messageCount: document.getElementById('messageCount'),
      uptimeValue: document.getElementById('uptimeValue'),
      panSlider: document.getElementById('panSlider'),
      sliderEcho: document.getElementById('sliderEcho'),
      cameraFeed: document.getElementById('cameraFeed'),
      streamLabel: document.getElementById('streamLabel')
    };

    async function requestJson(url, options) {
      const response = await fetch(url, options || {});
      return response.json();
    }

    // Prevent the polling interval from overriding the slider while the user
    // is dragging or immediately after a command is sent (camera needs time to
    // confirm the new angle via the status endpoint).
    let isDragging = false;
    let panLockoutUntil = 0;

    async function refreshStatus() {
      try {
        const data = await requestJson('/api/status');
        ui.heartRate.textContent = data.heartRate;
        ui.spo2.textContent = data.spo2;
        ui.sensorMeta.textContent = data.sensorMeta;
        ui.cameraMeta.textContent = data.cameraReachable ? 'Camera online' : 'Camera offline';
        ui.portalState.textContent = data.portalActive ? 'AP live' : 'AP down';
        ui.cameraState.textContent = data.cameraReachable ? 'Reachable' : 'No response';
        ui.networkState.textContent = data.networkState;
        ui.alertState.textContent = data.sosLevel;
        ui.heapValue.textContent = data.heap + ' bytes';
        ui.alertCount.textContent = data.sosSentCount;
        ui.messageCount.textContent = data.messagesTx + ' / ' + data.messagesRx;
        ui.uptimeValue.textContent = Math.floor(data.uptimeMs / 1000) + 's';
        ui.streamLabel.textContent = data.cameraStreamUrl;
        if (ui.cameraFeed.getAttribute('src') !== data.cameraStreamUrl) {
          ui.cameraFeed.setAttribute('src', data.cameraStreamUrl);
        }
        // Only sync slider and pan readout from the camera when the user is
        // not touching the control and no pending command is in flight.
        if (!isDragging && Date.now() > panLockoutUntil) {
          ui.panValue.textContent = data.cameraPan;
          ui.panSlider.value = data.cameraPan;
          ui.sliderEcho.textContent = data.cameraPan + ' deg';
        }
      } catch (error) {
        ui.cameraState.textContent = 'Portal sync error';
      }
    }

    async function sendSos(level) {
      await requestJson('/api/sos?level=' + encodeURIComponent(level), { method: 'POST' });
      refreshStatus();
    }

    async function sendPan(value) {
      const degrees = parseInt(value, 10);
      // Optimistic update: reflect the new angle immediately so the user gets
      // instant feedback without waiting for the camera to confirm.
      ui.panValue.textContent = degrees;
      ui.panSlider.value = degrees;
      ui.sliderEcho.textContent = degrees + ' deg';
      // Lock the slider against status-poll overrides for 2.5 s — enough time
      // for cameraTask to forward the command and the camera to confirm.
      panLockoutUntil = Date.now() + 2500;
      try {
        await requestJson('/api/camera/pan?value=' + encodeURIComponent(degrees), { method: 'POST' });
      } catch (_) { /* command queued even if fetch throws on non-2xx */ }
      refreshStatus();
    }

    // Track whether the user is actively dragging the slider so that the
    // polling interval cannot snap the control to a stale value mid-drag.
    ui.panSlider.addEventListener('pointerdown', () => { isDragging = true; });
    ui.panSlider.addEventListener('pointerup',   () => { isDragging = false; });
    ui.panSlider.addEventListener('pointercancel', () => { isDragging = false; });

    ui.panSlider.addEventListener('input', (event) => {
      ui.sliderEcho.textContent = event.target.value + ' deg';
    });

    ui.panSlider.addEventListener('change', (event) => {
      sendPan(event.target.value);
    });

    document.querySelectorAll('[data-pan]').forEach((button) => {
      button.addEventListener('click', () => sendPan(button.dataset.pan));
    });

    document.querySelectorAll('[data-sos]').forEach((button) => {
      button.addEventListener('click', () => sendSos(button.dataset.sos));
    });

    refreshStatus();
    setInterval(refreshStatus, 1200);
  </script>
</body>
</html>
)html";

}  // namespace

namespace app {

PortalManager::PortalManager() : server_(80) {}

void PortalManager::begin(const char* deviceId, SystemState& systemState,
                          std::function<void(AlertLevel, uint32_t)> alertCallback,
                          std::function<void(uint32_t)> clearAlertCallback) {
  if (stateMutex_ == nullptr) {
    stateMutex_ = xSemaphoreCreateMutex();
  }

  systemState_ = &systemState;
  alertCallback_ = alertCallback;
  clearAlertCallback_ = clearAlertCallback;
  strlcpy(deviceId_, deviceId, sizeof(deviceId_));

  portalState_ = {};
  cameraState_ = {};
  cameraState_.panDegrees = config::kDefaultCameraPanDegrees;
  snprintf(cameraState_.streamUrl, sizeof(cameraState_.streamUrl),
           "http://%s:%u/stream", config::kCameraIpAddress,
           config::kCameraStreamPort);

  configureAccessPoint();
  configureRoutes();
  server_.begin();

  Serial.printf("[portal] ready ssid=%s ip=%s\n", portalState_.ssid,
                portalState_.ipAddress);
}

void PortalManager::tick(const uint32_t nowMs) {
  (void)nowMs;
  server_.handleClient();
}

void PortalManager::serviceCamera(const uint32_t nowMs) {
  uint16_t pendingAngle = config::kDefaultCameraPanDegrees;
  bool commandPending = false;
  if (takeStateLock()) {
    pendingAngle = pendingCameraPanDegrees_;
    commandPending = cameraCommandPending_;
    giveStateLock();
  }

  if (commandPending &&
      (nowMs - lastCameraCommandAttemptMs_) >= config::kCameraCommandRetryMs) {
    lastCameraCommandAttemptMs_ = nowMs;
    if (forwardCameraPan(pendingAngle, nowMs)) {
      if (takeStateLock()) {
        cameraCommandPending_ = false;
        giveStateLock();
      }
      lastCameraPollMs_ = nowMs;
    }
    return;
  }

  if ((nowMs - lastCameraPollMs_) >= config::kCameraPollMs) {
    pollCamera(nowMs);
  }
}

PortalState PortalManager::portalState() const {
  PortalState copy = portalState_;
  if (takeStateLock()) {
    copy = portalState_;
    giveStateLock();
  }
  return copy;
}

CameraState PortalManager::cameraState() const {
  CameraState copy = cameraState_;
  if (takeStateLock()) {
    copy = cameraState_;
    giveStateLock();
  }
  return copy;
}

void PortalManager::configureAccessPoint() {
  WiFi.mode(WIFI_MODE_AP);
  WiFi.setSleep(false);

  const IPAddress apIp(192, 168, 4, 1);
  const IPAddress gateway(192, 168, 4, 1);
  const IPAddress subnet(255, 255, 255, 0);

  WiFi.softAPConfig(apIp, gateway, subnet);
  portalState_.active =
      WiFi.softAP(config::kPortalApSsid, config::kPortalApPassword);
  strlcpy(portalState_.ssid, config::kPortalApSsid, sizeof(portalState_.ssid));
  strlcpy(portalState_.ipAddress, config::kPortalIpAddress,
          sizeof(portalState_.ipAddress));
}

void PortalManager::configureRoutes() {
  server_.on("/", HTTP_GET, [this]() { handleRoot(); });
  server_.on("/api/status", HTTP_GET, [this]() { handleStatus(); });
  server_.on("/api/sos", HTTP_POST, [this]() { handleSos(); });
  server_.on("/api/camera/pan", HTTP_POST, [this]() { handleCameraPan(); });
  server_.onNotFound([this]() { handleNotFound(); });
}

void PortalManager::handleRoot() {
  const PortalState portalSnapshot = portalState();
  const CameraState cameraSnapshot = cameraState();
  String page = FPSTR(kPortalPage);
  page.replace("__DEVICE__", deviceId_);
  page.replace("__STREAM__", cameraSnapshot.streamUrl);
  page.replace("__SSID__", portalSnapshot.ssid);
  page.replace("__AP__", portalSnapshot.ipAddress);
  server_.send(200, "text/html", page);
}

void PortalManager::handleStatus() {
  server_.send(200, "application/json", makeStatusJson());
}

void PortalManager::handleSos() {
  if (!server_.hasArg("level")) {
    server_.send(400, "application/json", "{\"ok\":false,\"error\":\"missing level\"}");
    return;
  }

  const String level = server_.arg("level");
  const uint32_t nowMs = millis();

  if (level == "clear") {
    if (clearAlertCallback_) {
      clearAlertCallback_(nowMs);
    }
  } else if (alertCallback_) {
    alertCallback_(level == "high" ? AlertLevel::High : AlertLevel::Low, nowMs);
  }

  server_.send(200, "application/json", "{\"ok\":true}");
}

void PortalManager::handleCameraPan() {
  if (!server_.hasArg("value")) {
    server_.send(400, "application/json", "{\"ok\":false,\"error\":\"missing value\"}");
    return;
  }

  const int requested = server_.arg("value").toInt();
  const uint16_t angle = static_cast<uint16_t>(
      constrain(requested, static_cast<int>(config::kCameraMinPanDegrees),
                static_cast<int>(config::kCameraMaxPanDegrees)));

  queueCameraPan(angle);

  char payload[96]{};
  snprintf(payload, sizeof(payload),
           "{\"ok\":true,\"queued\":true,\"pan\":%u}",
           static_cast<unsigned int>(angle));
  server_.send(202, "application/json", payload);
}

void PortalManager::handleNotFound() {
  server_.send(404, "application/json", "{\"ok\":false,\"error\":\"not found\"}");
}

void PortalManager::queueCameraPan(const uint16_t angle) {
  if (!takeStateLock()) {
    return;
  }

  pendingCameraPanDegrees_ = angle;
  cameraCommandPending_ = true;
  giveStateLock();
}

bool PortalManager::forwardCameraPan(const uint16_t angle, const uint32_t nowMs) {
  HTTPClient http;
  String url = String("http://") + config::kCameraIpAddress + "/control?pan=" +
               String(angle);

  http.begin(url);
  http.setConnectTimeout(config::kCameraHttpTimeoutMs);
  http.setTimeout(config::kCameraHttpTimeoutMs);
  const int httpCode = http.GET();
  const bool ok = httpCode >= 200 && httpCode < 300;
  if (ok) {
    parseCameraStatus(http.getString(), nowMs);
    if (takeStateLock()) {
      cameraState_.panDegrees = angle;
      cameraState_.commandCount++;
      giveStateLock();
    }
  } else if (takeStateLock()) {
    cameraState_.reachable = false;
    giveStateLock();
  }

  http.end();
  return ok;
}

void PortalManager::pollCamera(const uint32_t nowMs) {
  lastCameraPollMs_ = nowMs;

  HTTPClient http;
  const String url = String("http://") + config::kCameraIpAddress + "/status";
  http.begin(url);
  http.setConnectTimeout(config::kCameraHttpTimeoutMs);
  http.setTimeout(config::kCameraHttpTimeoutMs);
  const int httpCode = http.GET();

  if (httpCode >= 200 && httpCode < 300) {
    parseCameraStatus(http.getString(), nowMs);
  } else if (takeStateLock()) {
    cameraState_.reachable = false;
    giveStateLock();
  }

  http.end();
}

void PortalManager::parseCameraStatus(const String& payload, const uint32_t nowMs) {
  if (!takeStateLock()) {
    return;
  }

  const int parsedPan = findJsonNumberValue(payload, "pan");
  if (parsedPan >= 0) {
    cameraState_.panDegrees = static_cast<uint16_t>(
        constrain(parsedPan, static_cast<int>(config::kCameraMinPanDegrees),
                  static_cast<int>(config::kCameraMaxPanDegrees)));
  }

  extractJsonStringValue(payload, "stream", cameraState_.streamUrl,
                         sizeof(cameraState_.streamUrl));
  cameraState_.reachable = true;
  cameraState_.lastContactMs = nowMs;
  giveStateLock();
}

String PortalManager::makeStatusJson() const {
  SystemSnapshot snapshot{};
  if (systemState_ != nullptr) {
    snapshot = systemState_->snapshot();
  }

  const PortalState portalSnapshot = portalState();
  const CameraState cameraSnapshot = cameraState();
  char payload[768]{};
  snprintf(
      payload, sizeof(payload),
      "{\"deviceId\":\"%s\",\"heartRate\":%u,\"spo2\":%u,"
      "\"sensorMeta\":\"%s\",\"networkState\":\"%s\",\"sosLevel\":\"%s\","
      "\"sosSentCount\":%lu,\"portalActive\":%u,\"portalIp\":\"%s\","
      "\"portalSsid\":\"%s\",\"cameraReachable\":%u,\"cameraPan\":%u,"
      "\"cameraStreamUrl\":\"%s\",\"messagesTx\":%lu,\"messagesRx\":%lu,"
      "\"uptimeMs\":%lu,\"heap\":%lu}",
      snapshot.deviceId,
      static_cast<unsigned int>(snapshot.telemetry.heartRateBpm),
      static_cast<unsigned int>(snapshot.telemetry.spo2Percent),
      snapshot.telemetry.valid
          ? (snapshot.telemetry.simulated ? "Simulation mode" : "Sensor live")
          : "Sensor not ready",
      toString(snapshot.network.state),
      toString(snapshot.alert.activeLevel),
      static_cast<unsigned long>(snapshot.alert.sentCount),
      portalSnapshot.active ? 1U : 0U,
      portalSnapshot.ipAddress,
      portalSnapshot.ssid,
      cameraSnapshot.reachable ? 1U : 0U,
      static_cast<unsigned int>(cameraSnapshot.panDegrees),
      cameraSnapshot.streamUrl,
      static_cast<unsigned long>(snapshot.network.messagesSent),
      static_cast<unsigned long>(snapshot.network.messagesReceived),
      static_cast<unsigned long>(snapshot.diagnostics.uptimeMs),
      static_cast<unsigned long>(snapshot.diagnostics.freeHeapBytes));

  return String(payload);
}

bool PortalManager::takeStateLock() const {
  return stateMutex_ != nullptr &&
         xSemaphoreTake(stateMutex_, pdMS_TO_TICKS(25)) == pdTRUE;
}

void PortalManager::giveStateLock() const {
  if (stateMutex_ != nullptr) {
    xSemaphoreGive(stateMutex_);
  }
}

}  // namespace app
