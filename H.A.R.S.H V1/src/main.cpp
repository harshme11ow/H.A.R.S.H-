#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "bench_can.h"

// --- OLED & MULTIPLEXER CONFIG ---
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
#define TCAADDR 0x70 

// Global data storage (Continuously updated by the CAN bus)
float valRPM = 0, valSpeed = 0, valMap = 0;
float valLoad = 0, valFuel = 0, valVolt = 0;
float valThrottle = 0, valCoolant = 0, valIAT = 0, valOil = 0; // Parsed but hidden for now

bool canReady = false;
bool receivedObdData = false;
unsigned long lastObdFrame = 0;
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

void setup() {
  Serial.begin(115200);
  Serial.println("Starting dashboard bench receiver");
  // One three-screen refresh can outlast the default five-frame RX queue.
  canReady = startBenchCan(32);

  Wire.begin();
  Wire.setClock(400000); 
  
  for (uint8_t i = 0; i < 3; ++i) {
    tcaselect(i);
    if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
      Serial.print("OLED init failed on channel "); Serial.println(i);
    }
    showScreenStatus(canReady ? "WAITING FOR CAN" : "CAN START FAILED");
  }
}

void updateScreens() {
  // --- SCREEN 1 (Channel 0): Main Dash ---
  tcaselect(0);
  display.clearDisplay();
  
  display.setCursor(0, 5);
  display.setTextSize(3); 
  display.print((uint32_t)valSpeed); 
  display.setTextSize(1);
  display.println(" MPH");
  
  display.setCursor(0, 40);
  display.setTextSize(2);
  display.print((uint32_t)valRPM); 
  display.println(" RPM");
  display.display();

  // --- SCREEN 2 (Channel 1): The Segmented Boost Gauge ---
  tcaselect(1);
  display.clearDisplay();
  
  float boostPSI = (valMap - 101.325) * 0.145038;

  // 1. Draw the segmented radial arc (-10 to 20 PSI)
  int num_segments = 20; 
  int active_segments = map(boostPSI, -10, 20, 0, num_segments);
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
  if (boostPSI <= -10 || boostPSI >= 10) { display.setCursor(16, 20); } 
  else if (boostPSI < 0) { display.setCursor(25, 20); }
  else { display.setCursor(34, 20); }
  display.print(boostPSI, 1);
  
  // 3. Draw the PSI label
  display.setTextSize(1);
  display.setCursor(55, 48);
  display.print("PSI");
  
  display.display();

  // --- SCREEN 3 (Channel 2): Refined Telemetry ---
  tcaselect(2);
  display.clearDisplay();
  display.setTextSize(2);
  
  display.setCursor(0, 0);  display.print("LOD:"); display.print((int)valLoad); display.println("%");
  display.setCursor(0, 22); display.print("FUL:"); display.print((int)valFuel); display.println("%");
  display.setCursor(0, 44); display.print("BAT:"); display.print(valVolt, 1); display.println("V");
  display.display();
}

bool updateTelemetry(const twai_message_t &message) {
  ObdResponse response;
  if (!readObdResponse(message, response)) return false;

  const uint8_t a = response.a;
  const uint8_t b = response.b;
  switch (response.pid) {
    case 0x0C: valRPM = ((a * 256.0) + b) / 4.0; break;
    case 0x0D: valSpeed = a * 0.621371; break; // km/h to MPH
    case 0x0B: valMap = a; break;
    case 0x04: valLoad = (a * 100.0) / 255.0; break;
    case 0x2F: valFuel = (a * 100.0) / 255.0; break;
    case 0x42: valVolt = ((a * 256.0) + b) / 1000.0; break;
    case 0x11: valThrottle = (a * 100.0) / 255.0; break;
    case 0x05: valCoolant = a - 40; break;
    case 0x0F: valIAT = a - 40; break;
    case 0x5C: valOil = a - 40; break;
    default: return false;
  }
  return true;
}

void loop() {
  if (!canReady) return;
  serviceCanAlerts();

  twai_message_t message;
  while (twai_receive(&message, 0) == ESP_OK) {
    ++framesSinceReport;
    if (updateTelemetry(message)) {
      ++telemetrySinceReport;
      receivedObdData = true;
      lastObdFrame = millis();
    }
  }

  const unsigned long now = millis();
  if (now - lastDisplayUpdate >= 200) {
    lastDisplayUpdate = now;
    if (receivedObdData && now - lastObdFrame >= 1000) {
      receivedObdData = false;
      for (uint8_t channel = 0; channel < 3; ++channel) {
        tcaselect(channel);
        showScreenStatus("WAITING FOR CAN");
      }
    } else if (receivedObdData) {
      updateScreens();
    }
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
