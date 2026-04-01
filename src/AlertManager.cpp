#include "AlertManager.hpp"

namespace app {

CommandState CommandManager::trigger(const CommandType cmd,
                                     const CommandState& current,
                                     const uint32_t nowMs) const {
    CommandState next = current;
    next.activeCommand       = cmd;
    next.lastTriggerMs       = nowMs;
    next.pendingTransmission = true;
    return next;
}

CommandState CommandManager::markTransmitted(const CommandState& current) const {
    CommandState next = current;
    if (next.pendingTransmission) {
        next.pendingTransmission = false;
        next.sentCount++;
    }
    return next;
}

CommandState CommandManager::clearIfExpired(const CommandState& current,
                                            const uint32_t nowMs) const {
    CommandState next = current;
    const bool active  = next.activeCommand != CommandType::None;
    // Expire regardless of pendingTransmission: if network is down the flag
    // stays true forever and the command would never auto-clear otherwise.
    const bool expired = active &&
                         (nowMs - next.lastTriggerMs) >= config::kCommandHoldMs;
    if (expired) {
        next.activeCommand = CommandType::None;
    }
    return next;
}

CommandState CommandManager::clear(const CommandState& current,
                                   const uint32_t nowMs) const {
    CommandState next = current;
    next.activeCommand       = CommandType::None;
    next.pendingTransmission = false;
    next.lastTriggerMs       = nowMs;
    return next;
}

}  // namespace app
