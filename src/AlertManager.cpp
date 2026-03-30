#include "AlertManager.hpp"

namespace app {

AlertState AlertManager::trigger(const AlertLevel level,
                                 const AlertState& current,
                                 const uint32_t nowMs) const {
  AlertState next = current;
  next.activeLevel = level;
  next.lastTriggerMs = nowMs;
  next.pendingTransmission = true;
  return next;
}

AlertState AlertManager::markTransmitted(const AlertState& current) const {
  AlertState next = current;
  if (next.pendingTransmission) {
    next.pendingTransmission = false;
    next.sentCount++;
  }
  return next;
}

AlertState AlertManager::clearIfExpired(const AlertState& current,
                                        const uint32_t nowMs) const {
  AlertState next = current;
  const bool active = next.activeLevel != AlertLevel::None;
  const bool expired =
      active && !next.pendingTransmission &&
      (nowMs - next.lastTriggerMs) >= config::kAlertHoldMs;

  if (expired) {
    next.activeLevel = AlertLevel::None;
  }

  return next;
}

AlertState AlertManager::clear(const AlertState& current,
                               const uint32_t nowMs) const {
  AlertState next = current;
  next.activeLevel = AlertLevel::None;
  next.pendingTransmission = false;
  next.lastTriggerMs = nowMs;
  return next;
}

}  // namespace app
