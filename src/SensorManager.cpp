#include "SensorManager.hpp"

#include <math.h>

#include "AppConfig.hpp"

namespace app {

SensorManager::SensorManager() = default;

void SensorManager::begin(TwoWire& wire) {
    wire_ = &wire;
    backendStartMs_ = millis();

    if (config::kSensorSimulationEnabled) {
        sensorDetected_ = false;
        backendReady_   = false;
        Serial.println("[sensor] backend=simulation");
        return;
    }

    // SparkFun begin() probes the chip Part-ID register at 0x57.
    // Returns true for MAX30102 / MAX30105.
    sensorDetected_ = sensor_.begin(*wire_, I2C_SPEED_FAST, config::kPulseOxAddress);
    backendReady_   = false;

    if (sensorDetected_) {
        backendReady_ = beginHardwareBackend();
    }

    Serial.printf("[sensor] max30102 detected=%s ready=%s addr=0x%02X\n",
                  sensorDetected_ ? "yes" : "no",
                  backendReady_   ? "yes" : "no",
                  config::kPulseOxAddress);
}

bool SensorManager::beginHardwareBackend() {
    // Configure MAX30102 for SpO2 mode:
    //   ledBrightness  = 60  (0x3C, moderate)
    //   sampleAverage  = 4   (hardware averages 4 raw samples → effective 25 Hz)
    //   ledMode        = 2   (Red + IR for SpO2)
    //   sampleRate     = 100 (÷ avg 4 = 25 effective samples/sec)
    //   pulseWidth     = 411 (18-bit ADC resolution)
    //   adcRange       = 4096
    // ledBrightness=0x7F (127, ~24.8 mA), sampleAverage=4, ledMode=2 (Red+IR),
    // sampleRate=100 (÷4 avg = 25 Hz effective), pulseWidth=411 (18-bit), adcRange=4096
    sensor_.setup(0x7F, 4, 2, 100, 411, 4096);

    backendStartMs_ = millis();
    return true;
}

TelemetryData SensorManager::sample(const uint32_t nowMs) {
    if (config::kSensorSimulationEnabled) {
        return simulatedSample(nowMs);
    }

    if (!sensorDetected_ || !backendReady_) {
        return invalidSample(nowMs);
    }

    // Warmup — drain the FIFO but don't process
    if ((nowMs - backendStartMs_) < config::kSensorWarmupMs) {
        sensor_.check();
        while (sensor_.available()) {
            sensor_.getFIFOIR();
            sensor_.getFIFORed();
            sensor_.nextSample();
        }
        return invalidSample(nowMs);
    }

    // Drain FIFO and process each sample
    sensor_.check();
    while (sensor_.available()) {
        const uint32_t ir  = sensor_.getFIFOIR();
        const uint32_t red = sensor_.getFIFORed();
        sensor_.nextSample();

        lastIrValue_  = ir;
        lastRedValue_ = red;
        processSample(ir, red, nowMs);
    }

    // Debug: print raw IR/Red once every 2 s so the serial monitor shows sensor activity
    if ((nowMs - lastDebugPrintMs_) >= 2000U) {
        lastDebugPrintMs_ = nowMs;
        Serial.printf("[sensor] IR=%lu Red=%lu beats=%u spo2=%u\n",
                      static_cast<unsigned long>(lastIrValue_),
                      static_cast<unsigned long>(lastRedValue_),
                      static_cast<unsigned int>(hrWindowCount_),
                      static_cast<unsigned int>(lastSpO2_));
    }

    // No finger on sensor — threshold lowered to 20000 for weaker modules
    if (lastIrValue_ < 20000) {
        return invalidSample(nowMs);
    }

    // Need at least one beat to report heart rate
    if (hrWindowCount_ == 0) {
        return invalidSample(nowMs);
    }

    // Compute averaged heart rate
    uint32_t hrSum = 0;
    for (uint8_t i = 0; i < hrWindowCount_; i++) {
        hrSum += heartRateWindow_[i];
    }
    const uint16_t avgHr = static_cast<uint16_t>(hrSum / hrWindowCount_);

    if (avgHr < config::kHeartRateMinBpm || avgHr > config::kHeartRateMaxBpm) {
        return invalidSample(nowMs);
    }

    uint8_t spo2 = lastSpO2_;
    if (spo2 < config::kSpo2MinPercent || spo2 > config::kSpo2MaxPercent) {
        spo2 = 0;
    }

    TelemetryData t{};
    t.timestampMs    = nowMs;
    t.heartRateBpm   = avgHr;
    t.spo2Percent    = spo2;
    t.valid          = (avgHr >= config::kHeartRateMinBpm &&
                        spo2  >= config::kSpo2MinPercent);
    t.simulated      = false;
    t.sensorDetected = true;
    return t;
}

void SensorManager::processSample(const uint32_t ir, const uint32_t red,
                                  const uint32_t nowMs) {
    // ── Beat detection (SparkFun heartRate library) ──────────────
    if (checkForBeat(static_cast<int32_t>(ir))) {
        const uint32_t delta = nowMs - lastBeatMs_;
        lastBeatMs_ = nowMs;

        // Valid beat interval: 30–240 BPM → 250 ms – 2000 ms
        if (delta > 250 && delta < 2000) {
            const uint16_t bpm = static_cast<uint16_t>(60000U / delta);
            heartRateWindow_[hrWindowCursor_] = bpm;
            hrWindowCursor_ = (hrWindowCursor_ + 1U) % 4U;
            if (hrWindowCount_ < 4) hrWindowCount_++;
        }
    }

    // ── SpO2 ratio estimation ────────────────────────────────────
    const float fIr  = static_cast<float>(ir);
    const float fRed = static_cast<float>(red);

    // Bootstrap DC estimates on first valid sample
    if (!spO2Initialized_ && ir > 50000) {
        irDcEstimate_   = fIr;
        redDcEstimate_  = fRed;
        spO2Initialized_ = true;
        return;
    }
    if (!spO2Initialized_) return;

    // Exponential moving average for DC component (tau ≈ 20 samples)
    irDcEstimate_  = 0.95f * irDcEstimate_  + 0.05f * fIr;
    redDcEstimate_ = 0.95f * redDcEstimate_ + 0.05f * fRed;

    // AC = sample − DC estimate
    const float irAc  = fIr  - irDcEstimate_;
    const float redAc = fRed - redDcEstimate_;

    // Accumulate AC² for RMS
    irAcSqSum_  += irAc  * irAc;
    redAcSqSum_ += redAc * redAc;
    ratioSampleCount_++;

    // Compute SpO2 every ~50 samples (≈ 2 seconds at 25 Hz)
    if (ratioSampleCount_ >= 50) {
        if (irDcEstimate_ > 1.0f && redDcEstimate_ > 1.0f) {
            const float irAcRms  = sqrtf(irAcSqSum_  / ratioSampleCount_);
            const float redAcRms = sqrtf(redAcSqSum_ / ratioSampleCount_);

            if (irAcRms > 0.1f) {
                const float R = (redAcRms / redDcEstimate_) /
                                (irAcRms  / irDcEstimate_);
                int spo2 = static_cast<int>(110.0f - 25.0f * R);
                spo2 = constrain(spo2, 0, 100);
                lastSpO2_ = static_cast<uint8_t>(spo2);
            }
        }
        irAcSqSum_        = 0.0f;
        redAcSqSum_       = 0.0f;
        ratioSampleCount_ = 0;
    }
}

TelemetryData SensorManager::invalidSample(const uint32_t nowMs) const {
    TelemetryData t{};
    t.timestampMs    = nowMs;
    t.sensorDetected = sensorDetected_;
    t.valid          = false;
    t.simulated      = false;
    return t;
}

TelemetryData SensorManager::simulatedSample(const uint32_t nowMs) const {
    const uint32_t phase     = (nowMs / 1000U) % 20U;
    const uint16_t heartRate = static_cast<uint16_t>(
        72U + (phase <= 10U ? phase : 20U - phase));
    const uint8_t spo2 = static_cast<uint8_t>(97U + ((nowMs / 3000U) % 2U));

    TelemetryData t{};
    t.timestampMs    = nowMs;
    t.heartRateBpm   = heartRate;
    t.spo2Percent    = spo2;
    t.valid          = true;
    t.simulated      = true;
    t.sensorDetected = sensorDetected_;
    return t;
}

}  // namespace app
