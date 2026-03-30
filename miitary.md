# XIAO ESP32-S3 HaLow Telemetry & Streaming System  
**Version:** 1.0  
**Development Platform:** PlatformIO  
**Architecture Type:** Embedded IoT + Long-Range Networking  

---

## 1. Objective

Design and implement a long-range, low-power monitoring and alert system using Wi-Fi HaLow technology. The system must:

- Create a private long-range local network using a HaLow module
- Stream video from an ESP32-CAM through this network
- Collect and transmit pulse oximeter data
- Provide a local user interface via OLED display
- Support SOS alert transmission using physical buttons

---

## 2. System Overview

The system consists of a central controller (XIAO ESP32-S3) that:

- Interfaces with sensors and user inputs
- Manages communication over the HaLow network
- Coordinates data transmission and alert handling

A remote ESP32-CAM node connects to the HaLow network and streams video.

---

## 3. Functional Requirements

### 3.1 Networking
- Establish a private LAN using Wi-Fi HaLow
- Support multiple nodes (sensor + camera)
- Enable reliable long-range communication

### 3.2 Video Streaming
- ESP32-CAM streams live video over the HaLow network
- Stream must be accessible via IP within the network
- Optimize for low bandwidth conditions

### 3.3 Sensor Integration
- Interface with pulse oximeter (SpO2 + heart rate)
- Continuously acquire and process data
- Transmit readings periodically over network

### 3.4 User Interface
- Display system status on 0.91" OLED
- Show:
  - Heart rate
  - SpO2 levels
  - Network status
  - Alert status

### 3.5 Button Controls
- Button 1:
  - Navigate between UI screens/options
- Button 2:
  - Trigger SOS alerts
  - Support multiple alert levels (short press / long press)

### 3.6 SOS Alert System
- Generate alert packets
- Broadcast alerts over network
- Include:
  - Alert level
  - Timestamp
  - Device ID

---

## 4. Hardware Architecture

### Core Controller
- XIAO ESP32-S3

### Communication
- Wi-Fi HaLow module (UART or SPI interface)

### Peripherals
- OLED display (I2C)
- Pulse oximeter sensor (I2C)
- Two push buttons (GPIO)

### Remote Node
- ESP32-CAM module

---

## 5. Software Architecture

### 5.1 Design Model
Adopt a modular, task-based architecture:

- UI Manager
- Sensor Manager
- Network Manager
- SOS Manager
- Stream Manager

### 5.2 Execution Model
- Use multitasking (RTOS-based scheduling)
- Separate critical functions into independent tasks:
  - Sensor acquisition
  - Network communication
  - UI rendering
  - Input handling

---

## 6. Network Design

### 6.1 Topology
- XIAO acts as central node
- HaLow module creates local network
- ESP32-CAM connects as client

### 6.2 Communication Protocol
- Use lightweight structured data format (e.g., JSON conceptually)
- Separate message types:
  - Telemetry data
  - SOS alerts
  - System status

### 6.3 Data Flow
- Sensor → XIAO → HaLow → Remote device
- Camera → HaLow → Client viewer
- Button → XIAO → Alert broadcast

---

## 7. Video Streaming Design

- ESP32-CAM acts as streaming server
- Stream accessed via network endpoint
- Optimize:
  - Resolution (low to medium)
  - Frame rate (moderate)
  - Compression for bandwidth efficiency

---

## 8. Sensor Data Processing

### Workflow
1. Acquire raw data from pulse oximeter
2. Filter noise and validate signal
3. Compute:
   - Heart rate (BPM)
   - Oxygen saturation (SpO2)
4. Package data for transmission
5. Send over HaLow network

---

## 9. User Interface Design

### Display Screens
- Home Screen:
  - Heart rate
  - SpO2
- Network Screen:
  - Connection status
  - Signal strength
- Alert Screen:
  - SOS state

### Navigation
- Button-driven menu system
- Cyclic screen switching

---

## 10. Button Interaction Logic

### Button 1
- Short press → Next screen
- Long press → Optional advanced menu

### Button 2
- Short press → Low-priority SOS
- Long press → High-priority SOS

### Debounce Strategy
- Implement timing-based filtering
- Avoid false triggers

---

## 11. SOS Alert Mechanism

### Workflow
1. Detect button trigger
2. Identify alert level
3. Create alert payload
4. Broadcast over network
5. Update UI status

### Alert Types
- Low priority
- High priority

---

## 12. PlatformIO Project Structure

Organize project into modular components:

- Core system logic
- Sensor handling
- Network communication
- UI management
- Alert system

Ensure separation of concerns for scalability and maintainability.

---

## 13. Power Management

- Use efficient power supply (battery + regulation)
- Minimize consumption by:
  - Reducing sensor polling rate
  - Optimizing display updates
  - Managing network activity

---

## 14. Testing Strategy

### Unit Testing
- Sensor readings
- Button response

### Integration Testing
- Network communication
- Data transmission

### Field Testing
- Range validation (HaLow)
- Stability under real conditions

---

## 15. Deployment Considerations

- Ensure stable power delivery
- Validate antenna performance for HaLow
- Protect hardware in enclosure
- Consider environmental factors

---

## 16. Future Enhancements

- Mobile or web dashboard
- Cloud integration (MQTT/HTTP bridge)
- Multi-node network expansion
- AI-based anomaly detection

---

## 17. Implementation Roadmap

1. Hardware bring-up (XIAO + OLED)
2. Sensor integration
3. HaLow communication setup
4. Basic data transmission
5. ESP32-CAM streaming integration
6. UI system development
7. SOS alert system
8. Optimization and testing

---

## 18. Summary

This system combines:
- Long-range communication (HaLow)
- Real-time health monitoring
- Video streaming
- Emergency alerting

The design emphasizes modularity, scalability, and efficient embedded implementation using PlatformIO.