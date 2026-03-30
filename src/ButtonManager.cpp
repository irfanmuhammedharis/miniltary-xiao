#include "ButtonManager.hpp"

namespace app {

void ButtonManager::begin() {
  const uint32_t nowMs = millis();
  for (auto& button : buttons_) {
    pinMode(button.pin, INPUT_PULLUP);
    const bool pressed = digitalRead(button.pin) == LOW;
    button.runtime.rawPressed = pressed;
    button.runtime.stablePressed = pressed;
    button.runtime.lastEdgeMs = nowMs;
    button.runtime.pressStartMs = nowMs;
  }
}

bool ButtonManager::poll(const uint32_t nowMs, ButtonEvent& event) {
  for (auto& button : buttons_) {
    if (updateButton(button, nowMs, event)) {
      return true;
    }
  }

  return false;
}

bool ButtonManager::updateButton(ButtonDescriptor& button, const uint32_t nowMs,
                                 ButtonEvent& event) {
  const bool rawPressed = digitalRead(button.pin) == LOW;
  auto& runtime = button.runtime;

  if (rawPressed != runtime.rawPressed) {
    runtime.rawPressed = rawPressed;
    runtime.lastEdgeMs = nowMs;
  }

  if ((nowMs - runtime.lastEdgeMs) < config::kDebounceMs) {
    return false;
  }

  if (runtime.stablePressed != runtime.rawPressed) {
    runtime.stablePressed = runtime.rawPressed;

    if (runtime.stablePressed) {
      runtime.pressStartMs = nowMs;
      runtime.longPressReported = false;
      return false;
    }

    if (!runtime.longPressReported) {
      event.button = button.id;
      event.type = ButtonEventType::ShortPress;
      event.durationMs = nowMs - runtime.pressStartMs;
      event.eventMs = nowMs;
      return true;
    }

    return false;
  }

  if (runtime.stablePressed && !runtime.longPressReported &&
      (nowMs - runtime.pressStartMs) >= config::kLongPressMs) {
    runtime.longPressReported = true;
    event.button = button.id;
    event.type = ButtonEventType::LongPress;
    event.durationMs = nowMs - runtime.pressStartMs;
    event.eventMs = nowMs;
    return true;
  }

  return false;
}

}  // namespace app
