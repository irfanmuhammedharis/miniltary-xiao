#include <Arduino.h>

#include "AppController.hpp"

namespace {
app::AppController appController;
}

void setup() { appController.begin(); }

void loop() { appController.run(); }
