#pragma once
// One-wire half-duplex UART to the Meshtastic radio: TX and RX share a single pad.
// Both ends drive it open-drain with a pull-up, so they can never fight electrically.
// Each end mutes its own receiver while sending (it would otherwise hear itself) and
// waits for a quiet line before talking. The XIAO gateway firmware does the same on D3.
#include <Arduino.h>
#include "driver/gpio.h"
#include "esp_rom_gpio.h"
#include "soc/gpio_pins.h"
#include "soc/uart_periph.h"

class MeshOneWire : public Stream {
 public:
  explicit MeshOneWire(HardwareSerial &port) : port_(port) {}  // port must be UART1
  void begin(int pin, uint32_t baud, size_t rxBuffer) {
    pin_ = pin;
    port_.setRxBufferSize(rxBuffer);
    port_.begin(baud, SERIAL_8N1, pin, -1);
    esp_rom_gpio_pad_select_gpio(pin);
    gpio_set_direction((gpio_num_t)pin, GPIO_MODE_INPUT_OUTPUT_OD);  // before connecting the UART signals
    gpio_pullup_en((gpio_num_t)pin);
    esp_rom_gpio_connect_out_signal(pin, UART_PERIPH_SIGNAL(1, SOC_UART_TX_PIN_IDX), false, false);
    esp_rom_gpio_connect_in_signal(pin, UART_PERIPH_SIGNAL(1, SOC_UART_RX_PIN_IDX), false);
  }
  void end() {
    if (pin_ < 0) return;
    port_.end();
    pinMode(pin_, INPUT);
    pin_ = -1;
  }
  int available() override { return port_.available(); }
  int read() override { return port_.read(); }
  int peek() override { return port_.peek(); }
  void flush() override {}  // write() already waits for the last bit
  size_t write(uint8_t b) override { return write(&b, 1); }
  size_t write(const uint8_t *data, size_t length) override {
    if (pin_ < 0) return 0;
    waitForQuiet();
    esp_rom_gpio_connect_in_signal(GPIO_MATRIX_CONST_ONE_INPUT, UART_PERIPH_SIGNAL(1, SOC_UART_RX_PIN_IDX), false);
    const size_t sent = port_.write(data, length);
    port_.flush();
    delayMicroseconds(20);
    esp_rom_gpio_connect_in_signal(pin_, UART_PERIPH_SIGNAL(1, SOC_UART_RX_PIN_IDX), false);
    return sent;
  }

 private:
  // The radio waits 0.5 ms of silence and we wait 2 ms, so the radio wins a tie.
  void waitForQuiet() {
    const uint32_t started = millis();
    uint32_t quietSince = micros();
    while (millis() - started < 300) {
      if (!gpio_get_level((gpio_num_t)pin_)) quietSince = micros();
      else if (micros() - quietSince >= 2000) return;
    }
  }
  HardwareSerial &port_;
  int pin_ = -1;
};
