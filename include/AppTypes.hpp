#pragma once

#include <Arduino.h>

namespace app {

// ---------------------------------------------------------------------------
// UI screens — CommandMenu replaces the old Alert screen
// ---------------------------------------------------------------------------
enum class UiScreen : uint8_t { Home, CommandMenu, Network, Diagnostics, ActiveCommand };

// ---------------------------------------------------------------------------
// Tactical command set (9 commands + None)
// ---------------------------------------------------------------------------
enum class CommandType : uint8_t {
    None            = 0,
    MissionCompleted = 1,
    NeedBackup       = 2,
    EnemySpotted     = 3,
    AreaNotSafe      = 4,
    SosImmediateHelp = 5,
    Injured          = 6,
    UnderAttack      = 7,
    SharingLocation  = 8,
    HoldingPosition  = 9,
};

enum class ButtonId        : uint8_t { Up, Down, Select };
enum class ButtonEventType : uint8_t { ShortPress, LongPress };
enum class NetworkState    : uint8_t { Booting, WaitingForModule, LinkUp, Degraded };

struct ButtonEvent {
    ButtonId        button{ButtonId::Up};
    ButtonEventType type{ButtonEventType::ShortPress};
    uint32_t        durationMs{0};
    uint32_t        eventMs{0};
};

struct TelemetryData {
    uint32_t timestampMs{0};
    uint16_t heartRateBpm{0};
    uint8_t  spo2Percent{0};
    bool     valid{false};
    bool     simulated{false};
    bool     sensorDetected{false};
};

struct GpsData {
    bool     valid{false};
    float    latitudeDeg{0.0f};    // decimal degrees, positive = North
    float    longitudeDeg{0.0f};   // decimal degrees, positive = East
    uint32_t timestampMs{0};
};

struct NetworkStatus {
    NetworkState state{NetworkState::Booting};
    bool         moduleDetected{false};
    bool         linkActive{false};
    bool         heartbeatHealthy{false};
    uint32_t     lastHeartbeatMs{0};
    uint32_t     messagesSent{0};
    uint32_t     messagesReceived{0};
    int16_t      lastRssiDbm{0};
};

// ---------------------------------------------------------------------------
// Command state (replaces AlertState)
// ---------------------------------------------------------------------------
struct CommandState {
    CommandType activeCommand{CommandType::None};
    uint32_t    lastTriggerMs{0};
    uint32_t    sentCount{0};
    bool        pendingTransmission{false};
};

struct DiagnosticsData {
    uint32_t uptimeMs{0};
    uint32_t buttonEvents{0};
    uint32_t sensorErrors{0};
    uint32_t networkErrors{0};
    uint32_t freeHeapBytes{0};
    bool     oledAvailable{false};
};

struct PortalState {
    bool active{false};
    char ssid[32]{};
    char ipAddress[16]{};
};

struct CameraState {
    bool     reachable{false};
    uint16_t panDegrees{90};
    uint32_t lastContactMs{0};
    uint32_t commandCount{0};
    char     streamUrl[64]{};
};

struct UiState {
    UiScreen screen{UiScreen::Home};
};

struct SystemSnapshot {
    char           deviceId[18]{};
    TelemetryData  telemetry{};
    GpsData        gps{};
    NetworkStatus  network{};
    CommandState   command{};
    DiagnosticsData diagnostics{};
    PortalState    portal{};
    CameraState    camera{};
    UiState        ui{};
    uint8_t        selectedCommandIndex{0};  // 0–8 → CommandType 1–9
};

enum class OutboundMessageType : uint8_t { Telemetry, Command, Heartbeat };

struct OutboundMessage {
    OutboundMessageType type{OutboundMessageType::Heartbeat};
    CommandType         commandType{CommandType::None};
    TelemetryData       telemetry{};
    GpsData             gps{};
    uint32_t            timestampMs{0};
    char                deviceId[18]{};
};

// ---------------------------------------------------------------------------
// String helpers
// ---------------------------------------------------------------------------
const char* toString(UiScreen screen);
const char* toString(NetworkState state);
const char* toString(CommandType cmd);       // full name, used in JSON / serial
const char* commandOledLabel(CommandType cmd); // short label for 128×32 OLED

}  // namespace app
