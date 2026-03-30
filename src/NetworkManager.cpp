#include "NetworkManager.hpp"

#include <cstdlib>
#include <cstring>

namespace app {

NetworkManager::NetworkManager() : halowSerial_(1) {}

void NetworkManager::begin(const char* deviceId) {
  populateDeviceId(deviceId_, sizeof(deviceId_), deviceId);
  outboundQueue_ = xQueueCreate(config::kNetworkQueueDepth,
                                sizeof(OutboundMessage));

  status_ = {};
  status_.state = NetworkState::WaitingForModule;
  startupMs_ = millis();
  halowSerial_.begin(config::kHalowUartBaud, SERIAL_8N1, config::kHalowRxPin,
                     config::kHalowTxPin);

  Serial.printf("[network] uart=%lu tx=%u rx=%u\n",
                static_cast<unsigned long>(config::kHalowUartBaud),
                config::kHalowTxPin, config::kHalowRxPin);
}

bool NetworkManager::enqueueTelemetry(const TelemetryData& telemetry,
                                      const uint32_t nowMs,
                                      const char* deviceId) {
  OutboundMessage message{};
  message.type = OutboundMessageType::Telemetry;
  message.telemetry = telemetry;
  message.timestampMs = nowMs;
  populateDeviceId(message.deviceId, sizeof(message.deviceId), deviceId);
  return enqueue(message);
}

bool NetworkManager::enqueueAlert(const AlertLevel level, const uint32_t nowMs,
                                  const char* deviceId) {
  OutboundMessage message{};
  message.type = OutboundMessageType::Alert;
  message.alertLevel = level;
  message.timestampMs = nowMs;
  populateDeviceId(message.deviceId, sizeof(message.deviceId), deviceId);
  return enqueue(message);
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
  if (outboundQueue_ == nullptr) {
    return false;
  }

  return xQueueSend(outboundQueue_, &message, 0) == pdTRUE;
}

void NetworkManager::sendHeartbeat(const uint32_t nowMs) {
  OutboundMessage message{};
  message.type = OutboundMessageType::Heartbeat;
  message.timestampMs = nowMs;
  populateDeviceId(message.deviceId, sizeof(message.deviceId), deviceId_);
  enqueue(message);
  lastHeartbeatSentMs_ = nowMs;
}

void NetworkManager::serviceOutgoing() {
  if (outboundQueue_ == nullptr) {
    return;
  }

  OutboundMessage message{};
  while (xQueueReceive(outboundQueue_, &message, 0) == pdTRUE) {
    char payload[config::kNetworkLineBufferSize]{};

    switch (message.type) {
      case OutboundMessageType::Telemetry:
        snprintf(payload, sizeof(payload),
                 "{\"type\":\"telemetry\",\"device\":\"%s\","
                 "\"ts_ms\":%lu,\"hr\":%u,\"spo2\":%u,\"valid\":%u,"
                 "\"sim\":%u}",
                 message.deviceId,
                 static_cast<unsigned long>(message.timestampMs),
                 static_cast<unsigned int>(message.telemetry.heartRateBpm),
                 static_cast<unsigned int>(message.telemetry.spo2Percent),
                 message.telemetry.valid ? 1U : 0U,
                 message.telemetry.simulated ? 1U : 0U);
        break;

      case OutboundMessageType::Alert:
        snprintf(payload, sizeof(payload),
                 "{\"type\":\"alert\",\"device\":\"%s\","
                 "\"ts_ms\":%lu,\"level\":\"%s\"}",
                 message.deviceId,
                 static_cast<unsigned long>(message.timestampMs),
                 toString(message.alertLevel));
        break;

      case OutboundMessageType::Heartbeat:
      default:
        snprintf(payload, sizeof(payload),
                 "{\"type\":\"heartbeat\",\"device\":\"%s\","
                 "\"ts_ms\":%lu}",
                 message.deviceId,
                 static_cast<unsigned long>(message.timestampMs));
        break;
    }

    sendLine(payload);
    status_.messagesSent++;
  }
}

void NetworkManager::serviceIncoming(const uint32_t nowMs) {
  while (halowSerial_.available() > 0) {
    const int value = halowSerial_.read();
    if (value < 0) {
      break;
    }

    status_.moduleDetected = true;
    const char character = static_cast<char>(value);
    if (character == '\r') {
      continue;
    }

    if (character == '\n') {
      lineBuffer_[lineLength_] = '\0';
      if (lineLength_ > 0U) {
        handleLine(lineBuffer_, nowMs);
      }
      lineLength_ = 0;
      continue;
    }

    if (lineLength_ < (sizeof(lineBuffer_) - 1U)) {
      lineBuffer_[lineLength_++] = character;
    } else {
      lineLength_ = 0;
    }
  }
}

void NetworkManager::handleLine(const char* line, const uint32_t nowMs) {
  status_.messagesReceived++;

  if (strstr(line, "READY") != nullptr || strstr(line, "PONG") != nullptr ||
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

void NetworkManager::populateDeviceId(char* destination, const size_t length,
                                      const char* source) const {
  if (destination == nullptr || length == 0U) {
    return;
  }

  strlcpy(destination, source == nullptr ? "XIAO-UNK" : source, length);
}

}  // namespace app
