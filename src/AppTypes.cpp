#include "AppTypes.hpp"

namespace app {

const char* toString(const UiScreen screen) {
    switch (screen) {
        case UiScreen::Home:          return "HOME";
        case UiScreen::CommandMenu:   return "CMDS";
        case UiScreen::Network:       return "NET";
        case UiScreen::Diagnostics:   return "DIAG";
        case UiScreen::ActiveCommand: return "CMD";
        default:                      return "UNK";
    }
}

const char* toString(const NetworkState state) {
    switch (state) {
        case NetworkState::Booting:         return "BOOT";
        case NetworkState::WaitingForModule: return "WAIT";
        case NetworkState::LinkUp:          return "LINK";
        case NetworkState::Degraded:        return "DEGR";
        default:                            return "UNK";
    }
}

// Full command names — used in UART JSON and web portal
const char* toString(const CommandType cmd) {
    switch (cmd) {
        case CommandType::MissionCompleted:  return "Mission completed";
        case CommandType::NeedBackup:        return "Need backup";
        case CommandType::EnemySpotted:      return "Enemy spotted";
        case CommandType::AreaNotSafe:       return "Area not safe";
        case CommandType::SosImmediateHelp:  return "SOS - Need immediate help";
        case CommandType::Injured:           return "I am injured";
        case CommandType::UnderAttack:       return "Under attack";
        case CommandType::SharingLocation:   return "Sharing my location";
        case CommandType::HoldingPosition:   return "Holding position";
        default:                             return "None";
    }
}

// Short OLED labels — max ~18 chars so they fit with ">" prefix on 21-char display
const char* commandOledLabel(const CommandType cmd) {
    switch (cmd) {
        case CommandType::MissionCompleted:  return "Mission complete";
        case CommandType::NeedBackup:        return "Need backup";
        case CommandType::EnemySpotted:      return "Enemy spotted";
        case CommandType::AreaNotSafe:       return "Area not safe";
        case CommandType::SosImmediateHelp:  return "SOS:Immed.help";
        case CommandType::Injured:           return "I am injured";
        case CommandType::UnderAttack:       return "Under attack";
        case CommandType::SharingLocation:   return "Share location";
        case CommandType::HoldingPosition:   return "Holding position";
        default:                             return "None";
    }
}

}  // namespace app
