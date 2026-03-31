#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "AppTypes.hpp"

namespace app {

class SystemState {
 public:
    void begin();
    void setDeviceId(const char* deviceId);
    SystemSnapshot snapshot();
    void setUiScreen(UiScreen screen);
    void setOledAvailable(bool available);
    void setSelectedCommandIndex(uint8_t index);
    void updateTelemetry(const TelemetryData& telemetry);
    void updateGps(const GpsData& gps);
    void updateNetwork(const NetworkStatus& network);
    void updateCommand(const CommandState& command);
    void updatePortal(const PortalState& portal);
    void updateCamera(const CameraState& camera);
    void incrementButtonEvents();
    void incrementSensorError();
    void incrementNetworkError();
    void updateDiagnostics(uint32_t uptimeMs, uint32_t freeHeapBytes);

 private:
    bool takeLock();
    void giveLock();

    SemaphoreHandle_t mutex_{nullptr};
    SystemSnapshot    snapshot_{};
};

}  // namespace app
