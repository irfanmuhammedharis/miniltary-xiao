#pragma once

#include <Arduino.h>
#include <WebServer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <functional>

#include "AppConfig.hpp"
#include "AppTypes.hpp"
#include "SystemState.hpp"

namespace app {

class PortalManager {
 public:
    PortalManager();

    void begin(const char* deviceId, SystemState& systemState,
               std::function<void(CommandType, uint32_t)> commandCallback,
               std::function<void(uint32_t)> clearCommandCallback);
    void tick(uint32_t nowMs);
    void serviceCamera(uint32_t nowMs);

    PortalState portalState() const;
    CameraState cameraState() const;

 private:
    void configureAccessPoint();
    void configureRoutes();
    void handleRoot();
    void handleStatus();
    void handleCommand();
    void handleCameraPan();
    void handleNotFound();
    void queueCameraPan(uint16_t angle);
    bool forwardCameraPan(uint16_t angle, uint32_t nowMs);
    void pollCamera(uint32_t nowMs);
    void parseCameraStatus(const String& payload, uint32_t nowMs);
    String makeStatusJson() const;
    bool takeStateLock() const;
    void giveStateLock() const;

    WebServer    server_;
    SystemState* systemState_{nullptr};
    std::function<void(CommandType, uint32_t)> commandCallback_;
    std::function<void(uint32_t)>              clearCommandCallback_;
    PortalState portalState_{};
    CameraState cameraState_{};
    char        deviceId_[config::kDeviceIdCapacity]{};
    uint32_t    lastCameraPollMs_{0};
    uint32_t    lastCameraCommandAttemptMs_{0};
    mutable SemaphoreHandle_t stateMutex_{nullptr};
    bool        cameraCommandPending_{false};
    uint16_t    pendingCameraPanDegrees_{config::kDefaultCameraPanDegrees};
};

}  // namespace app
