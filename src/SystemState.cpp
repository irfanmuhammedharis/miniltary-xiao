#include "SystemState.hpp"

#include <cstring>

namespace app {

void SystemState::begin() {
  if (mutex_ == nullptr) {
    mutex_ = xSemaphoreCreateMutex();
  }

  if (!takeLock()) {
    return;
  }

  snapshot_ = {};
  snapshot_.network.state = NetworkState::Booting;
  snapshot_.ui.screen = UiScreen::Home;
  giveLock();
}

void SystemState::setDeviceId(const char* deviceId) {
  if (!takeLock()) {
    return;
  }

  strlcpy(snapshot_.deviceId, deviceId, sizeof(snapshot_.deviceId));
  giveLock();
}

SystemSnapshot SystemState::snapshot() {
  SystemSnapshot copy{};
  if (!takeLock()) {
    return copy;
  }

  copy = snapshot_;
  giveLock();
  return copy;
}

void SystemState::setUiScreen(const UiScreen screen) {
  if (!takeLock()) {
    return;
  }

  snapshot_.ui.screen = screen;
  giveLock();
}

void SystemState::setOledAvailable(const bool available) {
  if (!takeLock()) {
    return;
  }

  snapshot_.diagnostics.oledAvailable = available;
  giveLock();
}

void SystemState::updateTelemetry(const TelemetryData& telemetry) {
  if (!takeLock()) {
    return;
  }

  snapshot_.telemetry = telemetry;
  giveLock();
}

void SystemState::updateNetwork(const NetworkStatus& network) {
  if (!takeLock()) {
    return;
  }

  snapshot_.network = network;
  giveLock();
}

void SystemState::updateAlert(const AlertState& alert) {
  if (!takeLock()) {
    return;
  }

  snapshot_.alert = alert;
  giveLock();
}

void SystemState::updatePortal(const PortalState& portal) {
  if (!takeLock()) {
    return;
  }

  snapshot_.portal = portal;
  giveLock();
}

void SystemState::updateCamera(const CameraState& camera) {
  if (!takeLock()) {
    return;
  }

  snapshot_.camera = camera;
  giveLock();
}

void SystemState::incrementButtonEvents() {
  if (!takeLock()) {
    return;
  }

  snapshot_.diagnostics.buttonEvents++;
  giveLock();
}

void SystemState::incrementSensorError() {
  if (!takeLock()) {
    return;
  }

  snapshot_.diagnostics.sensorErrors++;
  giveLock();
}

void SystemState::incrementNetworkError() {
  if (!takeLock()) {
    return;
  }

  snapshot_.diagnostics.networkErrors++;
  giveLock();
}

void SystemState::updateDiagnostics(const uint32_t uptimeMs,
                                    const uint32_t freeHeapBytes) {
  if (!takeLock()) {
    return;
  }

  snapshot_.diagnostics.uptimeMs = uptimeMs;
  snapshot_.diagnostics.freeHeapBytes = freeHeapBytes;
  giveLock();
}

bool SystemState::takeLock() {
  return mutex_ != nullptr &&
         xSemaphoreTake(mutex_, pdMS_TO_TICKS(25)) == pdTRUE;
}

void SystemState::giveLock() {
  if (mutex_ != nullptr) {
    xSemaphoreGive(mutex_);
  }
}

}  // namespace app
