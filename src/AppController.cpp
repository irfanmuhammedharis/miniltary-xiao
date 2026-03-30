#include "AppController.hpp"

#include <Wire.h>

#include "AppConfig.hpp"

namespace app {

void AppController::begin() {
  Serial.begin(config::kUsbSerialBaud);
  const uint32_t waitStart = millis();
  while (!Serial && (millis() - waitStart) < 2500U) {
    yield();
  }

  pinMode(config::kLedPin, OUTPUT);
  digitalWrite(config::kLedPin, LOW);

  seedDeviceId();

  systemState_.begin();
  systemState_.setDeviceId(deviceId_);

  Wire.begin(config::kI2cSdaPin, config::kI2cSclPin);
  Wire.setClock(config::kI2cFrequencyHz);

  buttonManager_.begin();
  sensorManager_.begin(Wire);
  uiManager_.begin(Wire);
  systemState_.setOledAvailable(uiManager_.available());

  networkManager_.begin(deviceId_);
  systemState_.updateNetwork(networkManager_.status());

  portalManager_.begin(
      deviceId_, systemState_,
      [this](const AlertLevel level, const uint32_t nowMs) {
        triggerAlert(level, nowMs);
      },
      [this](const uint32_t nowMs) { clearAlert(nowMs); });
  systemState_.updatePortal(portalManager_.portalState());
  systemState_.updateCamera(portalManager_.cameraState());

  createTask(inputTaskEntry, "InputTask", 4096, 2, inputTaskHandle_);
  createTask(sensorTaskEntry, "SensorTask", 4096, 2, sensorTaskHandle_);
  createTask(networkTaskEntry, "NetworkTask", 4096, 3, networkTaskHandle_);
  createTask(portalTaskEntry, "PortalTask", 8192, 2, portalTaskHandle_);
  createTask(cameraTaskEntry, "CameraTask", 6144, 2, cameraTaskHandle_);
  createTask(uiTaskEntry, "UiTask", 4096, 1, uiTaskHandle_);
  createTask(diagnosticsTaskEntry, "DiagTask", 4096, 1,
             diagnosticsTaskHandle_);

  Serial.printf("[app] device=%s boot complete\n", deviceId_);
}

void AppController::run() { vTaskDelay(pdMS_TO_TICKS(1000)); }

void AppController::inputTaskEntry(void* context) {
  static_cast<AppController*>(context)->inputTask();
}

void AppController::sensorTaskEntry(void* context) {
  static_cast<AppController*>(context)->sensorTask();
}

void AppController::networkTaskEntry(void* context) {
  static_cast<AppController*>(context)->networkTask();
}

void AppController::portalTaskEntry(void* context) {
  static_cast<AppController*>(context)->portalTask();
}

void AppController::cameraTaskEntry(void* context) {
  static_cast<AppController*>(context)->cameraTask();
}

void AppController::uiTaskEntry(void* context) {
  static_cast<AppController*>(context)->uiTask();
}

void AppController::diagnosticsTaskEntry(void* context) {
  static_cast<AppController*>(context)->diagnosticsTask();
}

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

  for (;;) {
    const uint32_t nowMs = millis();
    const TelemetryData telemetry = sensorManager_.sample(nowMs);
    systemState_.updateTelemetry(telemetry);

    if (!telemetry.valid) {
      systemState_.incrementSensorError();
    }

    if (!networkManager_.enqueueTelemetry(telemetry, nowMs, deviceId_)) {
      systemState_.incrementNetworkError();
    }

    vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(config::kSensorTaskPeriodMs));
  }
}

void AppController::networkTask() {
  TickType_t lastWake = xTaskGetTickCount();

  for (;;) {
    const uint32_t nowMs = millis();
    networkManager_.tick(nowMs);
    systemState_.updateNetwork(networkManager_.status());

    const SystemSnapshot snapshot = systemState_.snapshot();
    if (snapshot.alert.pendingTransmission &&
        snapshot.alert.activeLevel != AlertLevel::None) {
      if (networkManager_.enqueueAlert(snapshot.alert.activeLevel, nowMs,
                                       deviceId_)) {
        systemState_.updateAlert(
            alertManager_.markTransmitted(snapshot.alert));
      } else {
        systemState_.incrementNetworkError();
      }
    }

    const AlertState refreshedAlert =
        alertManager_.clearIfExpired(snapshot.alert, nowMs);
    if (refreshedAlert.activeLevel != snapshot.alert.activeLevel ||
        refreshedAlert.pendingTransmission !=
            snapshot.alert.pendingTransmission) {
      systemState_.updateAlert(refreshedAlert);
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

void AppController::diagnosticsTask() {
  TickType_t lastWake = xTaskGetTickCount();
  bool ledState = false;

  for (;;) {
    const uint32_t nowMs = millis();
    systemState_.updateDiagnostics(nowMs, ESP.getFreeHeap());
    const SystemSnapshot snapshot = systemState_.snapshot();

    if (snapshot.alert.activeLevel == AlertLevel::High) {
      digitalWrite(config::kLedPin, HIGH);
    } else {
      ledState = !ledState;
      digitalWrite(config::kLedPin, ledState ? HIGH : LOW);
    }

    Serial.printf(
        "[diag] device=%s up=%lus screen=%s hr=%u spo2=%u net=%s tx=%lu rx=%lu "
        "alert=%s heap=%lu\n",
        snapshot.deviceId,
        static_cast<unsigned long>(snapshot.diagnostics.uptimeMs / 1000U),
        toString(snapshot.ui.screen),
        static_cast<unsigned int>(snapshot.telemetry.heartRateBpm),
        static_cast<unsigned int>(snapshot.telemetry.spo2Percent),
        toString(snapshot.network.state),
        static_cast<unsigned long>(snapshot.network.messagesSent),
        static_cast<unsigned long>(snapshot.network.messagesReceived),
        toString(snapshot.alert.activeLevel),
        static_cast<unsigned long>(snapshot.diagnostics.freeHeapBytes));

    vTaskDelayUntil(&lastWake,
                    pdMS_TO_TICKS(config::kDiagnosticsTaskPeriodMs));
  }
}

void AppController::handleButtonEvent(const ButtonEvent& event) {
  systemState_.incrementButtonEvents();

  if (event.button == ButtonId::Navigation) {
    if (event.type == ButtonEventType::ShortPress) {
      cycleScreen();
    } else {
      systemState_.setUiScreen(UiScreen::Diagnostics);
    }
    return;
  }

  if (event.button == ButtonId::Sos) {
    const AlertLevel level =
        event.type == ButtonEventType::LongPress ? AlertLevel::High
                                                 : AlertLevel::Low;
    triggerAlert(level, event.eventMs);
  }
}

void AppController::cycleScreen() {
  const SystemSnapshot snapshot = systemState_.snapshot();

  UiScreen nextScreen = UiScreen::Home;
  switch (snapshot.ui.screen) {
    case UiScreen::Home:
      nextScreen = UiScreen::Network;
      break;
    case UiScreen::Network:
      nextScreen = UiScreen::Alert;
      break;
    case UiScreen::Alert:
      nextScreen = UiScreen::Diagnostics;
      break;
    case UiScreen::Diagnostics:
    default:
      nextScreen = UiScreen::Home;
      break;
  }

  systemState_.setUiScreen(nextScreen);
}

void AppController::triggerAlert(const AlertLevel level, const uint32_t nowMs) {
  const AlertState current = systemState_.snapshot().alert;
  const AlertState pending = alertManager_.trigger(level, current, nowMs);
  systemState_.updateAlert(pending);

  if (networkManager_.enqueueAlert(level, nowMs, deviceId_)) {
    systemState_.updateAlert(alertManager_.markTransmitted(pending));
  } else {
    systemState_.incrementNetworkError();
  }
}

void AppController::clearAlert(const uint32_t nowMs) {
  const AlertState current = systemState_.snapshot().alert;
  systemState_.updateAlert(alertManager_.clear(current, nowMs));
}

void AppController::seedDeviceId() {
  const uint64_t efuseMac = ESP.getEfuseMac();
  snprintf(deviceId_, sizeof(deviceId_), "XIAO-%06llX",
           efuseMac & 0xFFFFFFULL);
}

void AppController::createTask(TaskFunction_t task, const char* name,
                               const uint32_t stackBytes,
                               const UBaseType_t priority,
                               TaskHandle_t& handle) {
  const BaseType_t created =
      xTaskCreate(task, name, stackBytes, this, priority, &handle);

  if (created != pdPASS) {
    Serial.printf("[task] failed to create %s\n", name);
  }
}

}  // namespace app
