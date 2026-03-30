#pragma once

#include <Arduino.h>

#include "AlertManager.hpp"
#include "ButtonManager.hpp"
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
  static void inputTaskEntry(void* context);
  static void sensorTaskEntry(void* context);
  static void networkTaskEntry(void* context);
  static void portalTaskEntry(void* context);
  static void cameraTaskEntry(void* context);
  static void uiTaskEntry(void* context);
  static void diagnosticsTaskEntry(void* context);

  void inputTask();
  void sensorTask();
  void networkTask();
  void portalTask();
  void cameraTask();
  void uiTask();
  void diagnosticsTask();

  void handleButtonEvent(const ButtonEvent& event);
  void cycleScreen();
  void triggerAlert(AlertLevel level, uint32_t nowMs);
  void clearAlert(uint32_t nowMs);
  void seedDeviceId();
  void createTask(TaskFunction_t task, const char* name, uint32_t stackBytes,
                  UBaseType_t priority, TaskHandle_t& handle);

  ButtonManager buttonManager_;
  SensorManager sensorManager_;
  AlertManager alertManager_;
  NetworkManager networkManager_;
  PortalManager portalManager_;
  UiManager uiManager_;
  SystemState systemState_;

  TaskHandle_t inputTaskHandle_{nullptr};
  TaskHandle_t sensorTaskHandle_{nullptr};
  TaskHandle_t networkTaskHandle_{nullptr};
  TaskHandle_t portalTaskHandle_{nullptr};
  TaskHandle_t cameraTaskHandle_{nullptr};
  TaskHandle_t uiTaskHandle_{nullptr};
  TaskHandle_t diagnosticsTaskHandle_{nullptr};

  char deviceId_[config::kDeviceIdCapacity]{};
};

}  // namespace app
