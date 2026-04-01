#include "UiManager.hpp"

namespace app {

UiManager::UiManager()
    : display_(config::kOledWidth, config::kOledHeight, &Wire, -1) {}

void UiManager::begin(TwoWire& wire) {
    (void)wire;
    available_ =
        display_.begin(SSD1306_SWITCHCAPVCC, config::kOledAddress, true, false);

    if (!available_) {
        Serial.println("[ui] OLED not detected, using serial fallback");
        return;
    }

    display_.clearDisplay();
    display_.setTextColor(SSD1306_WHITE);
    display_.setTextSize(1);
    display_.setCursor(0, 0);
    display_.println("Mil-Surveillance");
    display_.println("Init complete");
    display_.display();
}

bool UiManager::available() const { return available_; }

void UiManager::render(const SystemSnapshot& snapshot) {
    if (!available_) {
        renderConsoleFallback(snapshot);
        return;
    }

    display_.clearDisplay();
    display_.setCursor(0, 0);
    display_.setTextSize(1);

    switch (snapshot.ui.screen) {
        case UiScreen::Home:          renderHome(snapshot);          break;
        case UiScreen::CommandMenu:   renderCommandMenu(snapshot);   break;
        case UiScreen::Network:       renderNetwork(snapshot);       break;
        case UiScreen::ActiveCommand: renderActiveCommand(snapshot); break;
        case UiScreen::Diagnostics:   default:
            renderDiagnostics(snapshot); break;
    }

    display_.display();
}

// ---------------------------------------------------------------------------
// Home — HR, SpO2, GPS coords
// Line 0: "HOME  HR:72 SpO2:98%"  (21 chars)
// Line 1:  "GPS:12.3456N 98.765E"   (≤21)
// Line 2:  (empty or GPS no-fix)
// Line 3:  "Sensor:live  [SIM]"
// ---------------------------------------------------------------------------
void UiManager::renderHome(const SystemSnapshot& snapshot) {
    // Line 0: header + quick telemetry (show -- when no finger)
    if (snapshot.telemetry.valid) {
        display_.print("HR:");
        display_.print(snapshot.telemetry.heartRateBpm);
        display_.print("bpm SpO2:");
        display_.print(snapshot.telemetry.spo2Percent);
        display_.println('%');
    } else {
        display_.println("HOME  HR:-- SpO2:--%");
    }

    // Lines 1–2: GPS
    if (snapshot.gps.valid) {
        float lat = snapshot.gps.latitudeDeg;
        float lon = snapshot.gps.longitudeDeg;
        const char latDir = (lat >= 0) ? 'N' : 'S';
        const char lonDir = (lon >= 0) ? 'E' : 'W';
        if (lat < 0) lat = -lat;
        if (lon < 0) lon = -lon;

        char latBuf[12]{};
        char lonBuf[12]{};
        // dtostrf: (value, width, decimals, buf)
        dtostrf(lat, 7, 4, latBuf);
        dtostrf(lon, 7, 4, lonBuf);

        display_.print(latBuf);
        display_.print(latDir);
        display_.print(' ');
        display_.print(lonBuf);
        display_.println(lonDir);
        display_.println();  // blank line 2
    } else {
        display_.println("GPS: No fix");
        display_.println();
    }

    // Line 3: sensor status
    if (snapshot.telemetry.simulated) {
        display_.print("Sensor:SIM");
    } else if (!snapshot.telemetry.sensorDetected) {
        display_.print("Sensor:NOT FOUND");
    } else if (!snapshot.telemetry.valid) {
        display_.print("Place finger...");
    } else {
        display_.print("Sensor:live");
    }
    display_.println();
}

// ---------------------------------------------------------------------------
// CommandMenu — OS-style scrollable list with inverse-video selection
//
// 128×32 px = 4 text rows of 8 px each (font 6×8, ~21 chars/row)
//
//   Row 0-2  : 3 visible commands (selected = full-width white bar, black text)
//   px 23    : thin separator line
//   Row 3    : "^3/9v  SOS=SEND"  (scroll pos + action hint)
//
// Viewport scrolls so the selected item always stays visible.
// ---------------------------------------------------------------------------
void UiManager::renderCommandMenu(const SystemSnapshot& snapshot) {
    const uint8_t sel   = snapshot.selectedCommandIndex;  // 0–8
    const uint8_t total = config::kCommandCount;
    constexpr uint8_t kVisibleRows = 3;

    // Compute the top of the visible window
    uint8_t topIdx = 0;
    if (sel >= kVisibleRows) topIdx = sel - kVisibleRows + 1;
    // Guard unsigned underflow: only clamp when there are enough items
    if (total >= kVisibleRows && topIdx + kVisibleRows > total)
        topIdx = total - kVisibleRows;

    // ── Rows 0-2: command list ────────────────────────────────────
    for (uint8_t row = 0; row < kVisibleRows; row++) {
        const uint8_t idx = topIdx + row;
        const auto    cmd = static_cast<CommandType>(idx + 1U);
        const int16_t y   = static_cast<int16_t>(row * 8);

        if (idx == sel) {
            display_.fillRect(0, y, 128, 8, SSD1306_WHITE);
            display_.setTextColor(SSD1306_BLACK);
            display_.setCursor(0, y);
            display_.print('>');             // '>' = selected marker (printable)
        } else {
            display_.setTextColor(SSD1306_WHITE);
            display_.setCursor(0, y);
            display_.print(' ');
        }

        display_.print(commandOledLabel(cmd));
        display_.setTextColor(SSD1306_WHITE);
    }

    // ── Separator line (px row 23) ────────────────────────────────
    display_.drawLine(0, 23, 127, 23, SSD1306_WHITE);

    // ── Row 3: status bar  "^3/9v  SOS=SEND" ─────────────────────
    display_.setCursor(0, 24);
    display_.print(sel > 0           ? '^' : ' ');  // up indicator
    display_.print(sel + 1);
    display_.print('/');
    display_.print(total);
    display_.print(sel < total - 1U  ? 'v' : ' ');  // down indicator
    display_.print(" SEL=SEND");
}

// ---------------------------------------------------------------------------
// ActiveCommand — full-screen confirmation when a command is sent
//
// 128×32 px (4 rows × 8 px, font 6×8, ~21 chars/row)
//
//   Row 0 (inverted bar): ">> CMD SENT #N <<"
//   Row 1:  first 21 chars of label
//   Row 2:  remaining chars (or blank)
//   Row 3:  "NAV=back  SOS=resend"
// ---------------------------------------------------------------------------
void UiManager::renderActiveCommand(const SystemSnapshot& snap) {
    // Command may have expired between screen switch and render — fall back
    if (snap.command.activeCommand == CommandType::None) {
        renderHome(snap);
        return;
    }

    const char* label = toString(snap.command.activeCommand);
    const size_t len  = strlen(label);

    // Row 0: inverted header bar
    display_.fillRect(0, 0, 128, 8, SSD1306_WHITE);
    display_.setTextColor(SSD1306_BLACK);
    display_.setCursor(0, 0);
    display_.print(">> CMD SENT #");
    display_.print(static_cast<unsigned int>(snap.command.sentCount));
    display_.setTextColor(SSD1306_WHITE);

    // Rows 1–2: command label, wrap at 21 chars
    display_.setCursor(0, 8);
    if (len <= 21) {
        display_.println(label);
        // Row 2 blank
    } else {
        char line1[22]{};
        strncpy(line1, label, 21);
        line1[21] = '\0';
        display_.println(line1);
        display_.setCursor(0, 16);
        display_.print(label + 21);
    }

    // Row 3: hint
    display_.setCursor(0, 24);
    display_.print("UP=back  SEL=resend");
}

// ---------------------------------------------------------------------------
// Network — state, AP, camera
// ---------------------------------------------------------------------------
void UiManager::renderNetwork(const SystemSnapshot& snapshot) {
    display_.println("NETWORK");
    display_.print("State ");
    display_.println(toString(snapshot.network.state));
    display_.print("AP ");
    display_.println(snapshot.portal.active ? "live" : "off");
    display_.print("Cam ");
    display_.print(snapshot.camera.reachable ? "up " : "dn ");
    display_.println(snapshot.camera.panDegrees);
}

// ---------------------------------------------------------------------------
// Diagnostics — uptime, heap, tx/rx
// ---------------------------------------------------------------------------
void UiManager::renderDiagnostics(const SystemSnapshot& snapshot) {
    display_.println("DIAGNOSTICS");
    display_.print("Up ");
    display_.print(snapshot.diagnostics.uptimeMs / 1000U);
    display_.println("s");
    display_.print("Heap ");
    display_.println(snapshot.diagnostics.freeHeapBytes);
    display_.print("Tx/Rx ");
    display_.print(snapshot.network.messagesSent);
    display_.print('/');
    display_.println(snapshot.network.messagesReceived);
}

// ---------------------------------------------------------------------------
// Serial fallback (no OLED)
// ---------------------------------------------------------------------------
void UiManager::renderConsoleFallback(const SystemSnapshot& snapshot) {
    const uint32_t nowMs = millis();
    if ((nowMs - lastConsoleRenderMs_) < 2000U) return;
    lastConsoleRenderMs_ = nowMs;

    Serial.printf(
        "[ui] screen=%s hr=%u spo2=%u net=%s cmd=%s "
        "gps=%s heap=%lu\n",
        toString(snapshot.ui.screen),
        static_cast<unsigned int>(snapshot.telemetry.heartRateBpm),
        static_cast<unsigned int>(snapshot.telemetry.spo2Percent),
        toString(snapshot.network.state),
        toString(snapshot.command.activeCommand),
        snapshot.gps.valid ? "fix" : "no-fix",
        static_cast<unsigned long>(snapshot.diagnostics.freeHeapBytes));
}

}  // namespace app
