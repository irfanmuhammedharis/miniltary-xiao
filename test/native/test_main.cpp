// =============================================================================
// Native unit tests — XIAO Military Field Monitor firmware
// Covers: AlertManager (15 cases), AppTypes (11 cases), ButtonManager (7 cases)
// Framework: Unity (via PlatformIO)
// Build env: [env:native] — no hardware required
// =============================================================================

#include <unity.h>

// ---------------------------------------------------------------------------
// Mock function definitions (needed by ButtonManager → Arduino.h declarations)
// AlertManager and AppTypes do not call any of these at runtime.
// ---------------------------------------------------------------------------

static uint32_t g_mock_ms  = 0;  // controlled by setUp / test bodies
static int      g_nav_state = 1;  // 1=HIGH (released), 0=LOW (pressed)
static int      g_sos_state = 1;

extern "C" {
    uint32_t millis(void)                      { return g_mock_ms; }
    void     pinMode(uint8_t, uint8_t)         {}
    int      digitalRead(uint8_t pin)          {
        if (pin == 1) return g_nav_state;
        if (pin == 2) return g_sos_state;
        return 1;
    }
    void     digitalWrite(uint8_t, uint8_t)    {}
    void     yield(void)                       {}
}

// ---------------------------------------------------------------------------
// Headers under test (implementations come from src/ via build_src_filter)
// ---------------------------------------------------------------------------
#include "AlertManager.hpp"
#include "AppTypes.hpp"
#include "ButtonManager.hpp"

using namespace app;

// ---------------------------------------------------------------------------
// Unity lifecycle hooks
// ---------------------------------------------------------------------------
void setUp(void) {
    g_mock_ms   = 0;
    g_nav_state = 1;
    g_sos_state = 1;
}

void tearDown(void) {}

// =============================================================================
// SECTION 1: AlertManager tests
// AlertManager is purely stateless: all methods take const& state and return
// a new state.  No FreeRTOS, no hardware — 100% testable on native.
// =============================================================================

// TC-AM-01  trigger() sets the alert level (Low)
void test_alert_trigger_sets_low_level() {
    AlertManager mgr;
    AlertState state{};
    AlertState r = mgr.trigger(AlertLevel::Low, state, 1000);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(AlertLevel::Low),
                      static_cast<uint8_t>(r.activeLevel));
}

// TC-AM-02  trigger() sets the alert level (High)
void test_alert_trigger_sets_high_level() {
    AlertManager mgr;
    AlertState state{};
    AlertState r = mgr.trigger(AlertLevel::High, state, 1000);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(AlertLevel::High),
                      static_cast<uint8_t>(r.activeLevel));
}

// TC-AM-03  trigger() always sets pendingTransmission = true
void test_alert_trigger_sets_pending() {
    AlertManager mgr;
    AlertState state{};
    state.pendingTransmission = false;
    AlertState r = mgr.trigger(AlertLevel::Low, state, 1000);
    TEST_ASSERT_TRUE(r.pendingTransmission);
}

// TC-AM-04  trigger() records the timestamp
void test_alert_trigger_updates_timestamp() {
    AlertManager mgr;
    AlertState state{};
    AlertState r = mgr.trigger(AlertLevel::Low, state, 5000);
    TEST_ASSERT_EQUAL_UINT32(5000, r.lastTriggerMs);
}

// TC-AM-05  trigger() does not change sentCount
void test_alert_trigger_preserves_sent_count() {
    AlertManager mgr;
    AlertState state{};
    state.sentCount = 7;
    AlertState r = mgr.trigger(AlertLevel::Low, state, 1000);
    TEST_ASSERT_EQUAL_UINT32(7, r.sentCount);
}

// TC-AM-06  markTransmitted() clears pendingTransmission
void test_alert_mark_transmitted_clears_pending() {
    AlertManager mgr;
    AlertState state{};
    state.pendingTransmission = true;
    AlertState r = mgr.markTransmitted(state);
    TEST_ASSERT_FALSE(r.pendingTransmission);
}

// TC-AM-07  markTransmitted() increments sentCount when pending
void test_alert_mark_transmitted_increments_count() {
    AlertManager mgr;
    AlertState state{};
    state.pendingTransmission = true;
    state.sentCount = 3;
    AlertState r = mgr.markTransmitted(state);
    TEST_ASSERT_EQUAL_UINT32(4, r.sentCount);
}

// TC-AM-08  markTransmitted() does NOT increment sentCount when not pending
void test_alert_mark_transmitted_no_increment_when_not_pending() {
    AlertManager mgr;
    AlertState state{};
    state.pendingTransmission = false;
    state.sentCount = 5;
    AlertState r = mgr.markTransmitted(state);
    TEST_ASSERT_EQUAL_UINT32(5, r.sentCount);
}

// TC-AM-09  clearIfExpired() blocks expiry while pendingTransmission=true
void test_alert_no_expire_while_pending() {
    AlertManager mgr;
    AlertState state{};
    state.activeLevel         = AlertLevel::Low;
    state.pendingTransmission = true;
    state.lastTriggerMs       = 0;
    // 30 s elapsed, hold=15 s — but pending=true must block expiry
    AlertState r = mgr.clearIfExpired(state, 30000);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(AlertLevel::Low),
                      static_cast<uint8_t>(r.activeLevel));
}

// TC-AM-10  clearIfExpired() does NOT expire before kAlertHoldMs (15 000 ms)
void test_alert_no_expire_before_hold_time() {
    AlertManager mgr;
    AlertState state{};
    state.activeLevel         = AlertLevel::High;
    state.pendingTransmission = false;
    state.lastTriggerMs       = 0;
    // 14 999 ms < 15 000 ms — must NOT expire
    AlertState r = mgr.clearIfExpired(state, 14999);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(AlertLevel::High),
                      static_cast<uint8_t>(r.activeLevel));
}

// TC-AM-11  clearIfExpired() expires at exactly kAlertHoldMs elapsed
void test_alert_expires_at_hold_time() {
    AlertManager mgr;
    AlertState state{};
    state.activeLevel         = AlertLevel::Low;
    state.pendingTransmission = false;
    state.lastTriggerMs       = 0;
    // exactly 15 000 ms — must expire
    AlertState r = mgr.clearIfExpired(state, 15000);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(AlertLevel::None),
                      static_cast<uint8_t>(r.activeLevel));
}

// TC-AM-12  clearIfExpired() does nothing when activeLevel is already None
void test_alert_no_change_when_already_none() {
    AlertManager mgr;
    AlertState state{};
    state.activeLevel = AlertLevel::None;
    AlertState r = mgr.clearIfExpired(state, 99999);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(AlertLevel::None),
                      static_cast<uint8_t>(r.activeLevel));
}

// TC-AM-13  clear() sets activeLevel to None immediately
void test_alert_clear_sets_none() {
    AlertManager mgr;
    AlertState state{};
    state.activeLevel = AlertLevel::High;
    AlertState r = mgr.clear(state, 1000);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(AlertLevel::None),
                      static_cast<uint8_t>(r.activeLevel));
}

// TC-AM-14  clear() clears pendingTransmission
void test_alert_clear_clears_pending() {
    AlertManager mgr;
    AlertState state{};
    state.pendingTransmission = true;
    AlertState r = mgr.clear(state, 1000);
    TEST_ASSERT_FALSE(r.pendingTransmission);
}

// TC-AM-15  clear() updates lastTriggerMs
void test_alert_clear_updates_timestamp() {
    AlertManager mgr;
    AlertState state{};
    AlertState r = mgr.clear(state, 8888);
    TEST_ASSERT_EQUAL_UINT32(8888, r.lastTriggerMs);
}

// =============================================================================
// SECTION 2: AppTypes toString() tests
// Note: the web-portal API documentation uses title-case strings ("None",
// "Low", "LinkUp") but the implementation returns upper-case abbreviations
// ("NONE", "LOW", "LINK").  These tests verify the ACTUAL code behaviour.
// =============================================================================

// TC-AT-01 to TC-AT-04  UiScreen strings
void test_tostring_screen_home()         { TEST_ASSERT_EQUAL_STRING("HOME",  toString(UiScreen::Home)); }
void test_tostring_screen_network()      { TEST_ASSERT_EQUAL_STRING("NET",   toString(UiScreen::Network)); }
void test_tostring_screen_alert()        { TEST_ASSERT_EQUAL_STRING("ALERT", toString(UiScreen::Alert)); }
void test_tostring_screen_diagnostics()  { TEST_ASSERT_EQUAL_STRING("DIAG",  toString(UiScreen::Diagnostics)); }

// TC-AT-05 to TC-AT-07  AlertLevel strings
void test_tostring_alert_none()          { TEST_ASSERT_EQUAL_STRING("NONE",  toString(AlertLevel::None)); }
void test_tostring_alert_low()           { TEST_ASSERT_EQUAL_STRING("LOW",   toString(AlertLevel::Low)); }
void test_tostring_alert_high()          { TEST_ASSERT_EQUAL_STRING("HIGH",  toString(AlertLevel::High)); }

// TC-AT-08 to TC-AT-11  NetworkState strings
void test_tostring_network_booting()     { TEST_ASSERT_EQUAL_STRING("BOOT",  toString(NetworkState::Booting)); }
void test_tostring_network_waiting()     { TEST_ASSERT_EQUAL_STRING("WAIT",  toString(NetworkState::WaitingForModule)); }
void test_tostring_network_linkup()      { TEST_ASSERT_EQUAL_STRING("LINK",  toString(NetworkState::LinkUp)); }
void test_tostring_network_degraded()    { TEST_ASSERT_EQUAL_STRING("DEGR",  toString(NetworkState::Degraded)); }

// =============================================================================
// SECTION 3: ButtonManager tests
// ButtonManager only depends on digitalRead(), millis(), and pinMode()
// — all mocked above.  poll() accepts an explicit nowMs so time is fully
// deterministic without needing millis() after begin().
//
// Timing reference (from AppConfig):
//   kDebounceMs  = 35 ms
//   kLongPressMs = 1200 ms
//
// Poll sequence for a short press on the NAV button:
//   T=0    press (g_nav_state=0), poll(0)   → raw changes, lastEdgeMs=0, ret false
//   T=35   poll(35)                         → debounce expires, stable→pressed,
//                                              pressStartMs=35, ret false
//   T=36   release (g_nav_state=1), poll(36)→ raw changes, lastEdgeMs=36, ret false
//   T=71   poll(71)                         → debounce expires on release,
//                                              stable→released, emit ShortPress
// =============================================================================

// TC-BM-01  No event generated before any button is pressed
void test_button_no_event_initially() {
    ButtonManager mgr;
    mgr.begin();  // millis()=0, both pins HIGH (not pressed)
    ButtonEvent evt{};
    TEST_ASSERT_FALSE(mgr.poll(10, evt));
}

// TC-BM-02  No event while still within debounce window after a press
void test_button_no_event_within_debounce() {
    ButtonManager mgr;
    mgr.begin();
    g_nav_state = 0;              // press
    ButtonEvent evt{};
    mgr.poll(0, evt);             // raw changes, lastEdgeMs=0
    TEST_ASSERT_FALSE(mgr.poll(34, evt));  // 34 ms < 35 ms debounce
}

// TC-BM-03  NAV button short press produces a ShortPress / Navigation event
void test_button_nav_short_press() {
    ButtonManager mgr;
    mgr.begin();
    ButtonEvent evt{};

    // Press and wait for debounce
    g_nav_state = 0;
    mgr.poll(0,  evt);   // raw edge recorded
    mgr.poll(35, evt);   // debounce expires → stable=pressed, pressStartMs=35

    // Release and wait for debounce
    g_nav_state = 1;
    mgr.poll(36, evt);   // raw edge recorded
    bool got = mgr.poll(71, evt);  // (71-36)=35 ≥ debounce → ShortPress

    TEST_ASSERT_TRUE(got);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(ButtonId::Navigation),
                      static_cast<uint8_t>(evt.button));
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(ButtonEventType::ShortPress),
                      static_cast<uint8_t>(evt.type));
}

// TC-BM-04  SOS button short press produces ShortPress / Sos event
void test_button_sos_short_press() {
    ButtonManager mgr;
    mgr.begin();
    ButtonEvent evt{};

    g_sos_state = 0;
    mgr.poll(0,  evt);
    mgr.poll(35, evt);
    g_sos_state = 1;
    mgr.poll(36, evt);
    bool got = mgr.poll(71, evt);

    TEST_ASSERT_TRUE(got);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(ButtonId::Sos),
                      static_cast<uint8_t>(evt.button));
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(ButtonEventType::ShortPress),
                      static_cast<uint8_t>(evt.type));
}

// TC-BM-05  NAV button held ≥ kLongPressMs fires a LongPress event
void test_button_nav_long_press() {
    ButtonManager mgr;
    mgr.begin();
    ButtonEvent evt{};

    // Press and debounce (pressStartMs = 35)
    g_nav_state = 0;
    mgr.poll(0,  evt);
    mgr.poll(35, evt);  // stable=pressed, pressStartMs=35

    // Just before the threshold: 35 + 1199 = 1234 ms
    TEST_ASSERT_FALSE(mgr.poll(1234, evt));  // (1234-35)=1199 < 1200

    // Exactly at the threshold: 35 + 1200 = 1235 ms
    bool got = mgr.poll(1235, evt);          // (1235-35)=1200 ≥ 1200 → LongPress

    TEST_ASSERT_TRUE(got);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(ButtonEventType::LongPress),
                      static_cast<uint8_t>(evt.type));
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(ButtonId::Navigation),
                      static_cast<uint8_t>(evt.button));
}

// TC-BM-06  A long press fires exactly once (longPressReported guard)
void test_button_long_press_fires_only_once() {
    ButtonManager mgr;
    mgr.begin();
    ButtonEvent evt{};

    g_nav_state = 0;
    mgr.poll(0,    evt);
    mgr.poll(35,   evt);   // pressStartMs=35
    mgr.poll(1235, evt);   // LongPress fires, longPressReported=true

    // Keep holding well past the threshold
    TEST_ASSERT_FALSE(mgr.poll(2000, evt));
    TEST_ASSERT_FALSE(mgr.poll(5000, evt));
}

// TC-BM-07  After a long press, releasing the button does NOT fire ShortPress
void test_button_no_short_press_after_long_press() {
    ButtonManager mgr;
    mgr.begin();
    ButtonEvent evt{};

    g_nav_state = 0;
    mgr.poll(0,    evt);
    mgr.poll(35,   evt);   // pressStartMs=35
    mgr.poll(1235, evt);   // LongPress fires, longPressReported=true

    // Release
    g_nav_state = 1;
    mgr.poll(1236, evt);   // raw changes, lastEdgeMs=1236
    bool got = mgr.poll(1271, evt);  // (1271-1236)=35 → debounce expires on release
                                      // but longPressReported=true → NO ShortPress
    TEST_ASSERT_FALSE(got);
}

// =============================================================================
// main — PlatformIO native test runner entry point
// =============================================================================
int main(int argc, char** argv) {
    UNITY_BEGIN();

    // --- AlertManager ---
    RUN_TEST(test_alert_trigger_sets_low_level);
    RUN_TEST(test_alert_trigger_sets_high_level);
    RUN_TEST(test_alert_trigger_sets_pending);
    RUN_TEST(test_alert_trigger_updates_timestamp);
    RUN_TEST(test_alert_trigger_preserves_sent_count);
    RUN_TEST(test_alert_mark_transmitted_clears_pending);
    RUN_TEST(test_alert_mark_transmitted_increments_count);
    RUN_TEST(test_alert_mark_transmitted_no_increment_when_not_pending);
    RUN_TEST(test_alert_no_expire_while_pending);
    RUN_TEST(test_alert_no_expire_before_hold_time);
    RUN_TEST(test_alert_expires_at_hold_time);
    RUN_TEST(test_alert_no_change_when_already_none);
    RUN_TEST(test_alert_clear_sets_none);
    RUN_TEST(test_alert_clear_clears_pending);
    RUN_TEST(test_alert_clear_updates_timestamp);

    // --- AppTypes ---
    RUN_TEST(test_tostring_screen_home);
    RUN_TEST(test_tostring_screen_network);
    RUN_TEST(test_tostring_screen_alert);
    RUN_TEST(test_tostring_screen_diagnostics);
    RUN_TEST(test_tostring_alert_none);
    RUN_TEST(test_tostring_alert_low);
    RUN_TEST(test_tostring_alert_high);
    RUN_TEST(test_tostring_network_booting);
    RUN_TEST(test_tostring_network_waiting);
    RUN_TEST(test_tostring_network_linkup);
    RUN_TEST(test_tostring_network_degraded);

    // --- ButtonManager ---
    RUN_TEST(test_button_no_event_initially);
    RUN_TEST(test_button_no_event_within_debounce);
    RUN_TEST(test_button_nav_short_press);
    RUN_TEST(test_button_sos_short_press);
    RUN_TEST(test_button_nav_long_press);
    RUN_TEST(test_button_long_press_fires_only_once);
    RUN_TEST(test_button_no_short_press_after_long_press);

    return UNITY_END();
}
