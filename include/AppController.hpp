#pragma once

#include <Arduino.h>

#include "AlertManager.hpp"
#include "ButtonManager.hpp"
#include "GpsManager.hpp"
#include "NetworkManager.hpp"
#include "PortalManager.hpp"
#include "SensorManager.hpp"
#include "SystemState.hpp"
#include "UiManager.hpp"

namespace app {

class AppController {
 public:
    void begin();
    void run();

 private:
    static void inputTaskEntry      (void* context);
    static void sensorTaskEntry     (void* context);
    static void networkTaskEntry    (void* context);
    static void portalTaskEntry     (void* context);
    static void cameraTaskEntry     (void* context);
    static void uiTaskEntry         (void* context);
    static void diagnosticsTaskEntry(void* context);
    static void gpsTaskEntry        (void* context);

    void inputTask();
    void sensorTask();
    void networkTask();
    void portalTask();
    void cameraTask();
    void uiTask();
    void diagnosticsTask();
    void gpsTask();

    void handleButtonEvent(const ButtonEvent& event);
    void sendCommand(CommandType cmd, uint32_t nowMs);
    void clearCommand(uint32_t nowMs);
    void seedDeviceId();
    void scanI2CBus();
    void createTask(TaskFunction_t task, const char* name, uint32_t stackBytes,
                    UBaseType_t priority, TaskHandle_t& handle);

    ButtonManager  buttonManager_;
    SensorManager  sensorManager_;
    CommandManager commandManager_;
    NetworkManager networkManager_;
    PortalManager  portalManager_;
    UiManager      uiManager_;
    SystemState    systemState_;
    GpsManager     gpsManager_;

    TaskHandle_t inputTaskHandle_      {nullptr};
    TaskHandle_t sensorTaskHandle_     {nullptr};
    TaskHandle_t networkTaskHandle_    {nullptr};
    TaskHandle_t portalTaskHandle_     {nullptr};
    TaskHandle_t cameraTaskHandle_     {nullptr};
    TaskHandle_t uiTaskHandle_         {nullptr};
    TaskHandle_t diagnosticsTaskHandle_{nullptr};
    TaskHandle_t gpsTaskHandle_        {nullptr};

    char     deviceId_[config::kDeviceIdCapacity]{};
    uint8_t  selectedCommandIndex_{0};   // 0–8 → CommandType 1–9
    uint32_t lastButtonMs_{0};           // last button activity timestamp
    bool     lastTelemetryValid_{false}; // tracks finger detect transition
};

}  // namespace app
