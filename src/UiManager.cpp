#include "UiManager.hpp"

namespace app {

UiManager::UiManager()
    : display_(config::kOledWidth, config::kOledHeight, &Wire, -1) {}

void UiManager::begin(TwoWire& wire) {
  (void)wire;
  available_ =
      display_.begin(SSD1306_SWITCHCAPVCC, config::kOledAddress, true, false);

  if (!available_) {
    Serial.println("[ui] OLED not detected, using serial fallback");
    return;
  }

  display_.clearDisplay();
  display_.setTextColor(SSD1306_WHITE);
  display_.setTextSize(1);
  display_.setCursor(0, 0);
  display_.println("HaLow Telemetry");
  display_.println("Init complete");
  display_.display();
}

bool UiManager::available() const { return available_; }

void UiManager::render(const SystemSnapshot& snapshot) {
  if (!available_) {
    renderConsoleFallback(snapshot);
    return;
  }

  display_.clearDisplay();
  display_.setCursor(0, 0);
  display_.setTextSize(1);

  switch (snapshot.ui.screen) {
    case UiScreen::Home:
      renderHome(snapshot);
      break;
    case UiScreen::Network:
      renderNetwork(snapshot);
      break;
    case UiScreen::Alert:
      renderAlert(snapshot);
      break;
    case UiScreen::Diagnostics:
    default:
      renderDiagnostics(snapshot);
      break;
  }

  display_.display();
}

void UiManager::renderHome(const SystemSnapshot& snapshot) {
  display_.println("HOME");
  display_.print("HR ");
  display_.print(snapshot.telemetry.heartRateBpm);
  display_.print(" bpm");
  display_.println(snapshot.telemetry.simulated ? " SIM" : "");
  display_.print("SpO2 ");
  display_.print(snapshot.telemetry.spo2Percent);
  display_.println("%");
  display_.print("Sensor ");
  display_.println(snapshot.telemetry.sensorDetected ? "seen" : "not seen");
}

void UiManager::renderNetwork(const SystemSnapshot& snapshot) {
  display_.println("NETWORK");
  display_.print("State ");
  display_.println(toString(snapshot.network.state));
  display_.print("AP ");
  display_.println(snapshot.portal.active ? "live" : "off");
  display_.print("Cam ");
  display_.print(snapshot.camera.reachable ? "up " : "down ");
  display_.println(snapshot.camera.panDegrees);
}

void UiManager::renderAlert(const SystemSnapshot& snapshot) {
  display_.println("ALERT");
  display_.print("Level ");
  display_.println(toString(snapshot.alert.activeLevel));
  display_.print("Pending ");
  display_.println(snapshot.alert.pendingTransmission ? "yes" : "no");
  display_.print("Sent ");
  display_.println(snapshot.alert.sentCount);
}

void UiManager::renderDiagnostics(const SystemSnapshot& snapshot) {
  display_.println("DIAGNOSTICS");
  display_.print("Up ");
  display_.print(snapshot.diagnostics.uptimeMs / 1000U);
  display_.println("s");
  display_.print("Heap ");
  display_.println(snapshot.diagnostics.freeHeapBytes);
  display_.print("Tx/Rx ");
  display_.print(snapshot.network.messagesSent);
  display_.print("/");
  display_.println(snapshot.network.messagesReceived);
}

void UiManager::renderConsoleFallback(const SystemSnapshot& snapshot) {
  if ((snapshot.diagnostics.uptimeMs - lastConsoleRenderMs_) < 2000U) {
    return;
  }

  lastConsoleRenderMs_ = snapshot.diagnostics.uptimeMs;
  Serial.printf("[ui] screen=%s hr=%u spo2=%u net=%s alert=%s heap=%lu\n",
                toString(snapshot.ui.screen),
                static_cast<unsigned int>(snapshot.telemetry.heartRateBpm),
                static_cast<unsigned int>(snapshot.telemetry.spo2Percent),
                toString(snapshot.network.state),
                toString(snapshot.alert.activeLevel),
                static_cast<unsigned long>(snapshot.diagnostics.freeHeapBytes));
}

}  // namespace app
