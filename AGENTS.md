# AGENTS.md — Accord Multi-Screen CAN Telemetry Dashboard (H.A.R.S.H.)

This file provides architectural context, hardware specifications, coding conventions, and troubleshooting rules for AI coding agents working on this repository.

---

## 1. Project Overview
A dedicated, high-refresh, multi-screen automotive telemetry cluster built for a turbocharged **Honda Accord**. 

The project has evolved from a PC-based GUI and Bluetooth ELM327 prototype into a **direct CAN bus hardware cluster** using an ESP32, a TCA9548A I2C multiplexer, three SSD1306 OLED displays, and an SN65HVD230 CAN transceiver. A secondary ESP32 acts as a "Dummy ECU" broadcaster for desk bench testing.

---

## 2. Hardware & Pinout Reference

### Core Components
* **Main MCU:** ESP32 DOIT DevKit V1
* **Bench Test MCU:** Second ESP32 DOIT DevKit V1 (Dummy ECU Broadcaster)
* **Displays:** 3x 0.96" SSD1306 I2C OLEDs (`128x64`, monochrome, I2C address `0x3C`)
* **I2C Multiplexer:** TCA9548A (Default I2C address `0x70`)
* **CAN Transceivers:** 2x SN65HVD230 modules (**3.3V logic ONLY — never 5V**)

### Main Dashboard Wiring
| Component | Pin | ESP32 Pin / Rail | Notes |
| :--- | :--- | :--- | :--- |
| **TCA9548A** | `SDA` / `SCL` | `GPIO 21` / `GPIO 22` | 400 kHz I2C bus |
| **TCA9548A** | `VIN` / `GND` | `3V3` / `GND` | Tie `RST` to `3V3` if floating |
| **OLED 1 (Ch 0)** | `SD0` / `SC0` | TCA9548A Ch 0 | Main Dash (Speed & RPM) |
| **OLED 2 (Ch 1)** | `SD1` / `SC1` | TCA9548A Ch 1 | Segmented Radial Boost Gauge |
| **OLED 3 (Ch 2)** | `SD2` / `SC2` | TCA9548A Ch 2 | Secondary Telemetry |
| **SN65HVD230** | `CTX` (TX) | `GPIO 5` | **Straight-through (TX→TX)** |
| **SN65HVD230** | `CRX` (RX) | `GPIO 4` | **Straight-through (RX→RX)** |
| **SN65HVD230** | `3V3` / `GND` | `3V3` / `GND` | Tie `RS` pin to `GND` if stuck in standby |

### Bench Test CAN Bus Wiring
* **CAN-H** (Dummy) ↔ **CAN-H** (Main)
* **CAN-L** (Dummy) ↔ **CAN-L** (Main)
* **Common Ground:** A direct `GND` jumper between both ESP32s is **mandatory** when powered by separate USB ports.
* **Termination:** Bus resistance across CAN-H and CAN-L (unpowered) must measure **~60 Ω** (two 120 Ω resistors in parallel).

---

## 3. Software Stack & Build Commands

* **Framework:** Arduino on ESP32 via **PlatformIO**
* **Active Libraries:**
  * `Wire.h` (I2C @ 400 kHz)
  * `Adafruit_GFX` & `Adafruit_SSD1306`
  * `driver/twai.h` (Native ESP-IDF Two-Wire Automotive Interface CAN driver)
* **Deprecated / Do Not Reintroduce:** `ELMduino`, `BluetoothSerial` (replaced by direct TWAI CAN).

### Common PlatformIO CLI Commands
```bash
# Build firmware
pio run

# Build and flash to connected ESP32
pio run --target upload

# Open serial monitor (115200 baud)
pio device monitor -b 115200
```

---

## 4. Architecture & Implementation Rules

### CAN Bus Configuration (TWAI)
* **Bitrate:** `500 kbps` (`TWAI_TIMING_CONFIG_500KBITS()`), Standard 11-bit IDs.
* **Non-Blocking Loop:** The main dashboard `loop()` **must never use `delay()`**. It continuously drains the TWAI receive buffer via `while (twai_receive(&message, 0) == ESP_OK)` and updates the OLEDs on a non-blocking `millis()` timer (`200ms` / 5 FPS).
* **Current Packet Format (Bench Mode):**
  * Listens for Standard OBD-II ECU Response ID `0x7E8` with Mode `0x41` (`message.data[1] == 0x41`).
  * `pid = message.data[2]`, `A = message.data[3]`, `B = message.data[4]`.

### Supported PIDs & Formulas
| Metric | PID | Formula | Status |
| :--- | :--- | :--- | :--- |
| **RPM** | `0x0C` | `((A * 256.0) + B) / 4.0` | Displayed (Ch 0) |
| **Speed** | `0x0D` | `A * 0.621371` (km/h → MPH) | Displayed (Ch 0) |
| **MAP / Boost** | `0x0B` | `valMap = A` (kPa) → `PSI = (valMap - 101.325) * 0.145038` | Displayed (Ch 1) |
| **Engine Load** | `0x04` | `(A * 100.0) / 255.0` | Displayed (Ch 2) |
| **Fuel Level** | `0x2F` | `(A * 100.0) / 255.0` | Displayed (Ch 2) |
| **Voltage** | `0x42` | `((A * 256.0) + B) / 1000.0` | Displayed (Ch 2) |
| **Throttle** | `0x11` | `(A * 100.0) / 255.0` | Parsed, hidden |
| **Coolant Temp** | `0x05` | `A - 40` (°C) | Parsed, hidden |
| **Intake Air (IAT)** | `0x0F` | `A - 40` (°C) | Parsed, hidden |
| **Oil Temp** | `0x5C` | `A - 40` (°C) | Parsed, hidden |

### Display Layouts & Constraints
* **Monochrome Hardware:** The SSD1306 displays are strictly monochrome (`WHITE`/`BLACK`). Do not write dynamic color-changing logic (e.g., yellow for vacuum / blue for boost) unless hardware is upgraded to RGB TFT/OLEDs.
* **Channel Routing:** Always call `tcaselect(channel)` before drawing to a specific screen.
* **Screen 1 (Ch 0 — Main Dash):** Speed in `TextSize(3)` + `" MPH"` in `TextSize(1)`; RPM in `TextSize(2)`.
* **Screen 2 (Ch 1 — Boost Gauge):** 20-segment radial arc spanning `-10` to `20 PSI` (thick offset lines for active segments, thin line for inactive), large centered digital readout (`TextSize(3)`), `"PSI"` label (`TextSize(1)`).
* **Screen 3 (Ch 2 — Telemetry):** Evenly spaced `TextSize(2)` rows for `LOD:`, `FUL:`, and `BAT:`.

---

## 5. Known Hardware & Vehicle Quirks
1. **Honda Accord ECU Limitations:** Standard OBD-II Oil Temp (`0x5C`) is not broadcast by the Accord ECU. Coolant temp requests over OBD-II can experience interference from the transmission module. When transitioning to the live car, prefer **Intake Air Temp (`0x0F`)** over Oil Temp, or implement passive sniffing of proprietary Honda CAN IDs.
2. **Soldering Requirement:** High-speed I2C (400 kHz) and CAN (500 kbps) will fail silently on unsoldered header pins. Always assume loose/unsoldered headers if devices fail to init or ACK.
3. **CAN ACK / Bus-Off:** CAN requires an active receiver to ACK transmitted frames. If the Dummy ESP32 logs `TX Failed`, verify: (a) 60 Ω bus termination, (b) shared GND, (c) Main ESP32 TWAI driver started, and (d) transceiver `RS` pin is grounded.

---

## 6. Roadmap / Next Steps
* [ ] Verify live bench sweep between Dummy ESP32 and Main Dashboard ESP32.
* [ ] Transition from bench OBD-II `0x7E8` frames to live Honda Accord CAN bus (either active OBD-II `0x7DF` polling or passive proprietary CAN ID sniffing).
* [ ] Design a custom 3D-printable 3-screen dashboard pod enclosure in **OpenSCAD**.