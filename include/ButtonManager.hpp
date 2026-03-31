#pragma once

#include <Arduino.h>

#include "AppConfig.hpp"
#include "AppTypes.hpp"

namespace app {

class ButtonManager {
 public:
  void begin();
  bool poll(uint32_t nowMs, ButtonEvent& event);

 private:
  struct ButtonRuntime {
    bool rawPressed{false};
    bool stablePressed{false};
    bool longPressReported{false};
    uint32_t lastEdgeMs{0};
    uint32_t pressStartMs{0};
  };

  struct ButtonDescriptor {
    ButtonId id;
    uint8_t pin;
    ButtonRuntime runtime;
  };

  bool updateButton(ButtonDescriptor& button, uint32_t nowMs, ButtonEvent& event);

  ButtonDescriptor buttons_[3]{
      {ButtonId::Up,     config::kUpButtonPin,     {}},
      {ButtonId::Down,   config::kDownButtonPin,   {}},
      {ButtonId::Select, config::kSelectButtonPin, {}},
  };
};

}  // namespace app
