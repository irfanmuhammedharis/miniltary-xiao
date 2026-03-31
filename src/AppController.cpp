#include "AppController.hpp"

#include <Wire.h>

#include "AppConfig.hpp"

namespace app {

// ---------------------------------------------------------------------------
// Initialisation
// ---------------------------------------------------------------------------
void AppController::begin() {
    Serial.begin(config::kUsbSerialBaud);
    const uint32_t waitStart = millis();
    while (!Serial && (millis() - waitStart) < 2500U) { yield(); }

    pinMode(config::kLedPin, OUTPUT);
    digitalWrite(config::kLedPin, LOW);

    seedDeviceId();

    systemState_.begin();
    systemState_.setDeviceId(deviceId_);
    systemState_.setSelectedCommandIndex(selectedCommandIndex_);

    Wire.begin(config::kI2cSdaPin, config::kI2cSclPin);
    Wire.setClock(config::kI2cFrequencyHz);
    scanI2CBus();

    buttonManager_.begin();
    sensorManager_.begin(Wire);
    uiManager_.begin(Wire);
    systemState_.setOledAvailable(uiManager_.available());

    gpsManager_.begin();

    networkManager_.begin(deviceId_);
    systemState_.updateNetwork(networkManager_.status());

    portalManager_.begin(
        deviceId_, systemState_,
        [this](const CommandType cmd, const uint32_t nowMs) {
            sendCommand(cmd, nowMs);
        },
        [this](const uint32_t nowMs) { clearCommand(nowMs); });
    systemState_.updatePortal(portalManager_.portalState());
    systemState_.updateCamera(portalManager_.cameraState());

    createTask(inputTaskEntry,       "InputTask",  4096, 2, inputTaskHandle_);
    createTask(sensorTaskEntry,      "SensorTask", 4096, 2, sensorTaskHandle_);
    createTask(networkTaskEntry,     "NetworkTask",4096, 3, networkTaskHandle_);
    createTask(portalTaskEntry,      "PortalTask", 8192, 2, portalTaskHandle_);
    createTask(cameraTaskEntry,      "CameraTask", 6144, 2, cameraTaskHandle_);
    createTask(uiTaskEntry,          "UiTask",     4096, 1, uiTaskHandle_);
    createTask(diagnosticsTaskEntry, "DiagTask",   4096, 1, diagnosticsTaskHandle_);
    createTask(gpsTaskEntry,         "GpsTask",    4096, 2, gpsTaskHandle_);

    Serial.printf("[app] device=%s boot complete\n", deviceId_);
}

void AppController::run() { vTaskDelay(pdMS_TO_TICKS(1000)); }

// ---------------------------------------------------------------------------
// Task entry trampolines
// ---------------------------------------------------------------------------
void AppController::inputTaskEntry      (void* ctx) { static_cast<AppController*>(ctx)->inputTask(); }
void AppController::sensorTaskEntry     (void* ctx) { static_cast<AppController*>(ctx)->sensorTask(); }
void AppController::networkTaskEntry    (void* ctx) { static_cast<AppController*>(ctx)->networkTask(); }
void AppController::portalTaskEntry     (void* ctx) { static_cast<AppController*>(ctx)->portalTask(); }
void AppController::cameraTaskEntry     (void* ctx) { static_cast<AppController*>(ctx)->cameraTask(); }
void AppController::uiTaskEntry         (void* ctx) { static_cast<AppController*>(ctx)->uiTask(); }
void AppController::diagnosticsTaskEntry(void* ctx) { static_cast<AppController*>(ctx)->diagnosticsTask(); }
void AppController::gpsTaskEntry        (void* ctx) { static_cast<AppController*>(ctx)->gpsTask(); }

// ---------------------------------------------------------------------------
// Tasks
// ---------------------------------------------------------------------------
void AppController::inputTask() {
    TickType_t lastWake = xTaskGetTickCount();
    for (;;) {
        ButtonEvent event{};
        const uint32_t nowMs = millis();
        while (buttonManager_.poll(nowMs, event)) {
            handleButtonEvent(event);
        }
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(config::kInputTaskPeriodMs));
    }
}

void AppController::sensorTask() {
    TickType_t lastWake = xTaskGetTickCount();
    uint32_t lastReportMs = 0;
    for (;;) {
        const uint32_t nowMs = millis();

        // Fast loop: drain MAX30102 FIFO and process samples every 100 ms
        const TelemetryData tele = sensorManager_.sample(nowMs);
        systemState_.updateTelemetry(tele);

        // Slow loop: enqueue to network every kSensorTaskPeriodMs (1 s)
        if ((nowMs - lastReportMs) >= config::kSensorTaskPeriodMs) {
            lastReportMs = nowMs;
            if (!tele.valid) systemState_.incrementSensorError();

            const GpsData gps = systemState_.snapshot().gps;
            if (!networkManager_.enqueueTelemetry(tele, nowMs, deviceId_, gps)) {
                systemState_.incrementNetworkError();
            }
        }

        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(config::kSensorReadPeriodMs));
    }
}

void AppController::networkTask() {
    TickType_t lastWake = xTaskGetTickCount();
    for (;;) {
        const uint32_t nowMs = millis();
        networkManager_.tick(nowMs);
        systemState_.updateNetwork(networkManager_.status());

        const SystemSnapshot snap = systemState_.snapshot();

        // Retry pending command transmission
        if (snap.command.pendingTransmission &&
            snap.command.activeCommand != CommandType::None) {
            if (networkManager_.enqueueCommand(snap.command.activeCommand,
                                               nowMs, deviceId_, snap.gps)) {
                systemState_.updateCommand(
                    commandManager_.markTransmitted(snap.command));
            } else {
                systemState_.incrementNetworkError();
            }
        }

        // Auto-expire old commands
        const CommandState refreshed =
            commandManager_.clearIfExpired(snap.command, nowMs);
        if (refreshed.activeCommand != snap.command.activeCommand ||
            refreshed.pendingTransmission != snap.command.pendingTransmission) {
            systemState_.updateCommand(refreshed);
            // Return to Home screen when command expires
            if (refreshed.activeCommand == CommandType::None) {
                systemState_.setUiScreen(UiScreen::Home);
            }
        }

        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(config::kNetworkTaskPeriodMs));
    }
}

void AppController::uiTask() {
    TickType_t lastWake = xTaskGetTickCount();
    for (;;) {
        uiManager_.render(systemState_.snapshot());
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(config::kUiTaskPeriodMs));
    }
}

void AppController::portalTask() {
    TickType_t lastWake = xTaskGetTickCount();
    for (;;) {
        const uint32_t nowMs = millis();
        portalManager_.tick(nowMs);
        systemState_.updatePortal(portalManager_.portalState());
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(config::kPortalTaskPeriodMs));
    }
}

void AppController::cameraTask() {
    TickType_t lastWake = xTaskGetTickCount();
    for (;;) {
        const uint32_t nowMs = millis();
        portalManager_.serviceCamera(nowMs);
        systemState_.updateCamera(portalManager_.cameraState());
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(config::kCameraTaskPeriodMs));
    }
}

void AppController::gpsTask() {
    TickType_t lastWake = xTaskGetTickCount();
    for (;;) {
        gpsManager_.tick();
        systemState_.updateGps(gpsManager_.data());
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(config::kGpsTaskPeriodMs));
    }
}

void AppController::diagnosticsTask() {
    TickType_t lastWake = xTaskGetTickCount();
    bool ledState = false;
    for (;;) {
        const uint32_t nowMs = millis();
        systemState_.updateDiagnostics(nowMs, ESP.getFreeHeap());
        const SystemSnapshot snap = systemState_.snapshot();

        if (snap.command.activeCommand == CommandType::SosImmediateHelp ||
            snap.command.activeCommand == CommandType::UnderAttack) {
            digitalWrite(config::kLedPin, HIGH);  // solid on for urgent commands
        } else {
            ledState = !ledState;
            digitalWrite(config::kLedPin, ledState ? HIGH : LOW);
        }

        Serial.printf(
            "[diag] device=%s up=%lus screen=%s hr=%u spo2=%u net=%s "
            "tx=%lu rx=%lu cmd=%s gps=%s heap=%lu\n",
            snap.deviceId,
            static_cast<unsigned long>(snap.diagnostics.uptimeMs / 1000U),
            toString(snap.ui.screen),
            static_cast<unsigned int>(snap.telemetry.heartRateBpm),
            static_cast<unsigned int>(snap.telemetry.spo2Percent),
            toString(snap.network.state),
            static_cast<unsigned long>(snap.network.messagesSent),
            static_cast<unsigned long>(snap.network.messagesReceived),
            toString(snap.command.activeCommand),
            snap.gps.valid ? "fix" : "no-fix",
            static_cast<unsigned long>(snap.diagnostics.freeHeapBytes));

        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(config::kDiagnosticsTaskPeriodMs));
    }
}

// ---------------------------------------------------------------------------
// Input handling
// ---------------------------------------------------------------------------
void AppController::handleButtonEvent(const ButtonEvent& event) {
    systemState_.incrementButtonEvents();
    const SystemSnapshot snap = systemState_.snapshot();

    // ── Up button ────────────────────────────────────────────────────────────
    if (event.button == ButtonId::Up) {
        if (event.type == ButtonEventType::LongPress) {
            // Long Up → return to Home
            systemState_.setUiScreen(UiScreen::Home);
        } else {
            // Short Up → switch to CommandMenu if not already there, then scroll up
            if (snap.ui.screen != UiScreen::CommandMenu) {
                systemState_.setUiScreen(UiScreen::CommandMenu);
            } else if (selectedCommandIndex_ > 0) {
                selectedCommandIndex_--;
                systemState_.setSelectedCommandIndex(selectedCommandIndex_);
            }
        }
        return;
    }

    // ── Down button ──────────────────────────────────────────────────────────
    if (event.button == ButtonId::Down) {
        if (event.type == ButtonEventType::LongPress) {
            // Long Down → jump to Diagnostics
            systemState_.setUiScreen(UiScreen::Diagnostics);
        } else {
            // Short Down → switch to CommandMenu if not already there, then scroll down
            if (snap.ui.screen != UiScreen::CommandMenu) {
                systemState_.setUiScreen(UiScreen::CommandMenu);
            } else if (selectedCommandIndex_ < config::kCommandCount - 1U) {
                selectedCommandIndex_++;
                systemState_.setSelectedCommandIndex(selectedCommandIndex_);
            }
        }
        return;
    }

    // ── Select button ────────────────────────────────────────────────────────
    if (event.button == ButtonId::Select) {
        if (event.type == ButtonEventType::LongPress) {
            // Long Select → emergency SOS regardless of current selection
            sendCommand(CommandType::SosImmediateHelp, event.eventMs);
        } else {
            // Short Select → send the currently highlighted command (index 0–8 → type 1–9)
            const auto cmd = static_cast<CommandType>(selectedCommandIndex_ + 1U);
            sendCommand(cmd, event.eventMs);
        }
    }
}

void AppController::cycleScreen() {
    const SystemSnapshot snap = systemState_.snapshot();
    UiScreen next = UiScreen::Home;
    switch (snap.ui.screen) {
        case UiScreen::Home:          next = UiScreen::CommandMenu;  break;
        case UiScreen::CommandMenu:   next = UiScreen::Network;      break;
        case UiScreen::Network:       next = UiScreen::Diagnostics;  break;
        case UiScreen::ActiveCommand: next = UiScreen::Home;         break;  // NAV = back
        case UiScreen::Diagnostics:   default: next = UiScreen::Home; break;
    }
    systemState_.setUiScreen(next);
}

// ---------------------------------------------------------------------------
// Command helpers
// ---------------------------------------------------------------------------
void AppController::sendCommand(const CommandType cmd, const uint32_t nowMs) {
    const CommandState current = systemState_.snapshot().command;
    const CommandState pending = commandManager_.trigger(cmd, current, nowMs);
    systemState_.updateCommand(pending);

    // Switch OLED to active-command confirmation screen immediately
    systemState_.setUiScreen(UiScreen::ActiveCommand);

    const GpsData gps = systemState_.snapshot().gps;
    if (networkManager_.enqueueCommand(cmd, nowMs, deviceId_, gps)) {
        systemState_.updateCommand(commandManager_.markTransmitted(pending));
    } else {
        systemState_.incrementNetworkError();
    }
}

void AppController::clearCommand(const uint32_t nowMs) {
    const CommandState current = systemState_.snapshot().command;
    systemState_.updateCommand(commandManager_.clear(current, nowMs));
    systemState_.setUiScreen(UiScreen::Home);
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
void AppController::seedDeviceId() {
    const uint64_t mac = ESP.getEfuseMac();
    snprintf(deviceId_, sizeof(deviceId_), "MIL-%06llX", mac & 0xFFFFFFULL);
}

void AppController::scanI2CBus() {
    Serial.println("[i2c] scanning bus...");
    uint8_t found = 0;
    for (uint8_t addr = 1; addr < 127; addr++) {
        Wire.beginTransmission(addr);
        if (Wire.endTransmission() == 0) {
            Serial.printf("[i2c] device at 0x%02X", addr);
            if (addr == config::kOledAddress)    Serial.print(" (OLED SSD1306)");
            if (addr == config::kPulseOxAddress) Serial.print(" (MAX30102)");
            Serial.println();
            found++;
        }
    }
    Serial.printf("[i2c] scan done — %u device(s)\n", found);
}

void AppController::createTask(TaskFunction_t task, const char* name,
                               const uint32_t stackBytes,
                               const UBaseType_t priority,
                               TaskHandle_t& handle) {
    const BaseType_t ok = xTaskCreate(task, name, stackBytes, this, priority, &handle);
    if (ok != pdPASS) {
        Serial.printf("[task] failed to create %s\n", name);
    }
}

}  // namespace app
