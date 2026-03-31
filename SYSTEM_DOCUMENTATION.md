# Military Surveillance Field Monitor — System Documentation

**Platform:** Seeed XIAO ESP32S3 + ESP32-CAM
**Framework:** Arduino + FreeRTOS
**Build system:** PlatformIO

---

## Table of Contents
1. [Pin Diagram](#pin-diagram)
2. [Hardware Connections](#hardware-connections)
3. [System Architecture](#system-architecture)
4. [Functionality Evaluation](#functionality-evaluation)
5. [FreeRTOS Task Summary](#freertos-task-summary)
6. [OLED Screen Layouts](#oled-screen-layouts)
7. [Tactical Command Set](#tactical-command-set)
8. [Network & Communication](#network--communication)
9. [Web Portal API](#web-portal-api)
10. [ESP32-CAM Node](#esp32-cam-node)
11. [Known Issues & Notes](#known-issues--notes)

---

## Pin Diagram

```
                    SEEED XIAO ESP32S3
                 ┌──────────────────────┐
                 │  ●  ●  (USB-C)  ●  ● │
                 │                      │
  NAV BUTTON ───►│ D0 (GPIO1)  3V3      │
  SOS BUTTON ───►│ D1 (GPIO2)  GND      │
  GPS RX     ◄───│ D2 (GPIO3)  RST      │
  GPS TX     ───►│ D3 (GPIO4)           │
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
| LED_BUILTIN    | Built-in | GPIO21       | Output    | Status LED (blink normal / solid on SOS or UnderAttack) |
| NAV_BUTTON     | D0       | GPIO1        | Input PU  | Navigation: short = scroll/cycle, long = Diagnostics |
| SOS_BUTTON     | D1       | GPIO2        | Input PU  | Short = send selected command, Long = SOS Immediate Help |
| GPS RX         | D2       | GPIO3        | Input     | Neo-6M TX → XIAO RX (Serial2, 9600 baud) |
| GPS TX         | D3       | GPIO4        | Output    | XIAO TX → Neo-6M RX (optional, not used) |
| I2C SDA        | D4/SDA   | GPIO5        | Bidirec.  | Shared I2C data (OLED + MAX30102) |
| I2C SCL        | D5/SCL   | GPIO6        | Output    | Shared I2C clock (OLED + MAX30102) |
| HALOW UART TX  | D6       | GPIO43       | Output    | Transmit JSON to WiFi HaLow module   |
| HALOW UART RX  | D7       | GPIO44       | Input     | Receive status from WiFi HaLow module |

> **INPUT PU** = Input with internal pull-up. Buttons connect pin to GND when pressed.

---

## Hardware Connections

### I2C Bus (400 kHz)

```
XIAO D4/SDA ────┬──── OLED SSD1306 SDA  (I2C addr 0x3C)
                └──── MAX30102 SDA       (I2C addr 0x57)

XIAO D5/SCL ────┬──── OLED SSD1306 SCL
                └──── MAX30102 SCL

XIAO 3V3  ──────┬──── OLED VCC
                └──── MAX30102 VCC

XIAO GND  ──────┬──── OLED GND
                └──── MAX30102 GND
```

> Both devices share the same I2C bus. Addresses: 0x3C (OLED), 0x57 (MAX30102).
> An I2C bus scan runs at boot and prints all detected addresses to serial.

### GPS Module — Neo-6M

```
XIAO D2 (GPIO3) ◄──── Neo-6M TX  (NMEA sentences at 9600 baud)
XIAO D3 (GPIO4) ────► Neo-6M RX  (optional, unused)
XIAO 3V3        ────► Neo-6M VCC
XIAO GND        ────► Neo-6M GND
```

Uses hardware Serial2. Parses `$GPRMC` / `$GNRMC` sentences for latitude, longitude, and fix validity.

### Buttons

```
XIAO D0 (GPIO1) ──[NAV BTN]── GND
XIAO D1 (GPIO2) ──[SOS BTN]── GND
```

Internal pull-ups enabled. Pin reads HIGH when open, LOW when pressed.

### WiFi HaLow Module (UART)

```
XIAO D6 (TX) ──── HaLow Module RX
XIAO D7 (RX) ──── HaLow Module TX
XIAO 3V3     ──── HaLow Module VCC  (check module datasheet for voltage)
XIAO GND     ──── HaLow Module GND
```

Baud rate: **115200**, 8N1, using hardware UART1 (Serial1).

### ESP32-CAM Node (Wireless)

The ESP32-CAM joins the XIAO's WiFi Access Point. No wired connection to the XIAO.

| Parameter    | Value                                |
|--------------|--------------------------------------|
| AP SSID      | `MilSurveillance`                    |
| AP Password  | `Monitor123`                         |
| AP IP (XIAO) | `192.168.4.1`                        |
| Camera IP    | `192.168.4.2` (static)               |
| Control port | `80` (HTTP GET `/control?pan=N`)     |
| Stream port  | `81` (MJPEG via `esp_http_server`)   |

---

## System Architecture

The firmware is organized as 8 concurrent FreeRTOS tasks coordinated through a single `SystemState` object (mutex-protected snapshot pattern).

```
┌─────────────────────────────────────────────────────────────────────┐
│                         AppController                               │
│                                                                     │
│  ┌──────────┐  ┌──────────┐  ┌───────────┐  ┌────────────────────┐ │
│  │InputTask │  │SensorTask│  │NetworkTask│  │    PortalTask      │ │
│  │ (20 ms)  │  │(100/1000)│  │ (100 ms)  │  │     (20 ms)        │ │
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
│       ┌──────────┬────────────┬──────────────┬┘                     │
│       │          │            │              │                      │
│   GpsTask    UiTask      DiagTask       CameraTask                  │
│   (200ms)    (250ms)     (5000ms)        (100ms)                    │
│       │          │            │              │                      │
│  GpsManager  UiManager   Serial log     PortalManager               │
│  (Serial2)  (I2C 0x3C)  + LED blink   (HTTP to cam)                │
└─────────────────────────────────────────────────────────────────────┘
```

### Module Responsibilities

| Module | Description |
|--------|-------------|
| **AppController** | Initializes hardware, creates tasks, routes button events, command dispatch |
| **ButtonManager** | Debounced GPIO polling for NAV and SOS buttons (35 ms debounce, 1200 ms long press) |
| **SensorManager** | SparkFun MAX3010x driver: beat detection for HR, AC/DC ratio for SpO2, 8s warmup, finger detection |
| **GpsManager** | Neo-6M NMEA parser on Serial2: extracts lat/lon from $GPRMC/$GNRMC, reports fix validity |
| **CommandManager** | Stateless tactical command state machine: trigger, transmit, expire (15s), clear |
| **NetworkManager** | WiFi HaLow UART JSON protocol: telemetry, commands, heartbeat, link health |
| **PortalManager** | WiFi AP + WebServer: HTML dashboard, REST API, camera proxy (HTTP to 192.168.4.2) |
| **UiManager** | SSD1306 128×32 OLED: 4 screens (Home, CommandMenu, Network, Diagnostics) |
| **SystemState** | Mutex-protected snapshot: single point of truth for all task-shared data |

---

## Functionality Evaluation

### 1. ButtonManager — PASS

| Feature | Status | Notes |
|---|---|---|
| INPUT_PULLUP configuration | ✅ | Correct for active-low buttons |
| Debounce (35 ms) | ✅ | Prevents false triggers on mechanical bounce |
| Short press detection (on release) | ✅ | Event fires on the rising edge after debounce |
| Long press detection (1200 ms) | ✅ | Fires while still held; `longPressReported` prevents repeat |
| Multi-button support | ✅ | `poll()` loops over both buttons in sequence |

**Button Mapping:**

| Button | Short Press | Long Press |
|--------|-------------|------------|
| NAV | On CommandMenu: scroll to next command. Elsewhere: cycle screen | Jump to Diagnostics |
| SOS | Send currently selected command (index 0–8 → CommandType 1–9) | Emergency SOS Immediate Help |

---

### 2. SensorManager — PASS

| Feature | Status | Notes |
|---|---|---|
| SparkFun MAX3010x library | ✅ | Works with generic MAX30102 breakout boards |
| I2C bus scan at boot | ✅ | Prints all detected addresses (0x3C OLED, 0x57 MAX30102) |
| 8s warmup window | ✅ | Drains FIFO during warmup but discards readings |
| Beat detection (HR) | ✅ | SparkFun `checkForBeat()` per-sample, 4-sample moving average |
| SpO2 estimation | ✅ | AC/DC ratio method: exponential DC tracking + RMS AC, computed every ~50 samples (2s) |
| Finger detection | ✅ | IR threshold < 50000 → no finger → invalid sample |
| Plausibility filter | ✅ | HR 35–220 BPM, SpO2 70–100% |
| Fast FIFO drain (100 ms loop) | ✅ | Sensor task reads every 100ms to keep up with 25 Hz effective sample rate |
| Telemetry report throttle (1 s) | ✅ | Network telemetry sent every 1s, display updated every 100ms |
| Simulation mode | ✅ | Compile-time flag `APP_ENABLE_SENSOR_SIMULATION` |

**SpO2 Algorithm:**
- DC component: exponential moving average (`α = 0.05`, tau ≈ 20 samples)
- AC component: `sample − DC_estimate`
- R ratio: `(RMS_red_AC / DC_red) / (RMS_ir_AC / DC_ir)`
- SpO2 ≈ `110 − 25 × R` (Beer-Lambert linear approximation)
- Updated every ~50 samples (≈ 2 seconds at 25 Hz effective rate)

---

### 3. GpsManager — PASS

| Feature | Status | Notes |
|---|---|---|
| Hardware Serial2 (9600 baud) | ✅ | D2=RX, D3=TX (TX optional) |
| NMEA $GPRMC/$GNRMC parsing | ✅ | Extracts status, latitude, longitude |
| Fix status check before lat/lon | ✅ | 'V' (void) → `valid=false`, 'A' (active) → parse coords |
| DDMM.MMMM → decimal degrees | ✅ | `nmeaToDecimal()` with N/S/E/W sign handling |
| Line buffer overflow protection | ✅ | 100-byte buffer, resets on overflow |
| Handles empty fields on no-fix | ✅ | Status checked first; empty lat/lon fields don't cause stale data |

---

### 4. CommandManager — PASS

| Feature | Status | Notes |
|---|---|---|
| Stateless design | ✅ | All methods take `const CommandState&` and return new state |
| 9 tactical commands | ✅ | MissionCompleted through HoldingPosition (enum 1–9) |
| `pendingTransmission` retry flag | ✅ | NetworkTask retries until queue accepts |
| Auto-expire after 15s | ✅ | Only clears if not pending AND hold time elapsed |
| Manual clear | ✅ | From web portal (index=0) or API |
| Sent counter | ✅ | Visible on web portal and OLED |

---

### 5. UiManager — PASS

| Feature | Status | Notes |
|---|---|---|
| OLED detection at startup | ✅ | Falls back to serial console if not found |
| 4 screens: Home, CommandMenu, Network, Diagnostics | ✅ | Cycled by NAV button |
| OS-style command menu with inverse-video selection | ✅ | 3 visible items + status bar, scrollable |
| GPS coordinates on Home screen | ✅ | Shows lat/lon or "GPS: No fix" |
| Serial console fallback (2s throttle) | ✅ | Prevents serial flood when no OLED |

---

### 6. PortalManager — PASS

| Feature | Status | Notes |
|---|---|---|
| WiFi AP: `MilSurveillance` / `Monitor123` | ✅ | Fixed IP 192.168.4.1 |
| "Military Surveillance" branding | ✅ | Dark military-themed CSS throughout |
| HTML portal with GPS card | ✅ | Shows coordinates + Google Maps link |
| 9 command buttons + Clear | ✅ | POST /api/command?index=N |
| Camera MJPEG stream embed | ✅ | Auto-updates stream URL from camera status |
| Servo pan slider + preset buttons | ✅ | POST /api/camera/pan?value=N, anti-fight logic |
| Camera periodic poll (3s) | ✅ | Updates reachable, pan, streamUrl |
| Camera command retry (250ms) | ✅ | Queued with retry until ACK |
| FreeRTOS mutex for shared state | ✅ | portalTask and cameraTask separated |

---

### 7. NetworkManager — PASS

| Feature | Status | Notes |
|---|---|---|
| Hardware UART1 (Serial1, 115200) | ✅ | Non-blocking, pins D6/D7 |
| FreeRTOS outbound queue (depth 10) | ✅ | Decouples producers from UART |
| JSON payloads include GPS coordinates | ✅ | `gps_valid`, `lat`, `lon` in telemetry and command messages |
| Heartbeat send (2s) / timeout (8s) | ✅ | Transitions to Degraded if module goes silent |
| RSSI parsing | ✅ | Looks for `RSSI:` tag in incoming lines |

---

### 8. SystemState — PASS

| Feature | Status | Notes |
|---|---|---|
| FreeRTOS mutex on every read/write | ✅ | 25ms timeout prevents deadlock |
| Atomic snapshot copy | ✅ | Tasks work on local copies |
| GPS, Command, Portal, Camera state | ✅ | Full system snapshot accessible to all tasks |
| Error counters | ✅ | buttonEvents, sensorErrors, networkErrors |

---

### 9. AppController — PASS

| Feature | Status | Notes |
|---|---|---|
| I2C bus scan at boot | ✅ | Identifies OLED (0x3C) and MAX30102 (0x57) on serial |
| Device ID: `MIL-XXXXXX` | ✅ | Bottom 24 bits of EFuse MAC |
| 8 FreeRTOS tasks | ✅ | Added GpsTask for Neo-6M |
| Sensor fast-read (100ms) + slow-report (1s) | ✅ | Drains MAX30102 FIFO fast enough for 25 Hz |
| Command selection via NAV button | ✅ | Scrolls 0–8 on CommandMenu screen |
| Long SOS = emergency override | ✅ | Always sends SosImmediateHelp regardless of selection |
| LED solid for SOS/UnderAttack | ✅ | Blink for all other states |

---

## FreeRTOS Task Summary

| Task | Period | Stack | Priority | Responsibility |
|------|--------|-------|----------|----------------|
| InputTask | 20 ms | 4 KB | 2 | Poll buttons, dispatch events |
| SensorTask | 100 ms read / 1000 ms report | 4 KB | 2 | Drain MAX30102 FIFO, compute HR+SpO2, enqueue telemetry |
| NetworkTask | 100 ms | 4 KB | 3 | Drain UART TX queue, read RX, heartbeat, command retry |
| PortalTask | 20 ms | 8 KB | 2 | Handle HTTP client requests (WebServer) |
| CameraTask | 100 ms | 6 KB | 2 | Forward pan commands, poll camera status via HTTP |
| GpsTask | 200 ms | 4 KB | 2 | Read Serial2, parse NMEA, update GPS data |
| UiTask | 250 ms | 4 KB | 1 | Render OLED display (4 screens) |
| DiagTask | 5000 ms | 4 KB | 1 | Update heap/uptime, blink LED, serial log |

> `NetworkTask` runs at priority **3** (highest) to minimize UART latency.

---

## OLED Screen Layouts

128×32 display, `setTextSize(1)` = 6×8 px per char = 4 lines × 21 characters.

### Home Screen
```
HOME HR:72 SpO2:98
 12.3456N  98.7654E

Sensor:live
```
Shows heart rate, SpO2, GPS coordinates (or "GPS: No fix"), sensor status + SIM tag.

### Command Menu (OS-style)
```
 Mission complete     ← normal item
►Enemy spotted        ← selected (inverse video, white bar)
 Area not safe        ← normal item
▲▼3/9  SOS=send       ← scroll position + hints
```
- 3 visible items with viewport scrolling
- Selected item highlighted with inverse video (white background, black text)
- Arrow prefix (►) on selected item
- Status bar: scroll arrows (▲▼), position (N/9), action hint
- NAV button scrolls, SOS button sends selected command

### Network Screen
```
NETWORK
State LINK
AP live
Cam up 90
```

### Diagnostics Screen
```
DIAGNOSTICS
Up 1234s
Heap 245760
Tx/Rx 42/21
```

---

## Tactical Command Set

9 selectable commands, mapped to `CommandType` enum values 1–9:

| Index | CommandType | Full Name | OLED Label |
|-------|-------------|-----------|------------|
| 0 | MissionCompleted | Mission completed | Mission complete |
| 1 | NeedBackup | Need backup | Need backup |
| 2 | EnemySpotted | Enemy spotted | Enemy spotted |
| 3 | AreaNotSafe | Area not safe | Area not safe |
| 4 | SosImmediateHelp | SOS - Need immediate help | SOS:Immed.help |
| 5 | Injured | I am injured | I am injured |
| 6 | UnderAttack | Under attack | Under attack |
| 7 | SharingLocation | Sharing my location | Share location |
| 8 | HoldingPosition | Holding position | Holding position |

**Interaction:**
- **OLED CommandMenu:** NAV short press scrolls through all 9. SOS short press sends selected.
- **Web portal:** 9 buttons + Clear button. POST `/api/command?index=N` (1–9 send, 0 clear).
- **Long SOS press:** Always sends SOS Immediate Help (index 5), regardless of selection.
- **Auto-expire:** Commands clear after 15 seconds if transmitted successfully.

---

## Network & Communication

### HaLow UART Protocol (TX from XIAO)

All messages are newline-terminated JSON:

```json
{"type":"heartbeat","device":"MIL-A1B2C3","ts_ms":12345}
{"type":"telemetry","device":"MIL-A1B2C3","ts_ms":12345,"hr":72,"spo2":98,"valid":1,"sim":0,"gps_valid":1,"lat":12.345678,"lon":98.765432}
{"type":"command","device":"MIL-A1B2C3","ts_ms":12345,"cmd":"Enemy spotted","gps_valid":1,"lat":12.345678,"lon":98.765432}
```

### HaLow UART Protocol (RX to XIAO)

Any line containing `READY`, `PONG`, or `LINK_UP` updates the heartbeat timer. Optional `RSSI:-45` token updates RSSI.

```
READY
LINK_UP RSSI:-62
PONG
```

### WiFi Access Point

| Parameter | Value |
|---|---|
| SSID | `MilSurveillance` |
| Password | `Monitor123` |
| IP | `192.168.4.1` |
| Subnet | `255.255.255.0` |

---

## Web Portal API

Connect to `MilSurveillance` WiFi, then open `http://192.168.4.1`.

| Endpoint | Method | Description |
|---|---|---|
| `/` | GET | Full HTML dashboard ("Military Surveillance") |
| `/api/status` | GET | JSON system snapshot |
| `/api/command?index=N` | POST | Send command (1–9) or clear (0) |
| `/api/camera/pan?value=N` | POST | Set camera pan angle (0–180°) |

### Status JSON Fields

```json
{
  "deviceId": "MIL-A1B2C3",
  "heartRate": 72,
  "spo2": 98,
  "sensorMeta": "Sensor live",
  "networkState": "LINK",
  "activeCmd": "Enemy spotted",
  "activeCmdIndex": 3,
  "selectedCmd": 2,
  "cmdSentCount": 1,
  "portalActive": 1,
  "portalIp": "192.168.4.1",
  "portalSsid": "MilSurveillance",
  "cameraReachable": 1,
  "cameraPan": 90,
  "cameraStreamUrl": "http://192.168.4.2:81/stream",
  "messagesTx": 42,
  "messagesRx": 21,
  "uptimeMs": 30000,
  "heap": 245760,
  "gpsValid": 1,
  "gpsLat": 12.345678,
  "gpsLon": 98.765432
}
```

---

## ESP32-CAM Node

Separate firmware in `esp32cam_node/`. AI Thinker ESP32-CAM board.

### Architecture
- **WiFi STA** mode: joins `MilSurveillance` AP at static IP `192.168.4.2`
- **esp_http_server**: Two HTTP servers (ESP-IDF native, same as Arduino CameraWebServer example)
  - Port 80: Control server (`/`, `/status`, `/control?pan=N`, `/health`)
  - Port 81: Stream server (`/stream` — MJPEG multipart chunked)
- **Servo**: Pan servo on GPIO 13 via ESP32Servo library (0–180°, 50 Hz PWM)
- **Camera**: OV2640 via `esp_camera`, VGA (PSRAM) or QVGA (no PSRAM), JPEG

### Status JSON (from camera)

```json
{"ok":true,"pan":90,"stream":"http://192.168.4.2:81/stream","wifi":"up"}
```

### Camera Pin Map (AI Thinker)

| Function | GPIO |
|----------|------|
| D0–D7 | 5, 18, 19, 21, 36, 39, 34, 35 |
| XCLK | 0 |
| PCLK | 22 |
| VSYNC | 25 |
| HREF | 23 |
| SDA | 26 |
| SCL | 27 |
| PWDN | 32 |
| RESET | -1 (not connected) |
| Servo | 13 |

### Flashing ESP32-CAM
1. Connect GPIO0 to GND (jumper)
2. Power cycle / press RST
3. `pio run -e esp32cam --target upload` (in `esp32cam_node/`)
4. **Remove GPIO0–GND jumper**
5. Press RST to boot normally

---

## Known Issues & Notes

### 1. Device ID uses only 24 bits of MAC
`seedDeviceId()` uses bottom 24 bits of EFuse MAC → `MIL-XXXXXX`. Sufficient for small deployments.

### 2. UiManager constructor hardcodes `&Wire`
The `TwoWire&` parameter of `begin()` is silently ignored. Functionally harmless since Wire is initialized before `begin()`.

### 3. PortalManager pre-lock read (benign race)
`portalState()` / `cameraState()` read into a local variable before acquiring the mutex, then overwrite inside the lock. Benign on Xtensa (aligned struct copy not interrupted at this priority).

### 4. I2C bus shared between tasks
SensorManager (priority 2) and UiManager (priority 1) share the Wire bus from different FreeRTOS tasks. The ESP32 Arduino Wire library (framework v2.x+) has an internal mutex that makes this thread-safe.

### 5. SparkFun library internal buffer size
The SparkFun MAX3010x library has `STORAGE_SIZE = 4` (internal circular buffer). At 25 Hz effective rate with 100 ms read interval, ~2–3 samples per read fits within this buffer. If the sensor task is delayed (e.g. by a higher-priority task), some samples may be dropped. Beat detection and SpO2 calculations degrade gracefully.

### 6. SpO2 is an estimation, not medical-grade
The AC/DC ratio method with Beer-Lambert linear approximation (`SpO2 ≈ 110 − 25R`) provides approximate values. This is a field monitor, not a certified medical device. For medical accuracy, a calibrated lookup table specific to the sensor module is required.

### 7. GPS fix loss detection
When Neo-6M loses fix, $GPRMC status field changes from 'A' to 'V'. The parser checks status before attempting to extract lat/lon fields, so `valid` correctly becomes `false` even when lat/lon fields are empty.

### 8. Network queue depth is 10
If the HaLow module is slow, the outbound queue can fill. `enqueueTelemetry`/`enqueueCommand` return `false` and `networkErrors` increment. Visible on the Diagnostics screen.

### 9. Camera boot-loop with GPIO0 jumper
After flashing the ESP32-CAM, the GPIO0–GND jumper **must** be removed before pressing RST. Leaving it connected keeps the chip in download mode, causing repeating garbage on serial.

---

*Generated 2026-03-31 — Military Surveillance Field Monitor v2.0*
