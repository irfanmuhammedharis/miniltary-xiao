# XIAO Military Field Monitor — Test Plan & Results

**Date:** 2026-03-31
**Platform:** Seeed XIAO ESP32S3 / PlatformIO
**Test Framework:** Unity (ThrowTheSwitch)

---

## 1. Test Strategy

The firmware runs on an embedded target (ESP32S3) with hardware peripherals (I2C sensor, OLED, UART, WiFi, GPIO buttons). Testing is split into layers:

| Layer | What is Tested | Method | Hardware Required |
|-------|---------------|--------|-------------------|
| **A — Native Unit Tests** | Pure-logic modules: AlertManager, AppTypes, ButtonManager | Host-PC binary via Unity + GCC MinGW | No |
| **B — Build Verification** | Full firmware compiles without errors/warnings | `pio run -e seeed_xiao_esp32s3` | No |
| **C — On-Device Integration** | I2C sensor, OLED display, WiFi AP, UART, web portal | Manual verification with hardware | Yes |
| **D — System / Field Tests** | End-to-end multi-node operation (camera, HaLow, range) | Manual field operation | Full hardware kit |

Layers A and B are automated and executed below. Layers C and D require physical hardware and are documented as manual test procedures.

---

## 2. Layer A — Native Unit Tests (Automated)

### 2.1 Modules Under Test

These three modules have **zero hardware dependencies** in their logic path and can be compiled and run on a host PC:

- **AlertManager** — stateless alert state machine (trigger, transmit, expire, clear)
- **AppTypes** — enum-to-string conversion functions (`toString()`)
- **ButtonManager** — GPIO debounce + short/long press detection (mocked `digitalRead`/`millis`)

### 2.2 Test Environment

| Component | Value |
|-----------|-------|
| Compiler | MinGW GCC 5.1.0 (i686-posix-dwarf) |
| Standard | C++14 (mock AppConfig.hpp shadows C++17 nested namespace) |
| Test Framework | Unity 2.6.1 |
| Host OS | Windows 11 |

### 2.3 How to Run

```bash
# From the project root:
GCC="$HOME/.platformio/packages/toolchain-gccmingw32/bin/g++.exe"
UNITY=".pio/libdeps/native/Unity/src"
MOCK="test/native/mock"

$GCC -std=c++14 \
  -I $MOCK -I- -I $MOCK -I include -I $UNITY \
  -DAPP_ENABLE_SENSOR_SIMULATION=0 \
  src/AlertManager.cpp src/AppTypes.cpp src/ButtonManager.cpp \
  $UNITY/unity.c test/test_logic/test_main.cpp \
  -o .pio/test_runner.exe

PATH="$HOME/.platformio/packages/toolchain-gccmingw32/bin:$PATH" \
  .pio/test_runner.exe
```

### 2.4 Test Cases — AlertManager (15 cases)

| ID | Test | Verifies |
|----|------|----------|
| TC-AM-01 | `trigger()` sets Low level | Alert level transitions |
| TC-AM-02 | `trigger()` sets High level | Alert level transitions |
| TC-AM-03 | `trigger()` sets `pendingTransmission = true` | Transmission queuing |
| TC-AM-04 | `trigger()` records timestamp | Timing correctness |
| TC-AM-05 | `trigger()` preserves `sentCount` | No side-effect on counter |
| TC-AM-06 | `markTransmitted()` clears pending flag | Transmission ack |
| TC-AM-07 | `markTransmitted()` increments `sentCount` when pending | Counter accuracy |
| TC-AM-08 | `markTransmitted()` does NOT increment when not pending | Double-ack guard |
| TC-AM-09 | `clearIfExpired()` blocked while `pendingTransmission=true` | No premature expiry |
| TC-AM-10 | `clearIfExpired()` does not expire before 15 000 ms | Hold-time boundary (< threshold) |
| TC-AM-11 | `clearIfExpired()` expires at exactly 15 000 ms | Hold-time boundary (= threshold) |
| TC-AM-12 | `clearIfExpired()` no-op when already `None` | Idempotency |
| TC-AM-13 | `clear()` immediately sets `None` | Manual clear |
| TC-AM-14 | `clear()` clears pending flag | Manual clear completeness |
| TC-AM-15 | `clear()` updates timestamp | Timing correctness |

### 2.5 Test Cases — AppTypes toString() (11 cases)

| ID | Test | Expected String |
|----|------|-----------------|
| TC-AT-01 | `UiScreen::Home` | `"HOME"` |
| TC-AT-02 | `UiScreen::Network` | `"NET"` |
| TC-AT-03 | `UiScreen::Alert` | `"ALERT"` |
| TC-AT-04 | `UiScreen::Diagnostics` | `"DIAG"` |
| TC-AT-05 | `AlertLevel::None` | `"NONE"` |
| TC-AT-06 | `AlertLevel::Low` | `"LOW"` |
| TC-AT-07 | `AlertLevel::High` | `"HIGH"` |
| TC-AT-08 | `NetworkState::Booting` | `"BOOT"` |
| TC-AT-09 | `NetworkState::WaitingForModule` | `"WAIT"` |
| TC-AT-10 | `NetworkState::LinkUp` | `"LINK"` |
| TC-AT-11 | `NetworkState::Degraded` | `"DEGR"` |

### 2.6 Test Cases — ButtonManager (7 cases)

Timing constants: debounce = 35 ms, long-press = 1200 ms.

| ID | Test | Verifies |
|----|------|----------|
| TC-BM-01 | No event when no button pressed | Quiescent state |
| TC-BM-02 | No event within debounce window | Bounce rejection |
| TC-BM-03 | NAV short press → `ShortPress/Navigation` | Short-press detection + ID |
| TC-BM-04 | SOS short press → `ShortPress/Sos` | Second button independence |
| TC-BM-05 | NAV hold ≥ 1200 ms → `LongPress` | Long-press threshold |
| TC-BM-06 | Long press fires exactly once | `longPressReported` guard |
| TC-BM-07 | Release after long press does NOT fire short press | No double-event |

### 2.7 Results — PASS (33/33)

```
test_alert_trigger_sets_low_level:PASS
test_alert_trigger_sets_high_level:PASS
test_alert_trigger_sets_pending:PASS
test_alert_trigger_updates_timestamp:PASS
test_alert_trigger_preserves_sent_count:PASS
test_alert_mark_transmitted_clears_pending:PASS
test_alert_mark_transmitted_increments_count:PASS
test_alert_mark_transmitted_no_increment_when_not_pending:PASS
test_alert_no_expire_while_pending:PASS
test_alert_no_expire_before_hold_time:PASS
test_alert_expires_at_hold_time:PASS
test_alert_no_change_when_already_none:PASS
test_alert_clear_sets_none:PASS
test_alert_clear_clears_pending:PASS
test_alert_clear_updates_timestamp:PASS
test_tostring_screen_home:PASS
test_tostring_screen_network:PASS
test_tostring_screen_alert:PASS
test_tostring_screen_diagnostics:PASS
test_tostring_alert_none:PASS
test_tostring_alert_low:PASS
test_tostring_alert_high:PASS
test_tostring_network_booting:PASS
test_tostring_network_waiting:PASS
test_tostring_network_linkup:PASS
test_tostring_network_degraded:PASS
test_button_no_event_initially:PASS
test_button_no_event_within_debounce:PASS
test_button_nav_short_press:PASS
test_button_sos_short_press:PASS
test_button_nav_long_press:PASS
test_button_long_press_fires_only_once:PASS
test_button_no_short_press_after_long_press:PASS
-----------------------
33 Tests 0 Failures 0 Ignored
OK
```

---

## 3. Layer B — Build Verification (Automated)

| Check | Result |
|-------|--------|
| `pio run -e seeed_xiao_esp32s3` | **SUCCESS** (28.96 s) |
| RAM usage | 14.5% (47 352 / 327 680 bytes) |
| Flash usage | 28.8% (964 053 / 3 342 336 bytes) |
| Compiler warnings | None |

---

## 4. Layer C — On-Device Integration Tests (Manual)

These require the XIAO ESP32S3 board with peripherals connected.

### 4.1 I2C Sensor (Pulse Oximeter — DFRobot 0x57)

| ID | Procedure | Expected Result |
|----|-----------|-----------------|
| TC-HW-01 | Power on with sensor connected. Wait 10 s. Check serial log. | `[sensor] backend=dfrobot detected=yes ready=yes` within 3 s. After 8 s warmup, `[diag]` lines show `hr=` and `spo2=` non-zero. |
| TC-HW-02 | Power on WITHOUT sensor connected. | `[sensor] detected=no ready=no`. OLED Home screen shows "Sensor not seen". |
| TC-HW-03 | Disconnect sensor after boot (hot unplug). | Telemetry transitions to `valid=false`. OLED Home shows `HR 0 bpm`. `sensorErrors` counter increments. |

### 4.2 OLED Display (SSD1306 0x3C)

| ID | Procedure | Expected Result |
|----|-----------|-----------------|
| TC-HW-04 | Power on with OLED connected. | Init splash ("HaLow Telemetry / Init complete") for ~1 s, then Home screen renders. |
| TC-HW-05 | Power on WITHOUT OLED. | Serial log: `[ui] OLED not detected, using serial fallback`. Serial prints `[ui]` status every 2 s. |
| TC-HW-06 | Press NAV button repeatedly. | OLED cycles: Home → Network → Alert → Diagnostics → Home. |
| TC-HW-07 | Long-press NAV button. | OLED jumps directly to Diagnostics screen. |

### 4.3 Buttons

| ID | Procedure | Expected Result |
|----|-----------|-----------------|
| TC-HW-08 | Short-press SOS button. | Alert screen shows "Level LOW", "Pending yes". Serial log: `[halow-tx] {"type":"alert",...,"level":"LOW"}`. |
| TC-HW-09 | Long-press SOS button (hold > 1.2 s). | Alert screen shows "Level HIGH". LED goes solid HIGH. |
| TC-HW-10 | Wait 15 s after SOS press (no re-press). | Alert auto-expires to "Level NONE". LED returns to blinking. |

### 4.4 WiFi Access Point & Web Portal

| ID | Procedure | Expected Result |
|----|-----------|-----------------|
| TC-HW-11 | Scan WiFi from phone/laptop. | SSID `XIAO-Surveillance` visible. Connect with password `Monitor123`. |
| TC-HW-12 | Browse to `http://192.168.4.1`. | Dashboard loads with device ID, telemetry, camera feed area, SOS buttons, servo slider. |
| TC-HW-13 | `GET /api/status` from browser/curl. | Valid JSON with all documented fields: `deviceId`, `heartRate`, `spo2`, `networkState`, etc. |
| TC-HW-14 | `POST /api/sos?level=high` via curl. | Response `{"ok":true}`. Dashboard shows HIGH alert. LED goes solid. |
| TC-HW-15 | `POST /api/sos?level=clear` via curl. | Response `{"ok":true}`. Alert clears. |
| TC-HW-16 | `POST /api/camera/pan?value=45` via curl. | Response `{"ok":true,"queued":true,"pan":45}`. |
| TC-HW-17 | Pan slider dragged in browser. | Slider does not snap back during drag (isDragging lockout works). Value updates after release. |

### 4.5 HaLow UART (Network Module)

| ID | Procedure | Expected Result |
|----|-----------|-----------------|
| TC-HW-18 | Connect USB-UART to D6/D7. Monitor TX output. | Heartbeat JSON every 2 s. Telemetry JSON every 1 s. |
| TC-HW-19 | Send `READY\n` on RX line. | Serial log: `[halow-rx] READY`. Network screen shows "State LINK". |
| TC-HW-20 | Send `LINK_UP RSSI:-55\n` on RX line. | RSSI value updates. Network state stays LinkUp. |
| TC-HW-21 | Stop sending anything for 8+ seconds. | Network state transitions to "DEGR" (Degraded). |

### 4.6 ESP32-CAM Integration

| ID | Procedure | Expected Result |
|----|-----------|-----------------|
| TC-HW-22 | Power ESP32-CAM, let it join `XIAO-Surveillance`. | Dashboard shows "Camera: Reachable". Stream appears in `<img>` tag. |
| TC-HW-23 | Send pan command from dashboard. | Camera servo moves. Pan readout updates on dashboard. |
| TC-HW-24 | Power off ESP32-CAM. | Within ~3 s (poll interval), dashboard shows "Camera: No response". |

---

## 5. Layer D — System / Field Tests (Manual)

| ID | Procedure | Expected Result |
|----|-----------|-----------------|
| TC-FLD-01 | Run full system for 1 hour continuous. Monitor heap on Diagnostics screen. | Heap stays stable (no leak). Uptime increments steadily. No watchdog resets. |
| TC-FLD-02 | Walk 100 m from HaLow module. Observe network state. | If HaLow link holds: state=LinkUp, telemetry continues. If out of range: state=Degraded within 8 s. |
| TC-FLD-03 | Trigger SOS while network is Degraded. | `pendingTransmission=true` persists. When link restores, alert is transmitted (retry logic in networkTask). |
| TC-FLD-04 | Connect 2+ WiFi clients to AP simultaneously. Open dashboard on both. | Both dashboards refresh independently. No crashes or AP resets. |

---

## 6. Summary

| Layer | Tests | Result |
|-------|-------|--------|
| A — Native Unit Tests | 33 | **33 PASS, 0 FAIL** |
| B — Build Verification | 1 | **SUCCESS** (RAM 14.5%, Flash 28.8%) |
| C — On-Device Integration | 24 | Manual — requires hardware |
| D — System / Field Tests | 4 | Manual — requires full kit |
| **Total** | **62** | **34 automated PASS** |

All automated tests pass. No issues found in the pure-logic modules or the build. The firmware is within comfortable resource limits (14.5% RAM, 28.8% Flash).
