#pragma once
#include <stdint.h>
#define ESP_OK 0
#define ESP_MAC_WIFI_STA 0
inline int esp_read_mac(uint8_t* mac, int) {
  const uint8_t m[6] = {0x40, 0x4c, 0xca, 0x12, 0x34, 0x56};
  for (int i = 0; i < 6; ++i) mac[i] = m[i];
  return ESP_OK;
}
