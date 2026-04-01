#include "PortalManager.hpp"

#include <HTTPClient.h>
#include <WiFi.h>

namespace {

int findJsonNumberValue(const String& payload, const char* key) {
    const String marker = String("\"") + key + "\":";
    const int start = payload.indexOf(marker);
    if (start < 0) return -1;
    return payload.substring(start + marker.length()).toInt();
}

bool extractJsonStringValue(const String& payload, const char* key,
                             char* output, const size_t outputLength) {
    if (output == nullptr || outputLength == 0U) return false;
    const String marker = String("\"") + key + "\":\"";
    const int start = payload.indexOf(marker);
    if (start < 0) return false;
    const int vs = start + marker.length();
    const int ve = payload.indexOf('"', vs);
    if (ve < 0) return false;
    strlcpy(output, payload.substring(vs, ve).c_str(), outputLength);
    return true;
}

// ---------------------------------------------------------------------------
// Portal HTML — "Military Surveillance"
// All command buttons use POST /api/command?index=N (1–9) or index=0 = clear
// ---------------------------------------------------------------------------
const char kPortalPage[] PROGMEM = R"html(
<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>Military Surveillance</title>
  <style>
    :root {
      --bg1: #0b0e12; --bg2: #141920; --bg3: #1c2330;
      --ink: #e8edf2; --muted: #8a9bb0; --line: rgba(255,255,255,0.07);
      --accent: #e8a020; --accent2: #f5c842;
      --ok: #4caf7d; --warn: #e8a020; --danger: #e03c3c;
      --panel: rgba(20,25,32,0.85);
      --glow: 0 8px 32px rgba(0,0,0,0.45);
      --radius: 16px;
    }
    * { box-sizing: border-box; margin: 0; padding: 0; }
    body {
      min-height: 100vh;
      background: radial-gradient(ellipse at top, #1a2540 0%, #0b0e12 60%);
      color: var(--ink);
      font-family: "Segoe UI", system-ui, sans-serif;
      font-size: 14px;
    }
    .shell { width: min(1200px, calc(100% - 24px)); margin: 0 auto; padding: 20px 0 40px; }

    /* ── header ── */
    .header {
      display: flex; flex-wrap: wrap; align-items: center;
      justify-content: space-between; gap: 12px;
      padding: 18px 24px;
      background: var(--panel);
      border: 1px solid var(--line);
      border-radius: var(--radius);
      margin-bottom: 16px;
      backdrop-filter: blur(12px);
    }
    .header-left h1 { font-size: clamp(18px,3vw,28px); letter-spacing:-0.03em; }
    .header-left .eyebrow { font-size:11px; letter-spacing:.18em; text-transform:uppercase; color:var(--accent2); margin-bottom:4px; }
    .device-pill {
      background: rgba(232,160,32,.15); border:1px solid rgba(232,160,32,.35);
      color: var(--accent2); padding:6px 14px; border-radius:99px; font-size:12px; font-weight:600;
    }

    /* ── grid layouts ── */
    .grid2 { display: grid; grid-template-columns: 1fr 1fr; gap: 14px; }
    .grid3 { display: grid; grid-template-columns: repeat(3,1fr); gap: 12px; }
    .grid4 { display: grid; grid-template-columns: repeat(4,1fr); gap: 12px; }
    .col-left  { display: flex; flex-direction: column; gap: 14px; }
    .col-right { display: flex; flex-direction: column; gap: 14px; }
    .main-grid { display: grid; grid-template-columns: 1.4fr 1fr; gap: 14px; margin-bottom: 14px; }

    /* ── cards ── */
    .card {
      background: var(--panel); border: 1px solid var(--line);
      border-radius: var(--radius); padding: 18px;
      box-shadow: var(--glow); backdrop-filter: blur(8px);
    }
    .card-title {
      font-size:11px; text-transform:uppercase; letter-spacing:.18em;
      color: var(--muted); margin-bottom:12px;
    }

    /* ── status pills ── */
    .pills { display: grid; grid-template-columns: repeat(auto-fit,minmax(130px,1fr)); gap:10px; margin-bottom:14px; }
    .pill {
      display:flex; align-items:center; justify-content:space-between;
      padding:10px 14px; border-radius:12px;
      border:1px solid var(--line); background:rgba(255,255,255,.04);
      font-size:13px;
    }
    .dot { width:9px; height:9px; border-radius:50%; background:var(--muted); }
    .dot.ok     { background:var(--ok);     box-shadow:0 0 10px rgba(76,175,125,.5); }
    .dot.warn   { background:var(--warn);   box-shadow:0 0 10px rgba(232,160,32,.5); }
    .dot.danger { background:var(--danger); box-shadow:0 0 10px rgba(224,60,60,.5); }

    /* ── metrics ── */
    .metric-row { display:grid; grid-template-columns:1fr 1fr; gap:12px; margin-bottom:14px; }
    .metric { background:var(--bg3); border:1px solid var(--line); border-radius:12px; padding:14px; }
    .metric-label { font-size:11px; text-transform:uppercase; letter-spacing:.15em; color:var(--muted); }
    .metric-value { font-size:clamp(22px,3vw,34px); font-weight:700; letter-spacing:-.03em; margin-top:6px; }

    /* ── GPS ── */
    .gps-card { margin-bottom:14px; }
    .gps-coords { font-size:20px; font-weight:600; letter-spacing:.02em; margin:8px 0; color:var(--accent2); }
    .gps-meta   { font-size:13px; color:var(--muted); }
    .gps-link   {
      display:inline-block; margin-top:10px; padding:8px 16px;
      border-radius:10px; background:rgba(232,160,32,.18);
      border:1px solid rgba(232,160,32,.35);
      color:var(--accent2); text-decoration:none; font-size:13px; font-weight:600;
    }
    .gps-link:hover { background:rgba(232,160,32,.3); }

    /* ── camera ── */
    .cam-shell {
      position:relative; border-radius:12px; overflow:hidden;
      border:1px solid var(--line); background:#090d12;
      min-height:300px;
    }
    .cam-feed { display:block; width:100%; min-height:300px; object-fit:cover; }
    .cam-overlay {
      position:absolute; bottom:10px; left:10px; right:10px;
      display:flex; justify-content:space-between; align-items:center;
      padding:8px 12px; border-radius:10px;
      background:rgba(4,8,12,.72); backdrop-filter:blur(8px); font-size:12px;
    }

    /* ── servo ── */
    input[type="range"] { width:100%; accent-color:var(--accent); margin:8px 0; }
    .range-meta { display:flex; justify-content:space-between; color:var(--muted); font-size:12px; }

    /* ── buttons ── */
    button {
      width:100%; padding:11px 10px; border:0; border-radius:12px;
      cursor:pointer; font:inherit; font-weight:600; font-size:13px;
      transition:transform 120ms ease, filter 120ms ease;
      color:#0b0e12;
      background:linear-gradient(135deg,var(--accent) 0%,var(--accent2) 100%);
    }
    button:hover { transform:translateY(-1px); filter:brightness(1.08); }
    button.danger { background:linear-gradient(135deg,#e03c3c 0%,#ff8080 100%); }
    button.ok-btn { background:linear-gradient(135deg,var(--ok) 0%,#7dd9a0 100%); }
    button.ghost {
      background:rgba(255,255,255,.07); border:1px solid var(--line);
      color:var(--ink);
    }
    /* ── sos log ── */
    .sos-log { max-height:300px; overflow-y:auto; }
    .sos-entry {
      display:flex; align-items:center; justify-content:space-between;
      gap:12px; padding:10px 12px; border-radius:10px;
      border:1px solid var(--line); background:rgba(255,255,255,.03);
      margin-bottom:8px;
    }
    .sos-entry.urgent { border-color:rgba(224,60,60,.4); background:rgba(224,60,60,.08); }
    .sos-entry .sos-text { flex:1; font-weight:600; font-size:13px; }
    .sos-entry .sos-idx  { color:var(--muted); font-size:11px; min-width:28px; }
    .sos-entry .sos-time { color:var(--muted); font-size:11px; white-space:nowrap; }
    .sos-empty { color:var(--muted); font-size:13px; text-align:center; padding:24px 0; }

    /* ── stats row ── */
    .stats-row { display:grid; grid-template-columns:repeat(auto-fit,minmax(140px,1fr)); gap:10px; }

    /* ── footer ── */
    .footer { text-align:center; color:var(--muted); font-size:12px; margin-top:20px; }

    @media(max-width:860px) {
      .main-grid   { grid-template-columns:1fr; }
      .grid2,.grid3,.grid4 { grid-template-columns:1fr 1fr; }
    }
    @media(max-width:500px) {
      .grid2,.grid3,.grid4,.cmd-grid { grid-template-columns:1fr; }
    }

    /* ── command alert banner ── */
    #cmdAlert {
      display:none; position:fixed; top:0; left:0; right:0; z-index:9999;
      padding:14px 20px;
      background:linear-gradient(135deg,#b71c1c 0%,#e53935 100%);
      color:#fff; font-weight:700; font-size:15px; text-align:center;
      box-shadow:0 4px 24px rgba(183,28,28,0.75);
    }
    @keyframes slideDown { from{transform:translateY(-100%)} to{transform:translateY(0)} }
    .alert-slide { animation:slideDown 0.3s ease forwards; }
    #cmdAlert .alert-dismiss {
      margin-left:18px; background:rgba(255,255,255,0.18);
      color:#fff; border:1px solid rgba(255,255,255,0.4);
      padding:4px 14px; border-radius:8px;
      width:auto; font-size:13px; cursor:pointer;
    }
  </style>
</head>
<body>
<!-- ── command alert banner ── -->
<div id="cmdAlert">
  <span id="cmdAlertText"></span>
  <button class="alert-dismiss" onclick="dismissAlert()">&#x2715; Dismiss</button>
</div>

<main class="shell">

  <!-- ── header ── -->
  <div class="header">
    <div class="header-left">
      <div class="eyebrow">Field Operations System</div>
      <h1>Military Surveillance</h1>
    </div>
    <div class="device-pill" id="devicePill">Unit: __DEVICE__</div>
  </div>

  <!-- ── status pills ── -->
  <div class="pills">
    <div class="pill"><span>Portal</span>   <span id="portalState">—</span></div>
    <div class="pill"><span>Camera</span>   <span id="cameraState">—</span></div>
    <div class="pill"><span>Network</span>  <span id="networkState">—</span></div>
    <div class="pill"><span>Active CMD</span><span id="cmdState">—</span></div>
    <div class="pill"><span>GPS</span>      <span id="gpsState">—</span></div>
  </div>

  <!-- ── vitals + GPS ── -->
  <div class="metric-row">
    <div class="metric">
      <div class="metric-label">Pulse Rate</div>
      <div class="metric-value"><span id="heartRate">--</span> <span style="font-size:16px">BPM</span></div>
      <div style="color:var(--muted);font-size:13px;margin-top:4px" id="sensorMeta">—</div>
    </div>
    <div class="metric">
      <div class="metric-label">SpO₂</div>
      <div class="metric-value"><span id="spo2">--</span> <span style="font-size:16px">%</span></div>
      <div style="color:var(--muted);font-size:13px;margin-top:4px">Oxygen saturation</div>
    </div>
  </div>

  <!-- ── GPS card ── -->
  <div class="card gps-card">
    <div class="card-title">GPS Location — Neo-6M</div>
    <div class="gps-coords" id="gpsCoords">Waiting for fix…</div>
    <div class="gps-meta"  id="gpsMeta">No GPS data received yet</div>
    <a  class="gps-link"  id="gpsLink" href="#" target="_blank" rel="noopener">Open in Maps ↗</a>
  </div>

  <!-- ── main grid: camera + controls ── -->
  <div class="main-grid">
    <!-- camera -->
    <div class="card">
      <div class="card-title">Live Feed</div>
      <div class="cam-shell">
        <img id="cameraFeed" class="cam-feed" alt="Camera stream">
        <div class="cam-overlay">
          <span id="streamMode">—</span>
          <span id="streamLabel" style="color:var(--muted)">__STREAM__</span>
        </div>
      </div>
      <div style="color:var(--muted);font-size:12px;margin-top:10px">
        If blank, confirm camera node joined <strong>__SSID__</strong>.
      </div>
    </div>

    <!-- servo + commands -->
    <div class="col-right">
      <!-- servo -->
      <div class="card">
        <div class="card-title">Servo Pan — Camera</div>
        <input id="panSlider" type="range" min="0" max="180" value="90">
        <div class="range-meta">
          <span>0°</span>
          <span id="sliderEcho" style="color:var(--accent2);font-weight:600">90°</span>
          <span>180°</span>
        </div>
        <div class="grid3" style="margin-top:10px">
          <button class="ghost" data-pan="45">Left</button>
          <button class="ghost" data-pan="90">Centre</button>
          <button class="ghost" data-pan="135">Right</button>
        </div>
      </div>

      <!-- stats -->
      <div class="card">
        <div class="card-title">System Stats</div>
        <div class="stats-row">
          <div class="pill"><span>Uptime</span>  <span id="uptimeVal">—</span></div>
          <div class="pill"><span>Heap</span>    <span id="heapVal">—</span></div>
          <div class="pill"><span>Tx/Rx</span>   <span id="msgVal">—</span></div>
          <div class="pill"><span>CMD sent</span><span id="cmdSentVal">0</span></div>
        </div>
      </div>
    </div>
  </div>

  <!-- ── received sos messages ── -->
  <div class="card">
    <div class="card-title">Received SOS Messages</div>
    <div id="sosLog" class="sos-log">
      <div class="sos-empty">No messages received yet</div>
    </div>
  </div>

  <div class="footer">Military Surveillance System · Unit __DEVICE__ · __AP__</div>
</main>

<script>
const ui = {
  heartRate:    document.getElementById('heartRate'),
  spo2:         document.getElementById('spo2'),
  sensorMeta:   document.getElementById('sensorMeta'),
  portalState:  document.getElementById('portalState'),
  cameraState:  document.getElementById('cameraState'),
  networkState: document.getElementById('networkState'),
  cmdState:     document.getElementById('cmdState'),
  gpsState:     document.getElementById('gpsState'),
  gpsCoords:    document.getElementById('gpsCoords'),
  gpsMeta:      document.getElementById('gpsMeta'),
  gpsLink:      document.getElementById('gpsLink'),
  heapVal:      document.getElementById('heapVal'),
  cmdSentVal:   document.getElementById('cmdSentVal'),
  msgVal:       document.getElementById('msgVal'),
  uptimeVal:    document.getElementById('uptimeVal'),
  panSlider:    document.getElementById('panSlider'),
  sliderEcho:   document.getElementById('sliderEcho'),
  cameraFeed:   document.getElementById('cameraFeed'),
  streamLabel:  document.getElementById('streamLabel'),
  streamMode:   document.getElementById('streamMode'),
};

// ── camera feed setup ──────────────────────────────────────────────────────
// iOS Safari does not support MJPEG in <img> — use JS snapshot polling instead.
const isSafari = /^((?!chrome|android).)*safari/i.test(navigator.userAgent);
let snapshotTimer = null;
let currentStreamUrl = '';
let currentSnapUrl   = '';

function startFeed(streamUrl) {
  const snapUrl = streamUrl.replace(':81/stream', '/snapshot');
  currentStreamUrl = streamUrl;
  currentSnapUrl   = snapUrl;
  if (isSafari) {
    ui.streamMode.textContent = 'Snapshot (Safari)';
    if (!snapshotTimer) {
      snapshotTimer = setInterval(() => {
        ui.cameraFeed.src = snapUrl + '?t=' + Date.now();
      }, 300);
    }
  } else {
    ui.streamMode.textContent = 'MJPEG stream';
    if (ui.cameraFeed.getAttribute('src') !== streamUrl) {
      ui.cameraFeed.src = streamUrl;
    }
    if (snapshotTimer) { clearInterval(snapshotTimer); snapshotTimer = null; }
  }
}
// ──────────────────────────────────────────────────────────────────────────

let isDragging = false;
let panLockUntil = 0;
let lastActiveCmdIdx = 0;
let lastCmdSentCount = -1;
let alertDismissTimer = null;
const sosLog = [];
const kSosLogMax = 20;
const kUrgentCmds = [5, 7]; // SOS, Under attack

function addSosEntry(cmdIdx, cmdName) {
  sosLog.unshift({ cmdIdx, cmdName, time: new Date().toLocaleTimeString() });
  if (sosLog.length > kSosLogMax) sosLog.length = kSosLogMax;
  renderSosLog();
}

function renderSosLog() {
  const el = document.getElementById('sosLog');
  if (sosLog.length === 0) {
    el.innerHTML = '<div class="sos-empty">No messages received yet</div>';
    return;
  }
  el.innerHTML = sosLog.map((m, i) =>
    '<div class="sos-entry' + (kUrgentCmds.includes(m.cmdIdx) ? ' urgent' : '') + '">' +
    '<span class="sos-idx">#' + (sosLog.length - i) + '</span>' +
    '<span class="sos-text">' + m.cmdName + '</span>' +
    '<span class="sos-time">' + m.time + '</span></div>'
  ).join('');
}

function showCmdAlert(text) {
  const el = document.getElementById('cmdAlert');
  document.getElementById('cmdAlertText').textContent = text;
  el.classList.remove('alert-slide');
  void el.offsetWidth; // force reflow so animation restarts
  el.style.display = 'block';
  el.classList.add('alert-slide');
  clearTimeout(alertDismissTimer);
  alertDismissTimer = setTimeout(dismissAlert, 10000);
}
function dismissAlert() {
  document.getElementById('cmdAlert').style.display = 'none';
}

async function apiFetch(url, opts) {
  const r = await fetch(url, opts || {});
  return r.json();
}

async function refreshStatus() {
  try {
    const d = await apiFetch('/api/status');

    // ── command change — alert banner + persistent log ──
    // Use cmdSentCount (monotone) so re-sending the same command still logs a new entry,
    // and so a command that expires+resends within one poll interval is also caught.
    const cmdIdx   = d.activeCmdIndex || 0;
    const sentCount = d.cmdSentCount  || 0;
    if (sentCount !== lastCmdSentCount && cmdIdx !== 0) {
      const label = d.activeCmd || 'Unknown';
      showCmdAlert('\u26a0 ' + label);
      addSosEntry(cmdIdx, label);
    }
    if (cmdIdx === 0 && lastActiveCmdIdx !== 0) dismissAlert();
    lastActiveCmdIdx  = cmdIdx;
    lastCmdSentCount  = sentCount;

    ui.heartRate.textContent  = d.heartRate;
    ui.spo2.textContent       = d.spo2;
    ui.sensorMeta.textContent = d.sensorMeta;
    ui.portalState.textContent  = d.portalActive ? 'AP live' : 'AP down';
    ui.cameraState.textContent  = d.cameraReachable ? 'Reachable' : 'No response';
    ui.networkState.textContent = d.networkState;
    ui.cmdState.textContent     = d.activeCmd || 'None';
    ui.heapVal.textContent      = d.heap + ' B';
    ui.cmdSentVal.textContent   = d.cmdSentCount;
    ui.msgVal.textContent       = d.messagesTx + '/' + d.messagesRx;
    ui.uptimeVal.textContent    = Math.floor(d.uptimeMs/1000) + 's';

    // Stream
    ui.streamLabel.textContent = d.cameraStreamUrl;
    if (d.cameraStreamUrl) startFeed(d.cameraStreamUrl);

    // Servo
    if (!isDragging && Date.now() > panLockUntil) {
      ui.panSlider.value = d.cameraPan;
      ui.sliderEcho.textContent = d.cameraPan + '°';
    }

    // GPS
    if (d.gpsValid) {
      const latD = d.gpsLat.toFixed(6);
      const lonD = d.gpsLon.toFixed(6);
      const latDir = d.gpsLat >= 0 ? 'N' : 'S';
      const lonDir = d.gpsLon >= 0 ? 'E' : 'W';
      const absLat = Math.abs(d.gpsLat).toFixed(6);
      const absLon = Math.abs(d.gpsLon).toFixed(6);
      ui.gpsCoords.textContent = absLat + '° ' + latDir + '   ' + absLon + '° ' + lonDir;
      ui.gpsMeta.textContent   = 'GPS fix acquired';
      ui.gpsState.textContent  = 'Fix';
      const mapsUrl = 'https://maps.google.com/?q=' + latD + ',' + lonD;
      ui.gpsLink.href = mapsUrl;
    } else {
      ui.gpsCoords.textContent = 'No GPS Fix';
      ui.gpsMeta.textContent   = 'Waiting for satellite lock…';
      ui.gpsState.textContent  = 'No fix';
      ui.gpsLink.href = '#';
    }

  } catch(_) {
    ui.cameraState.textContent = 'Portal error';
  }
}

async function sendPan(val) {
  const deg = parseInt(val, 10);
  ui.panSlider.value = deg;
  ui.sliderEcho.textContent = deg + '°';
  panLockUntil = Date.now() + 2500;
  try { await apiFetch('/api/camera/pan?value=' + encodeURIComponent(deg), {method:'POST'}); }
  catch(_) {}
  refreshStatus();
}

ui.panSlider.addEventListener('pointerdown', () => isDragging = true);
ui.panSlider.addEventListener('pointerup',   () => isDragging = false);
ui.panSlider.addEventListener('pointercancel', () => isDragging = false);
ui.panSlider.addEventListener('input',  e => ui.sliderEcho.textContent = e.target.value + '°');
ui.panSlider.addEventListener('change', e => sendPan(e.target.value));

document.querySelectorAll('[data-pan]').forEach(b => b.addEventListener('click', () => sendPan(b.dataset.pan)));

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
                          std::function<void(CommandType, uint32_t)> commandCallback,
                          std::function<void(uint32_t)> clearCommandCallback) {
    if (stateMutex_ == nullptr) stateMutex_ = xSemaphoreCreateMutex();

    systemState_          = &systemState;
    commandCallback_      = commandCallback;
    clearCommandCallback_ = clearCommandCallback;
    strlcpy(deviceId_, deviceId, sizeof(deviceId_));

    portalState_ = {};
    cameraState_ = {};
    cameraState_.panDegrees = config::kDefaultCameraPanDegrees;
    snprintf(cameraState_.streamUrl, sizeof(cameraState_.streamUrl),
             "http://%s:%u/stream",
             config::kCameraIpAddress, config::kCameraStreamPort);

    configureAccessPoint();
    configureRoutes();
    server_.begin();

    Serial.printf("[portal] ready ssid=%s ip=%s\n",
                  portalState_.ssid, portalState_.ipAddress);
}

void PortalManager::tick(const uint32_t nowMs) {
    (void)nowMs;
    server_.handleClient();
}

void PortalManager::serviceCamera(const uint32_t nowMs) {
    uint16_t pendingAngle = config::kDefaultCameraPanDegrees;
    bool commandPending   = false;
    if (takeStateLock()) {
        pendingAngle   = pendingCameraPanDegrees_;
        commandPending = cameraCommandPending_;
        giveStateLock();
    }

    if (commandPending &&
        (nowMs - lastCameraCommandAttemptMs_) >= config::kCameraCommandRetryMs) {
        lastCameraCommandAttemptMs_ = nowMs;
        if (forwardCameraPan(pendingAngle, nowMs)) {
            if (takeStateLock()) { cameraCommandPending_ = false; giveStateLock(); }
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
    if (takeStateLock()) { copy = portalState_; giveStateLock(); }
    return copy;
}

CameraState PortalManager::cameraState() const {
    CameraState copy = cameraState_;
    if (takeStateLock()) { copy = cameraState_; giveStateLock(); }
    return copy;
}

void PortalManager::configureAccessPoint() {
    WiFi.mode(WIFI_MODE_AP);
    WiFi.setSleep(false);
    const IPAddress apIp  (192, 168, 4, 1);
    const IPAddress gateway(192, 168, 4, 1);
    const IPAddress subnet(255, 255, 255, 0);
    WiFi.softAPConfig(apIp, gateway, subnet);
    portalState_.active =
        WiFi.softAP(config::kPortalApSsid, config::kPortalApPassword);
    strlcpy(portalState_.ssid,      config::kPortalApSsid,    sizeof(portalState_.ssid));
    strlcpy(portalState_.ipAddress, config::kPortalIpAddress, sizeof(portalState_.ipAddress));
}

void PortalManager::configureRoutes() {
    server_.on("/",               HTTP_GET,  [this]() { handleRoot(); });
    server_.on("/api/status",     HTTP_GET,  [this]() { handleStatus(); });
    server_.on("/api/command",    HTTP_POST, [this]() { handleCommand(); });
    server_.on("/api/camera/pan", HTTP_POST, [this]() { handleCameraPan(); });
    server_.onNotFound([this]() { handleNotFound(); });
}

void PortalManager::handleRoot() {
    const PortalState ps = portalState();
    const CameraState cs = cameraState();
    String page = FPSTR(kPortalPage);
    page.replace("__DEVICE__", deviceId_);
    page.replace("__STREAM__", cs.streamUrl);
    page.replace("__SSID__",   ps.ssid);
    page.replace("__AP__",     ps.ipAddress);
    server_.send(200, "text/html", page);
}

void PortalManager::handleStatus() {
    server_.send(200, "application/json", makeStatusJson());
}

// POST /api/command?index=N  (N 1–9 = send, 0 = clear)
void PortalManager::handleCommand() {
    if (!server_.hasArg("index")) {
        server_.send(400, "application/json",
                     "{\"ok\":false,\"error\":\"missing index\"}");
        return;
    }

    const int idx    = server_.arg("index").toInt();
    const uint32_t t = millis();

    if (idx == 0) {
        if (clearCommandCallback_) clearCommandCallback_(t);
    } else {
        const int clamped = constrain(idx, 1, static_cast<int>(config::kCommandCount));
        const CommandType cmd = static_cast<CommandType>(clamped);
        if (commandCallback_) commandCallback_(cmd, t);
    }

    server_.send(200, "application/json", "{\"ok\":true}");
}

void PortalManager::handleCameraPan() {
    if (!server_.hasArg("value")) {
        server_.send(400, "application/json",
                     "{\"ok\":false,\"error\":\"missing value\"}");
        return;
    }
    const int req   = server_.arg("value").toInt();
    const uint16_t angle = static_cast<uint16_t>(
        constrain(req,
                  static_cast<int>(config::kCameraMinPanDegrees),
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
    if (!takeStateLock()) return;
    pendingCameraPanDegrees_ = angle;
    cameraCommandPending_    = true;
    giveStateLock();
}

bool PortalManager::forwardCameraPan(const uint16_t angle, const uint32_t nowMs) {
    HTTPClient http;
    String url = String("http://") + config::kCameraIpAddress +
                 "/control?pan=" + String(angle);
    http.begin(url);
    http.setConnectTimeout(config::kCameraHttpTimeoutMs);
    http.setTimeout(config::kCameraHttpTimeoutMs);
    const int code = http.GET();
    const bool ok  = (code >= 200 && code < 300);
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
    const int code = http.GET();
    if (code >= 200 && code < 300) {
        Serial.printf("[camera] poll OK code=%d\n", code);
        parseCameraStatus(http.getString(), nowMs);
    } else {
        Serial.printf("[camera] poll FAIL code=%d url=%s\n", code, url.c_str());
        if (takeStateLock()) { cameraState_.reachable = false; giveStateLock(); }
    }
    http.end();
}

void PortalManager::parseCameraStatus(const String& payload, const uint32_t nowMs) {
    if (!takeStateLock()) return;
    const int pan = findJsonNumberValue(payload, "pan");
    if (pan >= 0) {
        cameraState_.panDegrees = static_cast<uint16_t>(
            constrain(pan,
                      static_cast<int>(config::kCameraMinPanDegrees),
                      static_cast<int>(config::kCameraMaxPanDegrees)));
    }
    extractJsonStringValue(payload, "stream",
                           cameraState_.streamUrl, sizeof(cameraState_.streamUrl));
    cameraState_.reachable     = true;
    cameraState_.lastContactMs = nowMs;
    giveStateLock();
}

String PortalManager::makeStatusJson() const {
    SystemSnapshot snap{};
    if (systemState_ != nullptr) snap = systemState_->snapshot();

    const PortalState ps = portalState();
    const CameraState cs = cameraState();

    char payload[896]{};
    snprintf(payload, sizeof(payload),
        "{\"deviceId\":\"%s\","
        "\"heartRate\":%u,\"spo2\":%u,\"sensorMeta\":\"%s\","
        "\"networkState\":\"%s\","
        "\"activeCmd\":\"%s\",\"activeCmdIndex\":%u,\"selectedCmd\":%u,"
        "\"cmdSentCount\":%lu,"
        "\"portalActive\":%u,\"portalIp\":\"%s\",\"portalSsid\":\"%s\","
        "\"cameraReachable\":%u,\"cameraPan\":%u,\"cameraStreamUrl\":\"%s\","
        "\"messagesTx\":%lu,\"messagesRx\":%lu,"
        "\"uptimeMs\":%lu,\"heap\":%lu,"
        "\"gpsValid\":%u,\"gpsLat\":%.6f,\"gpsLon\":%.6f}",
        snap.deviceId,
        static_cast<unsigned int>(snap.telemetry.heartRateBpm),
        static_cast<unsigned int>(snap.telemetry.spo2Percent),
        snap.telemetry.valid
            ? (snap.telemetry.simulated ? "Simulation mode" : "Sensor live")
            : (snap.telemetry.sensorDetected ? "Place finger on sensor" : "Sensor not detected"),
        toString(snap.network.state),
        toString(snap.command.activeCommand),
        static_cast<unsigned int>(snap.command.activeCommand),
        static_cast<unsigned int>(snap.selectedCommandIndex),
        static_cast<unsigned long>(snap.command.sentCount),
        ps.active ? 1U : 0U,
        ps.ipAddress,
        ps.ssid,
        cs.reachable ? 1U : 0U,
        static_cast<unsigned int>(cs.panDegrees),
        cs.streamUrl,
        static_cast<unsigned long>(snap.network.messagesSent),
        static_cast<unsigned long>(snap.network.messagesReceived),
        static_cast<unsigned long>(snap.diagnostics.uptimeMs),
        static_cast<unsigned long>(snap.diagnostics.freeHeapBytes),
        snap.gps.valid ? 1U : 0U,
        static_cast<double>(snap.gps.latitudeDeg),
        static_cast<double>(snap.gps.longitudeDeg));

    return String(payload);
}

bool PortalManager::takeStateLock() const {
    return stateMutex_ != nullptr &&
           xSemaphoreTake(stateMutex_, pdMS_TO_TICKS(25)) == pdTRUE;
}

void PortalManager::giveStateLock() const {
    if (stateMutex_ != nullptr) xSemaphoreGive(stateMutex_);
}

}  // namespace app
