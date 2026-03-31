#pragma once

#include <Arduino.h>
#include <HardwareSerial.h>

#include "AppConfig.hpp"
#include "AppTypes.hpp"

namespace app {

// ---------------------------------------------------------------------------
// GpsManager — reads NMEA sentences from a Neo-6M on Serial2 and provides
// a GpsData snapshot.  Parses $GPRMC / $GNRMC for position validity.
// ---------------------------------------------------------------------------
class GpsManager {
 public:
    GpsManager();

    void begin();
    void tick();
    GpsData data() const { return data_; }

 private:
    void   handleChar(char c);
    bool   parseLine(const char* line);
    bool   parseRmc(const char* line);
    bool   getField(const char* sentence, int fieldIdx,
                    char* out, size_t outLen) const;
    float  nmeaToDecimal(float nmea, char direction) const;

    HardwareSerial gpsSerial_;
    GpsData        data_{};
    char           lineBuf_[100]{};
    size_t         lineLen_{0};
};

}  // namespace app
