#include "NetworkManager.hpp"

#include <cstdlib>
#include <cstring>

namespace app {

NetworkManager::NetworkManager() : halowSerial_(1) {}

void NetworkManager::begin(const char* deviceId) {
    populateDeviceId(deviceId_, sizeof(deviceId_), deviceId);
    outboundQueue_ = xQueueCreate(config::kNetworkQueueDepth,
                                  sizeof(OutboundMessage));
    status_    = {};
    status_.state = NetworkState::WaitingForModule;
    startupMs_ = millis();
    halowSerial_.begin(config::kHalowUartBaud, SERIAL_8N1,
                       config::kHalowRxPin, config::kHalowTxPin);
    Serial.printf("[network] uart=%lu tx=%u rx=%u\n",
                  static_cast<unsigned long>(config::kHalowUartBaud),
                  config::kHalowTxPin, config::kHalowRxPin);
}

bool NetworkManager::enqueueTelemetry(const TelemetryData& telemetry,
                                      const uint32_t nowMs,
                                      const char* deviceId,
                                      const GpsData& gps) {
    OutboundMessage msg{};
    msg.type       = OutboundMessageType::Telemetry;
    msg.telemetry  = telemetry;
    msg.gps        = gps;
    msg.timestampMs = nowMs;
    populateDeviceId(msg.deviceId, sizeof(msg.deviceId), deviceId);
    return enqueue(msg);
}

bool NetworkManager::enqueueCommand(const CommandType cmd,
                                    const uint32_t nowMs,
                                    const char* deviceId,
                                    const GpsData& gps) {
    OutboundMessage msg{};
    msg.type        = OutboundMessageType::Command;
    msg.commandType = cmd;
    msg.gps         = gps;
    msg.timestampMs = nowMs;
    populateDeviceId(msg.deviceId, sizeof(msg.deviceId), deviceId);
    return enqueue(msg);
}

void NetworkManager::tick(const uint32_t nowMs) {
    serviceIncoming(nowMs);
    serviceOutgoing();

    if ((nowMs - lastHeartbeatSentMs_) >= config::kHeartbeatIntervalMs) {
        sendHeartbeat(nowMs);
    }

    status_.heartbeatHealthy =
        status_.moduleDetected &&
        (nowMs - status_.lastHeartbeatMs) <= config::kHeartbeatTimeoutMs;
    status_.linkActive = status_.heartbeatHealthy;

    if (status_.heartbeatHealthy) {
        status_.state = NetworkState::LinkUp;
    } else if ((nowMs - startupMs_) <= config::kHeartbeatTimeoutMs) {
        status_.state = NetworkState::WaitingForModule;
    } else {
        status_.state = NetworkState::Degraded;
    }
}

NetworkStatus NetworkManager::status() const { return status_; }

bool NetworkManager::enqueue(const OutboundMessage& message) {
    if (outboundQueue_ == nullptr) return false;
    return xQueueSend(outboundQueue_, &message, 0) == pdTRUE;
}

void NetworkManager::sendHeartbeat(const uint32_t nowMs) {
    OutboundMessage msg{};
    msg.type        = OutboundMessageType::Heartbeat;
    msg.timestampMs = nowMs;
    populateDeviceId(msg.deviceId, sizeof(msg.deviceId), deviceId_);
    enqueue(msg);
    lastHeartbeatSentMs_ = nowMs;
}

void NetworkManager::serviceOutgoing() {
    if (outboundQueue_ == nullptr) return;

    OutboundMessage msg{};
    while (xQueueReceive(outboundQueue_, &msg, 0) == pdTRUE) {
        char payload[config::kNetworkLineBufferSize]{};

        switch (msg.type) {
            case OutboundMessageType::Telemetry:
                snprintf(payload, sizeof(payload),
                         "{\"type\":\"telemetry\",\"device\":\"%s\","
                         "\"ts_ms\":%lu,\"hr\":%u,\"spo2\":%u,"
                         "\"valid\":%u,\"sim\":%u,"
                         "\"gps_valid\":%u,\"lat\":%.6f,\"lon\":%.6f}",
                         msg.deviceId,
                         static_cast<unsigned long>(msg.timestampMs),
                         static_cast<unsigned int>(msg.telemetry.heartRateBpm),
                         static_cast<unsigned int>(msg.telemetry.spo2Percent),
                         msg.telemetry.valid   ? 1U : 0U,
                         msg.telemetry.simulated ? 1U : 0U,
                         msg.gps.valid ? 1U : 0U,
                         static_cast<double>(msg.gps.latitudeDeg),
                         static_cast<double>(msg.gps.longitudeDeg));
                break;

            case OutboundMessageType::Command:
                snprintf(payload, sizeof(payload),
                         "{\"type\":\"command\",\"device\":\"%s\","
                         "\"ts_ms\":%lu,\"cmd\":\"%s\","
                         "\"gps_valid\":%u,\"lat\":%.6f,\"lon\":%.6f}",
                         msg.deviceId,
                         static_cast<unsigned long>(msg.timestampMs),
                         toString(msg.commandType),
                         msg.gps.valid ? 1U : 0U,
                         static_cast<double>(msg.gps.latitudeDeg),
                         static_cast<double>(msg.gps.longitudeDeg));
                break;

            case OutboundMessageType::Heartbeat:
            default:
                snprintf(payload, sizeof(payload),
                         "{\"type\":\"heartbeat\",\"device\":\"%s\","
                         "\"ts_ms\":%lu}",
                         msg.deviceId,
                         static_cast<unsigned long>(msg.timestampMs));
                break;
        }

        sendLine(payload);
        status_.messagesSent++;
    }
}

void NetworkManager::serviceIncoming(const uint32_t nowMs) {
    while (halowSerial_.available() > 0) {
        const int value = halowSerial_.read();
        if (value < 0) break;

        status_.moduleDetected = true;
        const char c = static_cast<char>(value);
        if (c == '\r') continue;

        if (c == '\n') {
            lineBuffer_[lineLength_] = '\0';
            if (lineLength_ > 0U) handleLine(lineBuffer_, nowMs);
            lineLength_ = 0;
            continue;
        }

        if (lineLength_ < (sizeof(lineBuffer_) - 1U)) {
            lineBuffer_[lineLength_++] = c;
        } else {
            lineLength_ = 0;
        }
    }
}

void NetworkManager::handleLine(const char* line, const uint32_t nowMs) {
    status_.messagesReceived++;

    if (strstr(line, "READY") != nullptr ||
        strstr(line, "PONG")  != nullptr ||
        strstr(line, "LINK_UP") != nullptr) {
        status_.lastHeartbeatMs = nowMs;
    }

    const char* rssiTag = strstr(line, "RSSI:");
    if (rssiTag != nullptr) {
        status_.lastRssiDbm = static_cast<int16_t>(atoi(rssiTag + 5));
    }

    Serial.printf("[halow-rx] %s\n", line);
}

void NetworkManager::sendLine(const char* line) {
    halowSerial_.print(line);
    halowSerial_.print('\n');
    Serial.printf("[halow-tx] %s\n", line);
}

void NetworkManager::populateDeviceId(char* dst, const size_t len,
                                      const char* src) const {
    if (dst == nullptr || len == 0U) return;
    strlcpy(dst, src == nullptr ? "MIL-UNK" : src, len);
}

}  // namespace app
