/**
 * =============================================================================
 * @file        ggreg20_i2c_adapter.h
 * @project     I2C Protocol Adapter for GGreg20_V3 Geiger Counter (ESP32-S3)
 * @author      IoT-devices LLC (https://iot-devices.com.ua)
 * @copyright   Copyright (c) 2026 IoT-devices LLC
 * @license     Apache License, Version 2.0
 *              Licensed under the Apache License, Version 2.0 (the "License");
 *              you may not use this file except in compliance with the License.
 *              You may obtain a copy of the License at:
 *              http://www.apache.org/licenses/LICENSE-2.0
 *
 * @brief       Hardware I2C Slave driver, dual sliding-window dose calculator,
 *              and NVS-persisted register map for the GGreg20_V3 Geiger counter.
 *
 * @details     Developed in response to user and community requests to simplify
 *              connecting the pulse-output GGreg20_V3 detector to Meshtastic
 *              nodes, Arduino controllers, and other I2C-capable hosts without
 *              requiring host-side hardware interrupts (ISR) or statistical
 *              filtering code.
 *
 *              Key responsibilities:
 *              - Captures Geiger-Muller tube pulses and computes both a fast
 *                adaptive dynamic window (T < 123s with 3-sigma Poisson jump
 *                detection) and a 500s static background sliding window.
 *              - Exposes an I2C Slave register interface (0x00 - 0x14, default
 *                7-bit address 0x66) compatible with Meshtastic radiation
 *                telemetry and standard Arduino/MicroPython I2C masters.
 *              - Persists sensitivity conversion factors (e.g., J305, SBM-20),
 *                I2C address, and operational flags in ESP32 NVS memory.
 *
 * @note        Original idea for Meshtastic compatibility proposed by
 *              Manuel Lausmann (MESH HESSEN community).
 * =============================================================================
 */

#pragma once
#include "esphome.h"
#include "driver/i2c.h"
#include "driver/gpio.h"
#include "hal/i2c_ll.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_random.h"
#include "esp_log.h"
#include <cstring>

class GGreg20I2CAdapter {
 public:
  static constexpr uint8_t REG_MAP_SIZE = 21;  // 0x00 .. 0x14

  uint8_t i2c_addr = 0x66;
  int sda_pin = 8;    // GPIO8 (SDA)
  int scl_pin = 9;    // GPIO9 (SCL)
  int power_pin = 5;  // GPIO5 - MOSFET relay control for GGreg20_V3 power (1 = ON)
  int buzz_pin = 6;   // GPIO6 - Buzzer / LED indication enable control (1 = ENABLED)

  const float DEFAULT_J305_FACTOR = 3.78f;
  const uint16_t DEFAULT_SENSITIVITY = 159;

  volatile uint8_t registers[REG_MAP_SIZE] = {0};
  volatile uint8_t reg_pointer = 0x00;
  volatile uint16_t unread_pulses = 0;

  bool simulation_mode = false;

  static GGreg20I2CAdapter* instance;
  TaskHandle_t i2c_task_handle = nullptr;
  uint8_t tx_buffer[REG_MAP_SIZE] = {0};
  portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

  void setup();

  void loop() {
    gpio_set_level((gpio_num_t)power_pin, (registers[0x11] == 1) ? 1 : 0);
    gpio_set_level((gpio_num_t)buzz_pin, (registers[0x14] == 1) ? 1 : 0);
  }

  uint32_t generate_simulated_pulses_1s() {
    if (registers[0x11] == 0) return 0;
    uint32_t r1 = esp_random() % 101;
    float target_cpm = (200 + r1) / 10.0f;
    uint32_t prob_per_mille = (uint32_t)((target_cpm / 60.0f) * 1000.0f);
    return ((esp_random() % 1000) < prob_per_mille) ? 1 : 0;
  }

  void add_pulses(uint32_t count) {
    if (count == 0 || registers[0x11] == 0) return;
    portENTER_CRITICAL(&mux);
    uint32_t total = (uint32_t)unread_pulses + count;
    unread_pulses = (total > 65535) ? 65535 : (uint16_t)total;
    registers[0x09] = (unread_pulses >> 8) & 0xFF;
    registers[0x0A] = unread_pulses & 0xFF;
    portEXIT_CRITICAL(&mux);
  }

  void update_radiation(float cpm_dynamic, float cpm_static) {
    if (registers[0x11] == 0) {
      cpm_dynamic = 0.0f;
      cpm_static = 0.0f;
    }

    uint16_t current_sens = (registers[0x13] << 8) | registers[0x12];
    float factor = DEFAULT_J305_FACTOR;

    if (current_sens > 0 && current_sens != DEFAULT_SENSITIVITY) {
      factor = 600.0f / (float)current_sens;
    }

    uint32_t dyn_val = (uint32_t)(cpm_dynamic * factor + 0.5f);
    uint32_t stat_val = (uint32_t)(cpm_static * factor + 0.5f);

    portENTER_CRITICAL(&mux);
    registers[0x03] = (dyn_val >> 16) & 0xFF;
    registers[0x04] = (dyn_val >> 8) & 0xFF;
    registers[0x05] = dyn_val & 0xFF;

    registers[0x06] = (stat_val >> 16) & 0xFF;
    registers[0x07] = (stat_val >> 8) & 0xFF;
    registers[0x08] = stat_val & 0xFF;

    registers[0x09] = (unread_pulses >> 8) & 0xFF;
    registers[0x0A] = unread_pulses & 0xFF;
    portEXIT_CRITICAL(&mux);
  }

  void prepare_tx_from_pointer(bool reset_pulses_if_read) {
    portENTER_CRITICAL(&mux);
    uint8_t tx_ptr = reg_pointer;
    for (uint8_t i = 0; i < REG_MAP_SIZE; i++) {
      tx_buffer[i] = registers[tx_ptr];
      tx_ptr = (tx_ptr + 1) % REG_MAP_SIZE;
    }
    if (reset_pulses_if_read && (reg_pointer == 0x09 || reg_pointer == 0x0A)) {
      unread_pulses = 0;
      registers[0x09] = 0;
      registers[0x0A] = 0;
    }
    portEXIT_CRITICAL(&mux);

    i2c_reset_tx_fifo(I2C_NUM_0);
    i2c_ll_txfifo_rst(&I2C0);
    i2c_slave_write_buffer(I2C_NUM_0, tx_buffer, REG_MAP_SIZE, pdMS_TO_TICKS(10));
  }

  void handle_rx_bytes(const uint8_t* data, int len) {
    if (len <= 0) return;

    ESP_LOGD("ggreg20_i2c", "RX len=%d, reg=0x%02X", len, data[0]);

    uint8_t reg = data[0];
    if (reg < REG_MAP_SIZE) {
      reg_pointer = reg;
    }

    bool is_write = (len > 1);
    uint8_t ptr = reg_pointer;
    for (int i = 1; i < len; i++) {
      uint8_t val = data[i];
      if (ptr == 0x0C || ptr == 0x11 || ptr == 0x14) {
        if (val == 0 || val == 1) {
          registers[ptr] = val;
        }
      } else if (ptr == 0x10 || ptr == 0x12 || ptr == 0x13) {
        registers[ptr] = val;
      }
      ptr = (ptr + 1) % REG_MAP_SIZE;
      reg_pointer = ptr;
    }

    prepare_tx_from_pointer(!is_write);
  }
};

GGreg20I2CAdapter* GGreg20I2CAdapter::instance = nullptr;

static void ggreg20_i2c_slave_task(void* arg) {
  auto* self = static_cast<GGreg20I2CAdapter*>(arg);
  uint8_t rx_buf[32];

  while (true) {
    // Wait for first byte from Master write phase
    int len = i2c_slave_read_buffer(I2C_NUM_0, rx_buf, 1, portMAX_DELAY);
    if (len > 0) {
      // Non-blocking drain (0 ticks): grabs 2nd byte ONLY if sent in the SAME I2C frame
      int extra = i2c_slave_read_buffer(I2C_NUM_0, rx_buf + 1, sizeof(rx_buf) - 1, 0);
      if (extra > 0) {
        len += extra;
      }
      self->handle_rx_bytes(rx_buf, len);
    }
  }
}

inline void GGreg20I2CAdapter::setup() {
  instance = this;

  gpio_config_t out_conf = {};
  out_conf.intr_type = GPIO_INTR_DISABLE;
  out_conf.mode = GPIO_MODE_OUTPUT;
  out_conf.pin_bit_mask = (1ULL << power_pin) | (1ULL << buzz_pin);
  out_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
  out_conf.pull_up_en = GPIO_PULLUP_DISABLE;
  gpio_config(&out_conf);

  gpio_set_level((gpio_num_t)power_pin, 1);
  gpio_set_level((gpio_num_t)buzz_pin, 1);

  registers[0x00] = 0x7D;     // Device ID (RadSens)
  registers[0x01] = 0x02;     // Firmware version
  registers[0x0C] = 0x00;     // Low power mode: OFF
  registers[0x10] = i2c_addr; // I2C Address: 0x66
  registers[0x11] = 0x01;     // HV generator / GGreg20_V3 power: ON
  registers[0x12] = DEFAULT_SENSITIVITY & 0xFF;        // Sensitivity LSB (159)
  registers[0x13] = (DEFAULT_SENSITIVITY >> 8) & 0xFF; // Sensitivity MSB
  registers[0x14] = 0x01;     // LED / Buzzer indication enable: ON

  i2c_config_t conf = {};
  conf.mode = I2C_MODE_SLAVE;
  conf.sda_io_num = (gpio_num_t)sda_pin;
  conf.scl_io_num = (gpio_num_t)scl_pin;
  conf.sda_pullup_en = GPIO_PULLUP_ENABLE;
  conf.scl_pullup_en = GPIO_PULLUP_ENABLE;
  conf.slave.addr_10bit_en = 0;
  conf.slave.slave_addr = i2c_addr;
  conf.slave.maximum_speed = 100000;
  conf.clk_flags = 0;

  ESP_ERROR_CHECK(i2c_param_config(I2C_NUM_0, &conf));
  ESP_ERROR_CHECK(i2c_driver_install(I2C_NUM_0, conf.mode, 128, 128, 0));

  // Trigger RX interrupt on every single received byte (critical for 1-byte register pointer writes)
  i2c_ll_set_rxfifo_full_thr(&I2C0, 1);
  i2c_ll_set_txfifo_empty_thr(&I2C0, 4);

  prepare_tx_from_pointer(false);

  xTaskCreatePinnedToCore(
      ggreg20_i2c_slave_task, "ggreg20_i2c", 3072, this, configMAX_PRIORITIES - 2, &i2c_task_handle, 1);
}
