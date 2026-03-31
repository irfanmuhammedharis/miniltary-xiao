#pragma once

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>

#include "AppConfig.hpp"
#include "AppTypes.hpp"

namespace app {

class UiManager {
 public:
    UiManager();

    void begin(TwoWire& wire);
    bool available() const;
    void render(const SystemSnapshot& snapshot);

 private:
    void renderHome          (const SystemSnapshot& snapshot);
    void renderCommandMenu   (const SystemSnapshot& snapshot);
    void renderNetwork       (const SystemSnapshot& snapshot);
    void renderDiagnostics   (const SystemSnapshot& snapshot);
    void renderActiveCommand (const SystemSnapshot& snapshot);
    void renderConsoleFallback(const SystemSnapshot& snapshot);

    Adafruit_SSD1306 display_;
    bool     available_{false};
    uint32_t lastConsoleRenderMs_{0};
};

}  // namespace app
