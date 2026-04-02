#pragma once

#include <Arduino.h>
#include <HardwareSerial.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "AppConfig.hpp"
#include "AppTypes.hpp"

namespace app {

class NetworkManager {
 public:
    NetworkManager();

    void begin(const char* deviceId);
    bool enqueueTelemetry(const TelemetryData& telemetry, uint32_t nowMs,
                          const char* deviceId, const GpsData& gps);
    bool enqueueCommand(CommandType cmd, uint32_t nowMs,
                        const char* deviceId, const GpsData& gps);
    void tick(uint32_t nowMs);
    NetworkStatus status() const;

 private:
    bool enqueue(const OutboundMessage& message);
    void sendHeartbeat(uint32_t nowMs);
    void serviceOutgoing();
    void serviceIncoming(uint32_t nowMs);
    void handleLine(const char* line, uint32_t nowMs);
    void sendLine(const char* line);
    void populateDeviceId(char* destination, size_t length,
                          const char* source) const;
    // Sends the startup AT sequence to put the module into
    // long-range mode (MCS0, 1 MHz BW, max TX power).
    void configureModule();

    HardwareSerial halowSerial_;
    QueueHandle_t  outboundQueue_{nullptr};
    NetworkStatus  status_{};
    uint32_t       startupMs_{0};
    uint32_t       lastHeartbeatSentMs_{0};
    char           deviceId_[config::kDeviceIdCapacity]{};
    char           lineBuffer_[config::kNetworkLineBufferSize]{};
    size_t         lineLength_{0};
};

}  // namespace app
