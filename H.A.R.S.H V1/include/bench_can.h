#pragma once

#include <Arduino.h>
#include "driver/twai.h"

constexpr uint32_t OBD_RESPONSE_ID = 0x7E8;
constexpr uint8_t OBD_CURRENT_DATA_RESPONSE = 0x41;

// ISO-TP single-frame length counts the mode, PID, and PID data, without padding.
constexpr uint8_t obdResponseLength(uint8_t pid) {
  return (pid == 0x0C || pid == 0x42) ? 4 : 3;
}

struct ObdResponse {
  uint8_t pid;
  uint8_t a;
  uint8_t b;
};

inline bool readObdResponse(const twai_message_t &message, ObdResponse &response) {
  if (message.identifier != OBD_RESPONSE_ID || message.extd || message.rtr ||
      message.data_length_code < 4 || message.data_length_code > sizeof(message.data) ||
      message.data[1] != OBD_CURRENT_DATA_RESPONSE) {
    return false;
  }

  const uint8_t pid = message.data[2];
  const uint8_t expectedLength = obdResponseLength(pid);
  const uint8_t length = message.data[0];
  if (length < expectedLength || length > 4 || message.data_length_code < length + 1) {
    return false;
  }

  // Older dummy firmware included one zero padding byte in the declared length.
  if (length != expectedLength && message.data[4] != 0) {
    return false;
  }

  response.pid = pid;
  response.a = message.data[3];
  response.b = expectedLength == 4 ? message.data[4] : 0;
  return true;
}

inline bool startBenchCan(uint32_t rxQueueLength) {
  // Normal mode lets the dashboard acknowledge the dummy ECU's frames.
  twai_general_config_t config = TWAI_GENERAL_CONFIG_DEFAULT(GPIO_NUM_5, GPIO_NUM_4, TWAI_MODE_NORMAL);
  config.rx_queue_len = rxQueueLength;
  config.tx_queue_len = 0;
  config.alerts_enabled = TWAI_ALERT_BUS_OFF | TWAI_ALERT_BUS_RECOVERED;
  const twai_timing_config_t timing = TWAI_TIMING_CONFIG_500KBITS();
  const twai_filter_config_t filter = TWAI_FILTER_CONFIG_ACCEPT_ALL();

  esp_err_t result = twai_driver_install(&config, &timing, &filter);
  if (result != ESP_OK) {
    Serial.printf("CAN install failed: %s\n", esp_err_to_name(result));
    return false;
  }

  result = twai_start();
  if (result != ESP_OK) {
    Serial.printf("CAN start failed: %s\n", esp_err_to_name(result));
    twai_driver_uninstall();
    return false;
  }

  Serial.println("CAN ready at 500 kbps");
  return true;
}

inline void serviceCanAlerts() {
  uint32_t alerts = 0;
  if (twai_read_alerts(&alerts, 0) != ESP_OK) {
    return;
  }

  if (alerts & TWAI_ALERT_BUS_OFF) {
    const esp_err_t result = twai_initiate_recovery();
    Serial.printf("CAN bus-off, recovery request: %s\n", esp_err_to_name(result));
  }

  if (alerts & TWAI_ALERT_BUS_RECOVERED) {
    const esp_err_t result = twai_start();
    Serial.printf("CAN restart after recovery: %s\n", esp_err_to_name(result));
  }
}
