# XIAO Military Field Monitor — System Documentation

**Platform:** Seeed XIAO ESP32S3
**Framework:** Arduino + FreeRTOS
**Build system:** PlatformIO

---

## Table of Contents
1. [Pin Diagram](#pin-diagram)
2. [Hardware Connections](#hardware-connections)
3. [System Architecture](#system-architecture)
4. [Functionality Evaluation](#functionality-evaluation)
5. [FreeRTOS Task Summary](#freertos-task-summary)
6. [Network & Communication](#network--communication)
7. [Web Portal API](#web-portal-api)
8. [Known Issues & Notes](#known-issues--notes)

---

## Pin Diagram

```
                    SEEED XIAO ESP32S3
                 ┌──────────────────────┐
                 │  ●  ●  (USB-C)  ●  ● │
                 │                      │
  NAV BUTTON ───►│ D0 (GPIO1)  3V3      │
  SOS BUTTON ───►│ D1 (GPIO2)  GND      │
                 │ D2          RST       │
                 │ D3                    │
  OLED+SENSOR ◄─►│ D4/SDA (GPIO5)       │
  OLED+SENSOR ◄─►│ D5/SCL (GPIO6)       │
  HALOW TX   ───►│ D6 (GPIO43)          │
  HALOW RX   ◄───│ D7 (GPIO44)          │
                 │ D8 (SPI SCK)         │
                 │ D9 (SPI MISO)        │
                 │ D10 (SPI MOSI)       │
                 │                      │
                 │ [LED_BUILTIN GPIO21] │
                 └──────────────────────┘
```

### Pin Assignment Table

| Signal         | XIAO Pin | ESP32S3 GPIO | Direction | Description                          |
|----------------|----------|--------------|-----------|--------------------------------------|
| LED_BUILTIN    | Built-in | GPIO21       | Output    | Status LED (blink normal / solid HIGH alert) |
| NAV_BUTTON     | D0       | GPIO1        | Input PU  | Navigation: short press = cycle screen, long = diagnostics |
| SOS_BUTTON     | D1       | GPIO2        | Input PU  | SOS: short press = Low alert, long press = High alert |
| I2C SDA        | D4/SDA   | GPIO5        | Bidirec.  | Shared I2C data (OLED + Pulse Oximeter) |
| I2C SCL        | D5/SCL   | GPIO6        | Output    | Shared I2C clock (OLED + Pulse Oximeter) |
| HALOW UART TX  | D6       | GPIO43       | Output    | Transmit JSON to WiFi HaLow module   |
| HALOW UART RX  | D7       | GPIO44       | Input     | Receive status from WiFi HaLow module |

> **INPUT PU** = Input with internal pull-up. Buttons must connect pin to GND when pressed.

---

## Hardware Connections

### I2C Bus (400 kHz)

```
XIAO D4/SDA ────┬──── OLED SSD1306 SDA  (I2C addr 0x3C)
                └──── DFRobot Pulse Ox SDA (I2C addr 0x57)

XIAO D5/SCL ────┬──── OLED SSD1306 SCL
                └──── DFRobot Pulse Ox SCL

XIAO 3V3  ──────┬──── OLED VCC
                └──── Pulse Ox VCC

XIAO GND  ──────┬──── OLED GND
                └──── Pulse Ox GND
```

> Both devices share the same I2C bus. Each has a distinct address (0x3C for OLED, 0x57 for pulse oximeter).

### Buttons

```
XIAO D0 (GPIO1) ──[NAV BTN]── GND
XIAO D1 (GPIO2) ──[SOS BTN]── GND
```

Internal pull-ups are enabled. The pin reads HIGH when the button is open and LOW when pressed.

### WiFi HaLow Module (UART)

```
XIAO D6 (TX) ──── HaLow Module RX
XIAO D7 (RX) ──── HaLow Module TX
XIAO 3V3     ──── HaLow Module VCC  (check module datasheet for voltage)
XIAO GND     ──── HaLow Module GND
```

Baud rate: **115200**, 8N1, using hardware UART1 (Serial1).

### ESP32-CAM Node (Wireless)

The ESP32-CAM joins the XIAO's WiFi Access Point.
No wired connection to the XIAO is required.

| Parameter    | Value                          |
|--------------|--------------------------------|
| AP SSID      | `XIAO-Surveillance`            |
| AP Password  | `Monitor123`                   |
| AP IP        | `192.168.4.1`                  |
| Camera IP    | `192.168.4.2` (expected)       |
| Control port | `80` (HTTP GET `/control?pan=N`) |
| Stream port  | `81` (MJPEG stream)            |

---

## System Architecture

The firmware is organized as a set of concurrent FreeRTOS tasks coordinated through a single `SystemState` object (mutex-protected snapshot).

```
┌─────────────────────────────────────────────────────────────────────┐
│                         AppController                               │
│                                                                     │
│  ┌──────────┐  ┌──────────┐  ┌───────────┐  ┌────────────────────┐ │
│  │InputTask │  │SensorTask│  │NetworkTask│  │    PortalTask      │ │
│  │ (20 ms)  │  │(1000 ms) │  │ (100 ms)  │  │     (20 ms)        │ │
│  └────┬─────┘  └────┬─────┘  └─────┬─────┘  └────────┬───────────┘ │
│       │              │              │                  │             │
│  ButtonManager  SensorManager  NetworkManager    PortalManager      │
│  (D0, D1 GPIO)  (I2C 0x57)     (UART Serial1)   (WiFi AP + HTTP)   │
│       │              │              │                  │             │
│       └──────────────┴──────────────┴─────────┬────────┘            │
│                                               │                     │
│                                          SystemState                │
│                                        (FreeRTOS mutex)             │
│                                               │                     │
│              ┌────────────┬──────────────────┬┘                     │
│              │            │                  │                      │
│          UiTask      DiagTask           CameraTask                  │
│          (250ms)     (5000ms)            (100ms)                    │
│              │            │                  │                      │
│         UiManager   Serial log         PortalManager                │
│        (I2C 0x3C)   + LED blink     (HTTP to 192.168.4.2)          │
└─────────────────────────────────────────────────────────────────────┘
```

---

## Functionality Evaluation

### 1. ButtonManager — PASS

| Feature | Status | Notes |
|---|---|---|
| INPUT_PULLUP configuration | ✅ | Correct for active-low buttons |
| Debounce (35 ms) | ✅ | Prevents false triggers on mechanical bounce |
| Short press detection (on release) | ✅ | Event fires on the rising edge after debounce |
| Long press detection (1200 ms) | ✅ | Fires while still held; `longPressReported` prevents repeat |
| Multi-button support | ✅ | `poll()` loops over both buttons in sequence; the `while` call loop in `inputTask` drains all pending events |

**Verdict:** Fully functional. The sequential-per-call design is safe at 20 ms poll rate.

---

### 2. SensorManager — PASS

| Feature | Status | Notes |
|---|---|---|
| I2C device probe before use | ✅ | `probeDevice()` does a zero-byte transmission; returns false if NACK |
| 8 s warmup window | ✅ | Guards against unstable early readings |
| Plausibility filter (HR 35–220, SpO2 70–100) | ✅ | Out-of-range values produce `invalid` telemetry |
| 4-sample moving-average smoothing | ✅ | Reduces single-measurement noise |
| Simulation mode (compile-time flag) | ✅ | Useful for bench testing without hardware |
| Invalid sample propagates `sensorDetected` correctly | ✅ | UI can distinguish "missing sensor" from "bad reading" |

**Verdict:** Fully functional. One note: if the sensor disconnects after `begin()`, `backendReady_` stays `true` but the plausibility filter will reject garbage values and emit invalid telemetry — safe degraded behavior.

---

### 3. NetworkManager — PASS

| Feature | Status | Notes |
|---|---|---|
| Hardware UART1 (Serial1) | ✅ | Non-blocking, correct pins D6/D7 |
| FreeRTOS outbound queue (depth 10) | ✅ | Decouples sensor/alert producers from UART |
| Heartbeat send (every 2 s) | ✅ | Keeps the link alive |
| Heartbeat timeout detection (8 s) | ✅ | Transitions state to `Degraded` if module goes silent |
| State machine (Booting → WaitingForModule → LinkUp / Degraded) | ✅ | Clean states for UI display |
| JSON payloads: telemetry, alert, heartbeat | ✅ | Human-readable, easily consumed by a gateway |
| Line-buffer overflow protection | ✅ | Resets cursor on overflow; no memory corruption |
| RSSI parsing from incoming lines | ✅ | Looks for `RSSI:` tag in any incoming line |

**Verdict:** Fully functional. Module presence is detected the moment any byte arrives — appropriate since data flow implies the module is alive.

---

### 4. AlertManager — PASS

| Feature | Status | Notes |
|---|---|---|
| Stateless design | ✅ | All methods take `const AlertState&` and return new state; no hidden side-effects |
| Two levels (Low / High) | ✅ | Low from short SOS press, High from long press |
| `pendingTransmission` retry flag | ✅ | NetworkTask retries until queue accepts the message |
| Auto-expire after 15 s (hold timer) | ✅ | Only clears if not pending AND hold time elapsed |
| Manual clear from web portal or button | ✅ | `clear()` immediately removes alert regardless of timer |
| Sent counter | ✅ | Visible on OLED Alert screen and web portal |

**Verdict:** Fully functional. The stateless pattern makes it trivially testable.

---

### 5. UiManager — PASS

| Feature | Status | Notes |
|---|---|---|
| OLED detection at startup | ✅ | Falls back to serial console if not found |
| 4 screens: Home, Network, Alert, Diagnostics | ✅ | Cycled by NAV button |
| Serial console fallback throttled to 2 s | ✅ | Prevents serial flood when no OLED |
| All data pulled from `SystemSnapshot` (read-only) | ✅ | No direct sensor access; UI never blocks other tasks |

**Screen content summary:**

| Screen | Content |
|--------|---------|
| Home | Heart rate (BPM), SpO2 (%), sensor detected flag, SIM tag if simulated |
| Network | Network state, AP live/off, camera up/down + pan angle |
| Alert | Alert level, pending flag, sent count |
| Diagnostics | Uptime (s), free heap, Tx/Rx message counts |

**Minor note:** `UiManager` constructor hardcodes `&Wire`; the `wire` parameter in `begin(TwoWire&)` is intentionally ignored (`(void)wire`). This is functionally correct since `Wire` is initialized by `AppController` before `uiManager_.begin()` is called.

**Verdict:** Fully functional.

---

### 6. PortalManager — PASS

| Feature | Status | Notes |
|---|---|---|
| WiFi AP mode with fixed IP (192.168.4.1) | ✅ | `WIFI_MODE_AP`, `WiFi.setSleep(false)` |
| HTTP web server on port 80 | ✅ | Serves root page and REST endpoints |
| HTML portal page in PROGMEM | ✅ | Reduces RAM usage; `FPSTR()` used correctly |
| REST: `GET /api/status` | ✅ | Full JSON snapshot of system state |
| REST: `POST /api/sos?level=low\|high\|clear` | ✅ | Invokes alert/clear callbacks into `AppController` |
| REST: `POST /api/camera/pan?value=N` | ✅ | Queued, forwarded to camera node via HTTP |
| FreeRTOS mutex for `cameraState_` / `portalState_` | ✅ | Protects shared state between `portalTask` and `cameraTask` |
| Camera pan retry (250 ms interval) | ✅ | Retries until camera ACKs; then resumes periodic polling |
| Camera periodic poll (every 3 s) | ✅ | Updates `reachable`, `panDegrees`, `streamUrl` |
| JSON number/string parsers | ✅ | Lightweight, no external JSON library dependency |
| Pan angle clamped 0–180° | ✅ | `constrain()` applied both in handler and camera forward |

**Verdict:** Fully functional.

---

### 7. SystemState — PASS

| Feature | Status | Notes |
|---|---|---|
| FreeRTOS mutex on every read/write | ✅ | 25 ms timeout prevents deadlock-induced hangs |
| Atomic snapshot copy | ✅ | Tasks always work on a local copy, not live state |
| Silent fail on lock timeout | ✅ | Returns stale/zero data rather than blocking; system keeps running |
| Counters: buttonEvents, sensorErrors, networkErrors | ✅ | Visible on Diagnostics screen and serial log |

**Verdict:** Fully functional. The 25 ms mutex timeout is a sensible safety valve.

---

### 8. AppController — PASS

| Feature | Status | Notes |
|---|---|---|
| 2.5 s Serial wait (non-blocking) | ✅ | Won't hang forever if not connected to USB |
| Device ID from EFuse MAC (bottom 24 bits) | ✅ | Format: `XIAO-XXXXXX`; unique per chip in practice |
| I2C initialized before sensor/UI begin | ✅ | Correct initialization order |
| 7 FreeRTOS tasks created with stack sizes | ✅ | Task creation failures logged to serial |
| LED solid HIGH on High alert, blink otherwise | ✅ | Immediate visual indication |
| `run()` defers to FreeRTOS with 1 s delay | ✅ | Main loop intentionally idle; all work is in tasks |
| Alert double-send guard | ✅ | `triggerAlert` tries immediate enqueue; `networkTask` retries only if `pendingTransmission` is still set |

**Verdict:** Fully functional.

---

## FreeRTOS Task Summary

| Task | Period | Stack | Priority | Responsibility |
|------|--------|-------|----------|----------------|
| InputTask | 20 ms | 4 KB | 2 | Poll buttons, dispatch events |
| SensorTask | 1000 ms | 4 KB | 2 | Sample pulse oximeter, enqueue telemetry |
| NetworkTask | 100 ms | 4 KB | 3 | Drain UART TX queue, read RX, heartbeat |
| PortalTask | 20 ms | 8 KB | 2 | Handle HTTP client requests |
| CameraTask | 100 ms | 6 KB | 2 | Forward pan commands, poll camera status |
| UiTask | 250 ms | 4 KB | 1 | Render OLED display |
| DiagTask | 5000 ms | 4 KB | 1 | Update heap/uptime, blink LED, serial log |

> `NetworkTask` runs at priority **3** (highest) to minimize UART latency. All other tasks share priority 2 or 1.

---

## Network & Communication

### HaLow UART Protocol (TX from XIAO)

All messages are newline-terminated JSON on a single line:

```json
{"type":"heartbeat","device":"XIAO-A1B2C3","ts_ms":12345}
{"type":"telemetry","device":"XIAO-A1B2C3","ts_ms":12345,"hr":72,"spo2":98,"valid":1,"sim":0}
{"type":"alert","device":"XIAO-A1B2C3","ts_ms":12345,"level":"High"}
```

### HaLow UART Protocol (RX to XIAO)

The XIAO expects any line containing `READY`, `PONG`, or `LINK_UP` to update the heartbeat timer. An optional `RSSI:-45` token updates the RSSI value.

```
READY
LINK_UP RSSI:-62
PONG
```

### WiFi Access Point

| Parameter | Value |
|---|---|
| SSID | `XIAO-Surveillance` |
| Password | `Monitor123` |
| IP | `192.168.4.1` |
| Subnet | `255.255.255.0` |

---

## Web Portal API

Connect to `XIAO-Surveillance` WiFi, then open `http://192.168.4.1`.

| Endpoint | Method | Description |
|---|---|---|
| `/` | GET | Full HTML dashboard |
| `/api/status` | GET | JSON system snapshot (refreshed every 1.2 s by browser) |
| `/api/sos?level=low` | POST | Trigger Low alert |
| `/api/sos?level=high` | POST | Trigger High alert |
| `/api/sos?level=clear` | POST | Clear active alert |
| `/api/camera/pan?value=N` | POST | Set camera pan angle (0–180°) |

**Status JSON fields:**

```json
{
  "deviceId": "XIAO-A1B2C3",
  "heartRate": 72,
  "spo2": 98,
  "sensorMeta": "Sensor live",
  "networkState": "LinkUp",
  "sosLevel": "None",
  "sosSentCount": 0,
  "portalActive": 1,
  "portalIp": "192.168.4.1",
  "portalSsid": "XIAO-Surveillance",
  "cameraReachable": 1,
  "cameraPan": 90,
  "cameraStreamUrl": "http://192.168.4.2:81/stream",
  "messagesTx": 42,
  "messagesRx": 21,
  "uptimeMs": 30000,
  "heap": 245760
}
```

---

## Known Issues & Notes

### 1. Device ID uses only 24 bits of MAC
`seedDeviceId()` takes the bottom 24 bits of the EFuse MAC. This is sufficient for small deployments. For large fleets, full 48-bit uniqueness is preferred.

### 2. UiManager constructor / begin() API mismatch
`UiManager()` hardcodes `&Wire`; the `TwoWire&` parameter of `begin()` is silently ignored. This is functionally harmless (Wire is initialized first) but slightly misleading at the API level.

### 3. PortalManager::portalState() / cameraState() pre-lock read
Both methods read `cameraState_`/`portalState_` into a local variable *before* acquiring the mutex, then overwrite it inside the lock:
```cpp
CameraState copy = cameraState_;   // < technically a race
if (takeStateLock()) { copy = cameraState_; giveStateLock(); }
```
In practice this is benign on Xtensa/ESP32S3 (struct copy is not interrupted mid-field at this priority), but strict analysis flags it as a data race.

### 4. OLED is 128×32 — limited layout space
The 4-line text layout works at `setTextSize(1)` (6×8 px per character = 4 lines × 21 chars). Avoid increasing text size without redesigning screen layouts.

### 5. Sensor backend stays "ready" after disconnect
Once `beginHardwareBackend()` succeeds, `backendReady_` is never reset to `false` on I2C errors. The plausibility filter absorbs this gracefully (invalid readings → `valid=false` telemetry), but no reconnection attempt is made.

### 6. Network queue depth is 10
If the HaLow module is slow, the outbound queue can fill up. `enqueueTelemetry` will return `false` and `networkErrors` will increment. This is logged and visible on the Diagnostics screen.

---

*Generated 2026-03-30 — Seeed XIAO ESP32S3 firmware v1.x*
