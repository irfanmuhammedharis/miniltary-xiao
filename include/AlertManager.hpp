#pragma once

#include "AppConfig.hpp"
#include "AppTypes.hpp"

namespace app {

// ---------------------------------------------------------------------------
// CommandManager — stateless tactical-command state machine.
// All methods take a const& current state and return a new state.
// ---------------------------------------------------------------------------
class CommandManager {
 public:
    CommandState trigger(CommandType cmd, const CommandState& current,
                         uint32_t nowMs) const;
    CommandState markTransmitted(const CommandState& current) const;
    CommandState clearIfExpired(const CommandState& current, uint32_t nowMs) const;
    CommandState clear(const CommandState& current, uint32_t nowMs) const;
};

// Backward-compatible alias so existing code that refers to AlertManager compiles.
using AlertManager = CommandManager;

}  // namespace app
