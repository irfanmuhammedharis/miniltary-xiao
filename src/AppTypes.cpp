#include "AppTypes.hpp"

namespace app {

const char* toString(const UiScreen screen) {
  switch (screen) {
    case UiScreen::Home:
      return "HOME";
    case UiScreen::Network:
      return "NET";
    case UiScreen::Alert:
      return "ALERT";
    case UiScreen::Diagnostics:
      return "DIAG";
    default:
      return "UNK";
  }
}

const char* toString(const AlertLevel level) {
  switch (level) {
    case AlertLevel::None:
      return "NONE";
    case AlertLevel::Low:
      return "LOW";
    case AlertLevel::High:
      return "HIGH";
    default:
      return "UNK";
  }
}

const char* toString(const NetworkState state) {
  switch (state) {
    case NetworkState::Booting:
      return "BOOT";
    case NetworkState::WaitingForModule:
      return "WAIT";
    case NetworkState::LinkUp:
      return "LINK";
    case NetworkState::Degraded:
      return "DEGR";
    default:
      return "UNK";
  }
}

}  // namespace app
