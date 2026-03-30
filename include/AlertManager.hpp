#pragma once

#include "AppConfig.hpp"
#include "AppTypes.hpp"

namespace app {

class AlertManager {
 public:
  AlertState trigger(AlertLevel level, const AlertState& current,
                     uint32_t nowMs) const;
  AlertState markTransmitted(const AlertState& current) const;
  AlertState clearIfExpired(const AlertState& current, uint32_t nowMs) const;
  AlertState clear(const AlertState& current, uint32_t nowMs) const;
};

}  // namespace app
