#include "GpsManager.hpp"

#include <cstdlib>
#include <cstring>

namespace app {

GpsManager::GpsManager() : gpsSerial_(2) {}

void GpsManager::begin() {
    gpsSerial_.begin(config::kGpsUartBaud, SERIAL_8N1,
                     config::kGpsRxPin, config::kGpsTxPin);
    Serial.printf("[gps] uart=%lu rx=%u tx=%u\n",
                  static_cast<unsigned long>(config::kGpsUartBaud),
                  config::kGpsRxPin, config::kGpsTxPin);
}

void GpsManager::tick() {
    while (gpsSerial_.available() > 0) {
        const int raw = gpsSerial_.read();
        if (raw < 0) break;
        handleChar(static_cast<char>(raw));
    }
}

void GpsManager::handleChar(const char c) {
    if (c == '\r') return;

    if (c == '\n') {
        lineBuf_[lineLen_] = '\0';
        if (lineLen_ > 0) {
            parseLine(lineBuf_);
        }
        lineLen_ = 0;
        return;
    }

    if (lineLen_ < (sizeof(lineBuf_) - 1U)) {
        lineBuf_[lineLen_++] = c;
    } else {
        lineLen_ = 0;  // overflow — reset
    }
}

bool GpsManager::parseLine(const char* line) {
    // Accept $GPRMC or $GNRMC
    if (strncmp(line, "$GPRMC,", 7) == 0 ||
        strncmp(line, "$GNRMC,", 7) == 0) {
        return parseRmc(line);
    }
    return false;
}

// $GPRMC,HHMMSS.ss,A,DDMM.MMMM,N,DDDMM.MMMM,E,...*XX
// Fields after sentence ID (field 0 = time, field 1 = status, ...):
//  1 = status   A=active V=void
//  2 = latitude DDMM.MMMM
//  3 = N/S
//  4 = longitude DDDMM.MMMM
//  5 = E/W
bool GpsManager::parseRmc(const char* line) {
    char status[4]{};
    char latStr[16]{};
    char nsStr[4]{};
    char lonStr[16]{};
    char ewStr[4]{};

    // Default to invalid — only set true on a complete, validated fix
    data_.valid = false;

    if (!getField(line, 1, status, sizeof(status)))  return false;

    // Check fix status before extracting position fields.
    // When fix is void ('V'), lat/lon fields are often empty.
    if (status[0] != 'A') return true;  // parsed OK, just no fix

    if (!getField(line, 2, latStr, sizeof(latStr)))  return false;
    if (!getField(line, 3, nsStr,  sizeof(nsStr)))   return false;
    if (!getField(line, 4, lonStr, sizeof(lonStr)))  return false;
    if (!getField(line, 5, ewStr,  sizeof(ewStr)))   return false;

    // Validate fields look numeric before calling atof — atof("") returns 0.0
    // silently, which would map to 0°N 0°E (Gulf of Guinea).
    if (latStr[0] < '0' || latStr[0] > '9') return false;
    if (lonStr[0] < '0' || lonStr[0] > '9') return false;

    const float rawLat = atof(latStr);
    const float rawLon = atof(lonStr);

    data_.latitudeDeg  = nmeaToDecimal(rawLat, nsStr[0]);
    data_.longitudeDeg = nmeaToDecimal(rawLon, ewStr[0]);
    data_.valid        = true;
    data_.timestampMs  = millis();
    return true;
}

// Returns field at fieldIdx (1-based, where 1 is the first field after the
// sentence identifier "$GPRMCxx,").
bool GpsManager::getField(const char* sentence, const int fieldIdx,
                           char* out, const size_t outLen) const {
    if (out == nullptr || outLen == 0) return false;

    int  field = 0;
    int  i     = 0;
    int  outPos = 0;

    // Skip sentence ID (e.g. "$GPRMC")
    while (sentence[i] && sentence[i] != ',') i++;
    if (!sentence[i]) return false;
    i++;  // skip the comma after ID

    while (field < fieldIdx) {
        while (sentence[i] && sentence[i] != ',' && sentence[i] != '*') i++;
        if (!sentence[i] || sentence[i] == '*') return false;
        i++;
        field++;
    }

    while (sentence[i] && sentence[i] != ',' && sentence[i] != '*' &&
           outPos < static_cast<int>(outLen) - 1) {
        out[outPos++] = sentence[i++];
    }
    out[outPos] = '\0';
    return outPos > 0;
}

// NMEA format DDMM.MMMM → decimal degrees
float GpsManager::nmeaToDecimal(const float nmea, const char direction) const {
    const int   degrees = static_cast<int>(nmea / 100.0f);
    const float minutes = nmea - degrees * 100.0f;
    float decimal = degrees + minutes / 60.0f;
    if (direction == 'S' || direction == 'W') decimal = -decimal;
    return decimal;
}

}  // namespace app
