#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <cstring>
#include "bench_can.h"

// --- OLED & MULTIPLEXER CONFIG ---
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
#define TCAADDR 0x70 

constexpr uint32_t TELEMETRY_TIMEOUT_MS = 1000;

struct TelemetryReading {
  float value = 0;
  uint32_t lastUpdate = 0;
  bool available = false;

  void update(float newValue, uint32_t now) {
    value = newValue;
    lastUpdate = now;
    available = true;
  }

  void expire(uint32_t now) {
    available = isFresh(now);
  }

  bool isFresh(uint32_t now) const {
    return available && now - lastUpdate < TELEMETRY_TIMEOUT_MS;
  }
};

TelemetryReading valRPM, valSpeed, valMap;
TelemetryReading valLoad, valFuel, valVolt;
TelemetryReading *const displayedReadings[] = {&valSpeed, &valRPM, &valMap, &valLoad, &valFuel, &valVolt};
constexpr uint8_t DISPLAYED_READING_COUNT = sizeof(displayedReadings) / sizeof(displayedReadings[0]);
float valThrottle = 0, valCoolant = 0, valIAT = 0, valOil = 0; // Parsed but hidden for now

bool canReady = false;
bool receivedCanFrames = false;
bool receivedObdData = false;
uint32_t lastCanFrame = 0;
unsigned long lastObdFrame = 0;
const char *lastScreenStatus = nullptr;
bool recentRxLoss = false;
uint32_t lastRxLoss = 0;
uint32_t lastRxMissed = 0;
uint32_t lastRxOverrun = 0;
unsigned long lastDisplayUpdate = 0;
unsigned long lastCanReport = 0;
unsigned long framesSinceReport = 0;
unsigned long telemetrySinceReport = 0;

// Hardware I2C routing function
void tcaselect(uint8_t i) {
  if (i > 7) return;
  Wire.beginTransmission(TCAADDR);
  Wire.write(1 << i);
  Wire.endTransmission();
}

void showScreenStatus(const char *status) {
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(1);
  display.setCursor(10, 28);
  display.print(status);
  display.display();
}

void showCanStatusOnAllScreens(const char *status) {
  if (lastScreenStatus && std::strcmp(lastScreenStatus, status) == 0) return;

  for (uint8_t channel = 0; channel < 3; ++channel) {
    tcaselect(channel);
    showScreenStatus(status);
  }
  lastScreenStatus = status;
}

void setup() {
  Serial.begin(115200);
  Serial.println("Starting dashboard bench receiver");
  Serial.println("Send ? for a telemetry snapshot");
  // One three-screen refresh can outlast the default five-frame RX queue.
  canReady = startBenchCan(32);

  Wire.begin();
  Wire.setClock(400000); 
  
  for (uint8_t i = 0; i < 3; ++i) {
    tcaselect(i);
    if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
      Serial.print("OLED init failed on channel "); Serial.println(i);
    }
  }
  showCanStatusOnAllScreens(canReady ? "WAITING FOR CAN" : "CAN START FAILED");
}

void printWholeReading(const TelemetryReading &reading) {
  if (reading.available) {
    display.print(static_cast<uint32_t>(reading.value));
  } else {
    display.print("--");
  }
}

float boostPressurePsi(float mapKpa) {
  return (mapKpa - 101.325) * 0.145038;
}

void drawCanStatusLine(uint8_t freshReadings, bool rxLoss) {
  display.setCursor(0, 56);
  display.setTextSize(1);
  if (freshReadings == DISPLAYED_READING_COUNT && !rxLoss) {
    display.print("CAN OK");
    return;
  }

  display.print(rxLoss ? "CAN " : "CAN PARTIAL ");
  display.print(freshReadings);
  display.print('/');
  display.print(DISPLAYED_READING_COUNT);
  if (rxLoss) display.print(" RX DROPS");
}

void updateScreens(uint8_t freshReadings, bool rxLoss) {
  // --- SCREEN 1 (Channel 0): Main Dash ---
  tcaselect(0);
  display.clearDisplay();
  
  display.setCursor(0, 5);
  display.setTextSize(3);
  printWholeReading(valSpeed);
  display.setTextSize(1);
  display.println(" MPH");
  
  display.setCursor(0, 40);
  display.setTextSize(2);
  printWholeReading(valRPM);
  display.println(" RPM");
  drawCanStatusLine(freshReadings, rxLoss);
  display.display();

  // --- SCREEN 2 (Channel 1): The Segmented Boost Gauge ---
  tcaselect(1);
  display.clearDisplay();
  
  const float boostPSI = boostPressurePsi(valMap.value);

  // 1. Draw the segmented radial arc (-10 to 20 PSI)
  int num_segments = 20; 
  int active_segments = valMap.available ? map(boostPSI, -10, 20, 0, num_segments) : 0;
  active_segments = constrain(active_segments, 0, num_segments);

  for (int i = 0; i < num_segments; i++) {
    float angle = 3.14159 - (i * (3.14159 / (num_segments - 1)));
    
    int x_in = 64 + 42 * cos(angle);
    int y_in = 58 - 42 * sin(angle);
    int x_out = 64 + 56 * cos(angle);
    int y_out = 58 - 56 * sin(angle);

    if (i < active_segments) {
      for(int w = -1; w <= 1; w++) {
        display.drawLine(x_in + w, y_in, x_out + w, y_out, WHITE);
        display.drawLine(x_in, y_in + w, x_out, y_out + w, WHITE);
      }
    } else {
      display.drawLine(x_in, y_in, x_out, y_out, WHITE);
    }
  }

  // 2. Draw the large centered digital readout
  display.setTextSize(3);
  if (valMap.available) {
    if (boostPSI <= -10 || boostPSI >= 10) { display.setCursor(16, 20); }
    else if (boostPSI < 0) { display.setCursor(25, 20); }
    else { display.setCursor(34, 20); }
    display.print(boostPSI, 1);
  } else {
    display.setCursor(46, 20);
    display.print("--");
  }
  
  // 3. Draw the PSI label
  display.setTextSize(1);
  display.setCursor(55, 48);
  display.print("PSI");
  
  display.display();

  // --- SCREEN 3 (Channel 2): Refined Telemetry ---
  tcaselect(2);
  display.clearDisplay();
  display.setTextSize(2);
  
  display.setCursor(0, 0);
  display.print("LOD:");
  printWholeReading(valLoad);
  display.println("%");

  display.setCursor(0, 22);
  display.print("FUL:");
  printWholeReading(valFuel);
  display.println("%");

  display.setCursor(0, 44);
  display.print("BAT:");
  if (valVolt.available) {
    display.print(valVolt.value, 1);
  } else {
    display.print("--");
  }
  display.println("V");
  display.display();
}

const char *canScreenMessage(twai_state_t state, bool hasFrames, bool hasObdData) {
  switch (state) {
    case TWAI_STATE_BUS_OFF: return "CAN BUS OFF";
    case TWAI_STATE_RECOVERING: return "CAN RECOVERING";
    case TWAI_STATE_STOPPED: return "CAN STOPPED";
    case TWAI_STATE_RUNNING:
      if (hasObdData) return nullptr;
      return hasFrames ? "CAN RX NO OBD DATA" : "WAITING FOR CAN";
  }
  return "CAN STATUS UNKNOWN";
}

void refreshDashboard(uint32_t now) {
  receivedCanFrames = receivedCanFrames && now - lastCanFrame < TELEMETRY_TIMEOUT_MS;
  receivedObdData = receivedObdData && now - lastObdFrame < TELEMETRY_TIMEOUT_MS;

  uint8_t freshReadings = 0;
  for (auto *reading : displayedReadings) {
    reading->expire(now);
    if (reading->available) ++freshReadings;
  }

  twai_status_info_t status;
  if (twai_get_status_info(&status) != ESP_OK) {
    showCanStatusOnAllScreens("CAN STATUS UNKNOWN");
    return;
  }

  if (status.rx_missed_count != lastRxMissed || status.rx_overrun_count != lastRxOverrun) {
    lastRxMissed = status.rx_missed_count;
    lastRxOverrun = status.rx_overrun_count;
    lastRxLoss = now;
    recentRxLoss = true;
  }
  recentRxLoss = recentRxLoss && now - lastRxLoss < TELEMETRY_TIMEOUT_MS;

  const char *message = canScreenMessage(status.state, receivedCanFrames, receivedObdData);
  if (message) {
    showCanStatusOnAllScreens(message);
  } else {
    lastScreenStatus = nullptr;
    updateScreens(freshReadings, recentRxLoss);
  }
}

bool updateTelemetry(const twai_message_t &message, uint32_t now) {
  ObdResponse response;
  if (!readObdResponse(message, response)) return false;

  const uint8_t a = response.a;
  const uint8_t b = response.b;
  switch (response.pid) {
    case 0x0C: valRPM.update(((a * 256.0) + b) / 4.0, now); break;
    case 0x0D: valSpeed.update(a * 0.621371, now); break; // km/h to MPH
    case 0x0B: valMap.update(a, now); break;
    case 0x04: valLoad.update((a * 100.0) / 255.0, now); break;
    case 0x2F: valFuel.update((a * 100.0) / 255.0, now); break;
    case 0x42: valVolt.update(((a * 256.0) + b) / 1000.0, now); break;
    case 0x11: valThrottle = (a * 100.0) / 255.0; break;
    case 0x05: valCoolant = a - 40; break;
    case 0x0F: valIAT = a - 40; break;
    case 0x5C: valOil = a - 40; break;
    default: return false;
  }
  return true;
}

void printSnapshotReading(const char *label, const TelemetryReading &reading, float value, uint32_t now) {
  if (reading.isFresh(now)) {
    Serial.printf("%s %.1f (%lu ms old)\n", label, value, static_cast<unsigned long>(now - reading.lastUpdate));
  } else {
    Serial.printf("%s --\n", label);
  }
}

void serviceDashboardSerial() {
  bool snapshotRequested = false;
  for (uint8_t i = 0; i < 16 && Serial.available() > 0; ++i) {
    if (Serial.read() == '?') snapshotRequested = true;
  }
  if (!snapshotRequested) return;

  const uint32_t now = millis();
  Serial.println("Dashboard telemetry");
  printSnapshotReading("Speed (MPH)", valSpeed, valSpeed.value, now);
  printSnapshotReading("RPM", valRPM, valRPM.value, now);
  printSnapshotReading("Boost (PSI)", valMap, boostPressurePsi(valMap.value), now);
  printSnapshotReading("Load (%)", valLoad, valLoad.value, now);
  printSnapshotReading("Fuel (%)", valFuel, valFuel.value, now);
  printSnapshotReading("Voltage (V)", valVolt, valVolt.value, now);
}

void loop() {
  if (!canReady) return;
  serviceCanAlerts();

  twai_message_t message;
  while (twai_receive(&message, 0) == ESP_OK) {
    const uint32_t receivedAt = millis();
    ++framesSinceReport;
    receivedCanFrames = true;
    lastCanFrame = receivedAt;
    if (updateTelemetry(message, receivedAt)) {
      ++telemetrySinceReport;
      receivedObdData = true;
      lastObdFrame = receivedAt;
    }
  }

  const unsigned long now = millis();
  if (now - lastDisplayUpdate >= 200) {
    lastDisplayUpdate = now;
    refreshDashboard(now);
    serviceDashboardSerial();
  }

  if (now - lastCanReport >= 1000) {
    lastCanReport = now;
    twai_status_info_t status;
    if (twai_get_status_info(&status) == ESP_OK) {
      Serial.printf("CAN RX frames/s=%lu, decoded/s=%lu, missed total=%lu, overrun total=%lu, bus errors total=%lu\n",
                    framesSinceReport, telemetrySinceReport,
                    static_cast<unsigned long>(status.rx_missed_count),
                    static_cast<unsigned long>(status.rx_overrun_count),
                    static_cast<unsigned long>(status.bus_error_count));
    }
    framesSinceReport = 0;
    telemetrySinceReport = 0;
  }
}
