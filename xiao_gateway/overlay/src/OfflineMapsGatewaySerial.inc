// Included only by the dedicated XIAO gateway's SerialModule.cpp.
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_rom_gpio.h"
#include "soc/gpio_pins.h"
#include "soc/gpio_sig_map.h"

// One-wire half-duplex link to the touchscreen on XIAO D3 (GPIO4). Both ends drive the pad
// open-drain with a pull-up, so they can never fight. Each end mutes its own receiver while it
// transmits (it would otherwise hear itself) and waits for a quiet line before talking.
namespace {
constexpr int kOfflineMapsWirePin = 4;
constexpr uint32_t kQuietMicros = 500;      // line must stay idle this long before we send
constexpr uint32_t kQuietTimeoutMs = 150;   // then send anyway rather than stall the node

class OfflineMapsOneWire : public Stream {
  public:
    bool ready = false;
    int available() override { return Serial2.available(); }
    int read() override { return Serial2.read(); }
    int peek() override { return Serial2.peek(); }
    void flush() override {}  // write() already waits for the last bit
    size_t write(uint8_t b) override { return write(&b, 1); }
    size_t write(const uint8_t *data, size_t length) override {
        if (!ready)
            return Serial2.write(data, length);
        waitForQuiet();
        esp_rom_gpio_connect_in_signal(GPIO_MATRIX_CONST_ONE_INPUT, U2RXD_IN_IDX, false);
        const size_t sent = Serial2.write(data, length);
        uart_wait_tx_done(UART_NUM_2, pdMS_TO_TICKS(500));
        delayMicroseconds(20);
        esp_rom_gpio_connect_in_signal(kOfflineMapsWirePin, U2RXD_IN_IDX, false);
        return sent;
    }

  private:
    void waitForQuiet() {
        const uint32_t started = millis();
        uint32_t quietSince = micros();
        while (millis() - started < kQuietTimeoutMs) {
            if (!gpio_get_level((gpio_num_t)kOfflineMapsWirePin))
                quietSince = micros();
            else if (micros() - quietSince >= kQuietMicros)
                return;
        }
    }
};
OfflineMapsOneWire offlineMapsOneWire;
}  // namespace

// Forces PROTO mode at 115200 on the one-wire pad, whatever the stored settings say.
static void offlineMapsPrepareSerial() {
    auto &s = moduleConfig.serial;
    s.enabled = true;
    s.echo = false;
    s.override_console_serial_port = false;
    s.mode = meshtastic_ModuleConfig_SerialConfig_Serial_Mode_PROTO;
    s.baud = meshtastic_ModuleConfig_SerialConfig_Serial_Baud_BAUD_115200;
    s.rxd = kOfflineMapsWirePin;
    s.txd = kOfflineMapsWirePin;
}

// Call after Serial2.begin(): turns the pad into a shared open-drain line for UART2.
static void offlineMapsOneWireSetup() {
    const gpio_num_t pin = (gpio_num_t)kOfflineMapsWirePin;
    esp_rom_gpio_pad_select_gpio(pin);
    gpio_set_direction(pin, GPIO_MODE_INPUT_OUTPUT_OD);  // before connecting the UART signals
    gpio_set_pull_mode(pin, GPIO_PULLUP_ONLY);
    esp_rom_gpio_connect_out_signal(pin, U2TXD_OUT_IDX, false, false);
    esp_rom_gpio_connect_in_signal(pin, U2RXD_IN_IDX, false);
    offlineMapsOneWire.ready = true;
    LOG_INFO("OfflineMaps UART: one-wire half-duplex on GPIO%d, open drain", kOfflineMapsWirePin);
}

void SerialModule::sendOfflineMapsGps(){
    const uint32_t now=millis();
    if(!isSendingPackets()||!checkIsConnected()){
        OfflineMapsGateway::disconnected();return;
    }
    if(!OfflineMapsGateway::due(now))return;
    // This writes ONLY this SerialModule's StreamAPI. It does not enqueue a
    // packet to the shared phone queue, Bluetooth, MQTT, router or LoRa radio.
    memset(&fromRadioScratch,0,sizeof(fromRadioScratch));
    fromRadioScratch.which_payload_variant=meshtastic_FromRadio_packet_tag;
    auto &packet=fromRadioScratch.packet;
    packet.from=packet.to=nodeDB->getNodeNum();
    packet.which_payload_variant=meshtastic_MeshPacket_decoded_tag;
    packet.decoded.portnum=meshtastic_PortNum_PRIVATE_APP;
    packet.decoded.payload.size=OfflineMapsGpsWire::Size;
    if(!OfflineMapsGateway::payload(packet.decoded.payload.bytes,sizeof(packet.decoded.payload.bytes),now))return;
    // rx_time/rx_rssi/rx_snr/via_mqtt are zero: this is not an RF reception.
    const size_t length=pb_encode_to_bytes(txBuf+4,MAX_TO_FROM_RADIO_SIZE,&meshtastic_FromRadio_msg,&fromRadioScratch);
    if(length){emitTxBuffer(length);OfflineMapsGateway::emitted(now);}
}
