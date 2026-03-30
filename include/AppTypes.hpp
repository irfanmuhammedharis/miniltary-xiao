#pragma once

#include <Arduino.h>

namespace app {

enum class UiScreen : uint8_t { Home, Network, Alert, Diagnostics };

enum class AlertLevel : uint8_t { None, Low, High };

enum class ButtonId : uint8_t { Navigation, Sos };

enum class ButtonEventType : uint8_t { ShortPress, LongPress };

enum class NetworkState : uint8_t { Booting, WaitingForModule, LinkUp, Degraded };

struct ButtonEvent {
  ButtonId button{ButtonId::Navigation};
  ButtonEventType type{ButtonEventType::ShortPress};
  uint32_t durationMs{0};
  uint32_t eventMs{0};
};

struct TelemetryData {
  uint32_t timestampMs{0};
  uint16_t heartRateBpm{0};
  uint8_t spo2Percent{0};
  bool valid{false};
  bool simulated{false};
  bool sensorDetected{false};
};

struct NetworkStatus {
  NetworkState state{NetworkState::Booting};
  bool moduleDetected{false};
  bool linkActive{false};
  bool heartbeatHealthy{false};
  uint32_t lastHeartbeatMs{0};
  uint32_t messagesSent{0};
  uint32_t messagesReceived{0};
  int16_t lastRssiDbm{0};
};

struct AlertState {
  AlertLevel activeLevel{AlertLevel::None};
  uint32_t lastTriggerMs{0};
  uint32_t sentCount{0};
  bool pendingTransmission{false};
};

struct DiagnosticsData {
  uint32_t uptimeMs{0};
  uint32_t buttonEvents{0};
  uint32_t sensorErrors{0};
  uint32_t networkErrors{0};
  uint32_t freeHeapBytes{0};
  bool oledAvailable{false};
};

struct PortalState {
  bool active{false};
  char ssid[32]{};
  char ipAddress[16]{};
};

struct CameraState {
  bool reachable{false};
  uint16_t panDegrees{90};
  uint32_t lastContactMs{0};
  uint32_t commandCount{0};
  char streamUrl[64]{};
};

struct UiState {
  UiScreen screen{UiScreen::Home};
};

struct SystemSnapshot {
  char deviceId[18]{};
  TelemetryData telemetry{};
  NetworkStatus network{};
  AlertState alert{};
  DiagnosticsData diagnostics{};
  PortalState portal{};
  CameraState camera{};
  UiState ui{};
};

enum class OutboundMessageType : uint8_t { Telemetry, Alert, Heartbeat };

struct OutboundMessage {
  OutboundMessageType type{OutboundMessageType::Heartbeat};
  AlertLevel alertLevel{AlertLevel::None};
  TelemetryData telemetry{};
  uint32_t timestampMs{0};
  char deviceId[18]{};
};

const char* toString(UiScreen screen);
const char* toString(AlertLevel level);
const char* toString(NetworkState state);

}  // namespace app
