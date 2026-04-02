# miniltary-xiao Embedded System: In-Depth Code Lecture

---

## 1. System Overview
This project is a modular, RTOS-based embedded firmware for a Xiao/ESP32-class microcontroller, designed for real-time health monitoring, alerting, and web-based control. The system integrates multiple hardware peripherals (sensors, display, buttons, network, camera) and exposes a web portal for user interaction and diagnostics.

---

## 2. Main Application Flow

### 2.1 Entry Point (`main.cpp`)
- **Global Instance:** `AppController appController;`
- **setup():** Calls `appController.begin()` to initialize all subsystems.
- **loop():** Calls `appController.run()` to start the main application loop and RTOS tasks.

### 2.2 AppController: The Orchestrator
- Owns all subsystem managers as member variables.
- Initializes hardware, configures pins, seeds device ID, and sets up I2C, UART, and FreeRTOS tasks.
- Each major function (input, sensor, network, portal, camera, UI, diagnostics) runs in its own FreeRTOS task, created with explicit stack size and priority.

#### begin() Sequence (from `AppController.cpp`):
1. Serial port is initialized for debug output.
2. LED pin is set up for status indication.
3. Device ID is generated from ESP32 MAC.
4. System state is initialized and device ID stored.
5. I2C bus is started for sensor and display.
6. All managers are initialized:
   - `ButtonManager` (input pins)
   - `SensorManager` (I2C sensor)
   - `UiManager` (OLED display)
   - `NetworkManager` (UART for HaLow)
   - `PortalManager` (web server, AP config)
7. System state is updated with initial status from each manager.
8. FreeRTOS tasks are created for each subsystem.
9. Boot complete message is printed.

#### run():
- Main loop simply delays, as all work is done in tasks.

---

## 3. RTOS Task Model

### 3.1 Task Creation
- Each task is created with `xTaskCreate`, passing a static entry function and `this` pointer for context.
- Tasks:
  - **InputTask:** Handles button polling and event processing.
  - **SensorTask:** Samples sensor, updates state, and queues telemetry.
  - **NetworkTask:** Handles network tick, message transmission, alert sending, and alert expiry.
  - **PortalTask:** Handles web server client requests.
  - **CameraTask:** Handles camera polling and pan commands.
  - **UiTask:** Renders UI (OLED or serial fallback).
  - **DiagnosticsTask:** Updates diagnostics, toggles LED, prints status.

### 3.2 Task Function Example: `sensorTask()`
- Samples sensor via `SensorManager::sample()`.
- Updates telemetry in `SystemState`.
- Increments error counters if invalid.
- Queues telemetry for network transmission.
- Delays for configured period.

---

## 4. Subsystem Managers: Code Working Explanation

### 4.1 ButtonManager
- **begin():** Configures button pins as INPUT_PULLUP, initializes runtime state.
- **poll():** For each button, calls `updateButton()` to check for state changes.
- **updateButton():** Implements debouncing, long-press detection, and event generation. Returns true if a new event is detected.
- **Events:** Short press (button released before long-press threshold), long press (held beyond threshold).

### 4.2 SensorManager
- **begin():** Sets up I2C, probes for sensor, initializes backend (hardware or simulation).
- **sample():**
  - If simulation enabled, returns simulated data.
  - Otherwise, reads from hardware sensor, checks plausibility, applies smoothing (windowed average), and returns `TelemetryData`.
- **plausibleReading():** Ensures heart rate and SpO2 are within valid ranges.
- **smoothedSample():** Maintains a window of recent samples for averaging.

### 4.3 AlertManager
- **trigger():** Sets alert level, marks as pending transmission, updates timestamp.
- **markTransmitted():** Clears pending flag and increments sent count.
- **clearIfExpired():** Clears alert if hold time has elapsed and not pending.
- **clear():** Immediately clears alert state.

### 4.4 NetworkManager
- **begin():** Sets up UART, creates outbound message queue, initializes status.
- **enqueueTelemetry()/enqueueAlert():** Packages data into `OutboundMessage` and enqueues for transmission.
- **tick():**
  - Handles incoming serial data (parsing lines, updating status).
  - Handles outgoing messages (serializing to JSON, sending over UART).
  - Sends heartbeat at intervals.
  - Updates network state (LinkUp, WaitingForModule, Degraded) based on heartbeat health.
- **serviceOutgoing():** Dequeues and sends messages as JSON lines.
- **serviceIncoming():** Reads serial, parses lines, updates status (e.g., RSSI, heartbeat).

### 4.5 PortalManager
- **begin():**
  - Configures WiFi AP with static IP.
  - Sets up HTTP routes for root, status, SOS, camera pan, and not found.
  - Starts web server.
- **tick():** Handles HTTP client requests.
- **serviceCamera():**
  - Handles queued camera pan commands (forwards to ESP32-CAM via HTTP).
  - Polls camera status at intervals.
- **handleRoot():** Serves HTML portal page.
- **handleStatus():** Serves JSON with current system snapshot.
- **handleSos():** Triggers or clears alert via callbacks.
- **handleCameraPan():** Queues pan command for camera.
- **parseCameraStatus():** Parses JSON from camera node to update state.

### 4.6 UiManager
- **begin():** Initializes OLED display, falls back to serial if unavailable.
- **render():**
  - If OLED available, renders current screen (Home, Network, Alert, Diagnostics) with relevant data.
  - If not, prints summary to serial every 2 seconds.

### 4.7 SystemState
- **begin():** Initializes mutex and resets snapshot.
- **All setters:** Use mutex for thread safety.
- **snapshot():** Returns a copy of the current state.
- **updateTelemetry/Network/Alert/Portal/Camera:** Update respective fields.
- **incrementButtonEvents/SensorError/NetworkError:** Increment counters for diagnostics.
- **updateDiagnostics():** Updates uptime and free heap.

---

## 5. Data Structures
- **TelemetryData:** Heart rate, SpO2, timestamp, validity, simulation, sensor detection.
- **ButtonEvent:** Button ID, event type (short/long press), duration, timestamp.
- **AlertState:** Level, last trigger time, transmission status.
- **NetworkStatus:** State, module detection, link, heartbeat, message counts, RSSI.
- **PortalState/CameraState:** Web/camera status, IP, SSID, pan angle, stream URL.
- **SystemSnapshot:** Aggregates all above for UI/portal rendering.

---

## 6. Example Code Flow: SOS Alert
1. User presses SOS button (detected by `ButtonManager`).
2. `AppController::handleButtonEvent()` receives event, calls `triggerAlert()`.
3. `AlertManager::trigger()` updates alert state, marks as pending.
4. `SystemState` is updated with new alert.
5. `NetworkManager::enqueueAlert()` queues alert for transmission.
6. `UiManager` and `PortalManager` update displays/web status.
7. `NetworkTask` marks alert as transmitted when sent.
8. `AlertManager::clearIfExpired()` clears alert after hold time.

---

## 7. Design Patterns & Best Practices
- **Modular OOP:** Each subsystem is a class with clear responsibility.
- **RTOS Integration:** Tasks, queues, and semaphores for concurrency.
- **Defensive Programming:** Plausibility checks, error counters, and fallback modes.
- **Hardware Abstraction:** All hardware access is encapsulated in manager classes.
- **Testability:** Simulation and mock support for unit testing.

---

## 8. Extensibility & Customization
- New sensors or outputs can be added by extending the relevant manager and updating `AppController`.
- Web portal routes and UI screens are modular and can be expanded.
- All timing and hardware parameters are easily configurable in `AppConfig.hpp`.

---

## 9. Summary
This codebase demonstrates a robust, production-grade approach to embedded system design for health and safety monitoring. It leverages RTOS features, modular OOP, and hardware abstraction to deliver a maintainable, extensible, and reliable firmware platform suitable for real-world deployment.

---

*Prepared as an in-depth lecture note for advanced embedded systems coursework, with detailed code working explanations for each subsystem and task.*
