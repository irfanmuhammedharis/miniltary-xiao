#include "SensorManager.hpp"

#include <math.h>

#include "AppConfig.hpp"

namespace app {

// ---------------------------------------------------------------------------
// Module-local constants
// ---------------------------------------------------------------------------
namespace {
// IR ADC count below which no finger is considered present.
// With adcRange=16384, a resting no-finger reading is ~1000-5000;
// a good finger contact reads 50000-200000.
constexpr uint32_t kIrFingerThreshold = 15000U;
// SpO2 bootstrap: seed DC estimates once signal is strong enough
constexpr uint32_t kSpO2BootstrapIr   = 15000U;
// If the FIFO delivers zero new samples for this long while a finger is
// present, assume the chip has stalled and reinitialise.
constexpr uint32_t kSensorRecoveryMs  = 20000U;
// Minimum AC/DC modulation depth to accept a SpO2 computation.
// 0.3 % threshold: low enough to accept poorly-perfused fingers while still
// rejecting true no-contact noise (which typically shows < 0.1 % modulation).
constexpr float    kMinModDepth       = 0.003f;
// EMA alpha for SpO2 smoothing (≈ 4-sample time constant)
constexpr float    kSpO2EmaAlpha      = 0.25f;
}  // namespace

SensorManager::SensorManager() = default;

void SensorManager::begin(TwoWire& wire) {
    wire_ = &wire;
    const uint32_t nowMs = millis();
    backendStartMs_   = nowMs;
    lastFifoSampleMs_ = nowMs;

    if (config::kSensorSimulationEnabled) {
        sensorDetected_ = false;
        backendReady_   = false;
        Serial.println("[sensor] backend=simulation");
        return;
    }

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
    // ledBrightness=0x7F (~25 mA) — adcRange=16384 gives 4× full-scale headroom
    //   over the old 4096 setting, so 0x7F no longer saturates (previous
    //   saturation at IR=262143 was with adcRange=4096; now safe up to 16384 FSR).
    //   Doubling brightness doubles AC pulsatile amplitude, improving SpO2 ratio
    //   SNR and beat-detection reliability.
    // sampleAverage=4, ledMode=2 (Red+IR), sampleRate=100 (25 Hz effective),
    // pulseWidth=411 (18-bit resolution)
    sensor_.setup(0x7F, 4, 2, 100, 411, 16384);
    backendStartMs_   = millis();
    lastFifoSampleMs_ = backendStartMs_;
    return true;
}

// ---------------------------------------------------------------------------
// Reset all signal-processing state (called when finger is removed)
// ---------------------------------------------------------------------------
void SensorManager::resetSignalState() {
    for (uint8_t i = 0; i < kHrWindowSize; i++) heartRateWindow_[i] = 0;
    hrWindowCount_    = 0;
    hrWindowCursor_   = 0;
    lastBeatMs_       = 0;
    irDcEstimate_     = 0.0f;
    redDcEstimate_    = 0.0f;
    irAcSqSum_        = 0.0f;
    redAcSqSum_       = 0.0f;
    ratioSampleCount_ = 0;
    lastSpO2_         = 0;
    spO2Ema_          = 0.0f;
    spO2Initialized_  = false;
    spO2EmaInit_      = false;
}

TelemetryData SensorManager::sample(const uint32_t nowMs) {
    if (config::kSensorSimulationEnabled) {
        return simulatedSample(nowMs);
    }

    if (!sensorDetected_ || !backendReady_) {
        // Self-recovery: reinitialise if the chip stalled
        if (sensorDetected_ &&
            (nowMs - backendStartMs_) > kSensorRecoveryMs) {
            Serial.println("[sensor] reinit attempt");
            backendReady_ = beginHardwareBackend();
            resetSignalState();
        }
        return invalidSample(nowMs);
    }

    // Warmup — drain FIFO silently
    if ((nowMs - backendStartMs_) < config::kSensorWarmupMs) {
        sensor_.check();
        while (sensor_.available()) {
            sensor_.getFIFOIR();
            sensor_.getFIFORed();
            sensor_.nextSample();
        }
        lastSampleMs_     = nowMs;
        lastFifoSampleMs_ = nowMs;
        return invalidSample(nowMs);
    }

    // Drain FIFO — assign synthetic timestamps 40 ms apart so beat deltas
    // are meaningful even when multiple samples arrive in one 100 ms drain.
    sensor_.check();
    bool gotSamples = false;
    while (sensor_.available()) {
        const uint32_t ir  = sensor_.getFIFOIR();
        const uint32_t red = sensor_.getFIFORed();
        sensor_.nextSample();

        lastSampleMs_ += 40U;
        if (lastSampleMs_ > nowMs) lastSampleMs_ = nowMs;

        lastIrValue_      = ir;
        lastRedValue_     = red;
        lastFifoSampleMs_ = nowMs;
        gotSamples        = true;

        processSample(ir, red, lastSampleMs_);
    }

    // Watchdog: if finger is present but FIFO is dry for too long, reinit
    if (!gotSamples && lastIrValue_ >= kIrFingerThreshold &&
        (nowMs - lastFifoSampleMs_) > kSensorRecoveryMs) {
        Serial.println("[sensor] FIFO stall — reinit");
        backendReady_ = beginHardwareBackend();
        resetSignalState();
        return invalidSample(nowMs);
    }

    // Debug print every 2 s
    if ((nowMs - lastDebugPrintMs_) >= 2000U) {
        lastDebugPrintMs_ = nowMs;
        Serial.printf("[sensor] IR=%lu Red=%lu beats=%u spo2=%u valid=%s\n",
                      static_cast<unsigned long>(lastIrValue_),
                      static_cast<unsigned long>(lastRedValue_),
                      static_cast<unsigned int>(hrWindowCount_),
                      static_cast<unsigned int>(lastSpO2_),
                      (lastIrValue_ >= kIrFingerThreshold) ? "finger" : "no-finger");
    }

    // No finger — also reset stale state so old beats don't contaminate new session
    if (lastIrValue_ < kIrFingerThreshold) {
        if (hrWindowCount_ > 0 || spO2Initialized_) resetSignalState();
        return invalidSample(nowMs);
    }

    // Need at least 2 beats for a stable average
    if (hrWindowCount_ < 2) {
        return invalidSample(nowMs);
    }

    // Median-of-8 outlier rejection: sort a copy and take middle values
    uint16_t sorted[kHrWindowSize];
    const uint8_t n = hrWindowCount_;
    for (uint8_t i = 0; i < n; i++) sorted[i] = heartRateWindow_[i];
    // Simple insertion sort (n ≤ 8, negligible cost)
    for (uint8_t i = 1; i < n; i++) {
        uint16_t key = sorted[i];
        int8_t   j   = static_cast<int8_t>(i) - 1;
        while (j >= 0 && sorted[j] > key) { sorted[j + 1] = sorted[j]; j--; }
        sorted[j + 1] = key;
    }
    // Use middle 50 % of sorted values (drop lowest and highest quartile)
    const uint8_t lo  = n / 4;
    const uint8_t hi  = n - n / 4;
    uint32_t hrSum  = 0;
    uint8_t  hrCnt  = 0;
    for (uint8_t i = lo; i < hi; i++) { hrSum += sorted[i]; hrCnt++; }
    const uint16_t avgHr = (hrCnt > 0) ? static_cast<uint16_t>(hrSum / hrCnt) : sorted[n / 2];

    if (avgHr < config::kHeartRateMinBpm || avgHr > config::kHeartRateMaxBpm) {
        return invalidSample(nowMs);
    }

    // SpO2 — use EMA-smoothed value; 0 means not yet computed
    const uint8_t spo2 = (spO2EmaInit_ &&
                          lastSpO2_ >= config::kSpo2MinPercent &&
                          lastSpO2_ <= config::kSpo2MaxPercent)
                         ? lastSpO2_ : 0U;

    TelemetryData t{};
    t.timestampMs    = nowMs;
    t.heartRateBpm   = avgHr;
    t.spo2Percent    = spo2;
    t.valid          = (avgHr >= config::kHeartRateMinBpm &&
                        spo2   >= config::kSpo2MinPercent);
    t.simulated      = false;
    t.sensorDetected = true;
    return t;
}

void SensorManager::processSample(const uint32_t ir, const uint32_t red,
                                  const uint32_t nowMs) {
    // ── Beat detection ───────────────────────────────────────────────────
    if (checkForBeat(static_cast<int32_t>(ir))) {
        const uint32_t delta = nowMs - lastBeatMs_;
        lastBeatMs_ = nowMs;

        // Accept beats in the 30–220 BPM range (272 ms – 2000 ms interval)
        if (delta >= 272U && delta <= 2000U) {
            const uint16_t bpm = static_cast<uint16_t>(60000U / delta);
            heartRateWindow_[hrWindowCursor_] = bpm;
            hrWindowCursor_ = (hrWindowCursor_ + 1U) % kHrWindowSize;
            if (hrWindowCount_ < kHrWindowSize) hrWindowCount_++;
        }
    }

    // ── SpO2 estimation ──────────────────────────────────────────────────
    const float fIr  = static_cast<float>(ir);
    const float fRed = static_cast<float>(red);

    // Bootstrap DC estimates once signal is strong enough
    if (!spO2Initialized_) {
        if (ir >= kSpO2BootstrapIr) {
            irDcEstimate_    = fIr;
            redDcEstimate_   = fRed;
            spO2Initialized_ = true;
        }
        return;
    }

    // Exponential moving average for DC (tau ≈ 20 samples at 25 Hz)
    irDcEstimate_  = 0.95f * irDcEstimate_  + 0.05f * fIr;
    redDcEstimate_ = 0.95f * redDcEstimate_ + 0.05f * fRed;

    // AC = deviation from DC
    const float irAc  = fIr  - irDcEstimate_;
    const float redAc = fRed - redDcEstimate_;

    irAcSqSum_  += irAc  * irAc;
    redAcSqSum_ += redAc * redAc;
    ratioSampleCount_++;

    // Compute SpO2 every 50 samples (≈ 2 s at 25 Hz)
    if (ratioSampleCount_ >= 50) {
        if (irDcEstimate_ > 1.0f && redDcEstimate_ > 1.0f) {
            const float irAcRms  = sqrtf(irAcSqSum_  / ratioSampleCount_);
            const float redAcRms = sqrtf(redAcSqSum_ / ratioSampleCount_);

            // Modulation depth check — reject weak/artefact signals
            const float irMod  = irAcRms  / irDcEstimate_;
            const float redMod = redAcRms / redDcEstimate_;

            if (irMod >= kMinModDepth && redMod >= kMinModDepth && irAcRms > 0.1f) {
                // Perfusion ratio R = (AC_red/DC_red) / (AC_ir/DC_ir)
                const float R = redMod / irMod;

                // Sanity-check R before applying the calibration curve.
                // Values outside [0.4, 1.8] are physically impossible for human
                // SpO2 (70–100 %) and indicate motion artifact or poor contact.
                // Skipping these prevents the EMA from being poisoned by
                // outlier windows.
                if (R < 0.4f || R > 1.8f) {
                    irAcSqSum_        = 0.0f;
                    redAcSqSum_       = 0.0f;
                    ratioSampleCount_ = 0;
                    return;
                }

                // Maxim AN6410 quadratic calibration curve — significantly more
                // accurate than the linear 110-25R approximation across the
                // clinically relevant SpO2 range (70–100 %).
                // SpO2 = -45.060·R² + 30.354·R + 94.845
                const float spo2f = -45.060f * R * R + 30.354f * R + 94.845f;
                const int   spo2i = static_cast<int>(spo2f + 0.5f);  // round
                const uint8_t raw = static_cast<uint8_t>(constrain(spo2i, 0, 100));

                // EMA smoothing to suppress per-window jitter
                if (!spO2EmaInit_) {
                    spO2Ema_      = static_cast<float>(raw);
                    spO2EmaInit_  = true;
                } else {
                    spO2Ema_ = kSpO2EmaAlpha * raw + (1.0f - kSpO2EmaAlpha) * spO2Ema_;
                }
                lastSpO2_ = static_cast<uint8_t>(spO2Ema_ + 0.5f);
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
