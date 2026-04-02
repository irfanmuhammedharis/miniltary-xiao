#include "NetworkManager.hpp"

#include <cstdlib>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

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

    // Give the module time to boot its UART bridge before sending AT commands
    vTaskDelay(pdMS_TO_TICKS(config::kHalowModuleBootMs));
    configureModule();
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

void NetworkManager::configureModule() {
    // Sends a blocking AT startup sequence to configure the HaLow module for
    // maximum range: 1 MHz channel bandwidth, MCS0 (~150 kbps), max TX power.
    //
    // Syntax below is for the NewraComm NRC7292.
    // For a Morse Micro MM6108 replace with:
    //   AT+HALOW_BW=1MHZ  / AT+HALOW_MCS=0  / AT+HALOW_TXPWR=20  / AT+HALOW_CONNECT
    //
    // Each command is sent in sequence; we wait up to kHalowCmdTimeoutMs for
    // an "OK" response before moving on.  The LINK_UP response from the final
    // connect command is handled by the normal serviceIncoming() path.

    // Helper: send one AT command and wait for OK (blocking, called at boot).
    auto sendAT = [this](const char* cmd) -> bool {
        halowSerial_.print(cmd);
        halowSerial_.print("\r\n");
        Serial.printf("[halow-cfg] >> %s\n", cmd);

        const uint32_t deadline = millis() + config::kHalowCmdTimeoutMs;
        char   lineBuf[64]{};
        size_t lineLen = 0;

        while (millis() < deadline) {
            while (halowSerial_.available() > 0) {
                const char c = static_cast<char>(halowSerial_.read());
                if (c == '\r') continue;
                if (c == '\n') {
                    lineBuf[lineLen] = '\0';
                    if (lineLen > 0)
                        Serial.printf("[halow-cfg] << %s\n", lineBuf);
                    if (strstr(lineBuf, "OK") != nullptr)    return true;
                    if (strstr(lineBuf, "ERROR") != nullptr) return false;
                    lineLen = 0;
                } else if (lineLen < sizeof(lineBuf) - 1U) {
                    lineBuf[lineLen++] = c;
                }
            }
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        Serial.printf("[halow-cfg] timeout waiting for OK after: %s\n", cmd);
        return false;  // timed out — continue anyway, link may still come up
    };

    // Liveness check
    if (!sendAT("AT")) {
        Serial.println("[halow-cfg] module not responding — skipping config");
        return;
    }
    status_.moduleDetected = true;

    // ── NRC7292 long-range configuration sequence ──────────────────────────
    // 1. Select Sub-1 GHz 802.11ah band
    sendAT("AT+WBAND=S1G");

    // 2. Regulatory domain — must match your country (US / EU / JP)
    {
        char cmd[32];
        snprintf(cmd, sizeof(cmd), "AT+WCOUNTRY=%s", config::kHalowCountry);
        sendAT(cmd);
    }

    // 3. Channel centre frequency (1 MHz channel for maximum range)
    {
        char cmd[32];
        snprintf(cmd, sizeof(cmd), "AT+WFREQ=%s", config::kHalowFreqMhz);
        sendAT(cmd);
    }

    // 4. Force 1 MHz channel bandwidth (longest range in 802.11ah)
    sendAT("AT+WBANDWIDTH=1");

    // 5. MCS0 — lowest data rate (~150 kbps), highest link budget
    {
        char cmd[24];
        snprintf(cmd, sizeof(cmd), "AT+WMCS=%u", config::kHalowMcs);
        sendAT(cmd);
    }

    // 6. Maximum TX power
    {
        char cmd[24];
        snprintf(cmd, sizeof(cmd), "AT+WTXPOWER=%u", config::kHalowTxPowerDbm);
        sendAT(cmd);
    }

    // 7. Station mode then connect — LINK_UP arrives asynchronously and is
    //    picked up by the normal serviceIncoming() / handleLine() path.
    sendAT("AT+WMODE=STA");
    sendAT("AT+WCONN");

    Serial.println("[halow-cfg] startup sequence complete — waiting for LINK_UP");
}

void NetworkManager::populateDeviceId(char* dst, const size_t len,
                                      const char* src) const {
    if (dst == nullptr || len == 0U) return;
    strlcpy(dst, src == nullptr ? "MIL-UNK" : src, len);
}

}  // namespace app
