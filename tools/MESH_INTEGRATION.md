> **Superseded (2026-12-02):** the touchscreen client described here (`MeshtasticClient`, `MeshProto`, `MeshStore`) was removed. The Meshtastic app now lives in `arduino/OfflineMapNavigator/MeshLink.*` and `MeshApp.h`. The XIAO node wiring and PROTO settings below still apply.

# Radio integration status

## Selected architecture

Latest user approval, 2026-10-14: **a compact second MCU running Meshtastic,
connected to the touchscreen over UART**. This supersedes the earlier bare-radio,
full-node-port and leaf-library proposals. The touchscreen remains an Arduino
IDE sketch, with all of its firmware beside the `.ino` and no new libraries.

Proposed hardware: [Seeed XIAO ESP32S3 + Wio-SX1262 kit](https://www.amazon.com/dp/B0F8TSW1WZ).
The user has ordered the XIAO; arrival and physical verification are pending.
See [Seeed's kit documentation](https://wiki.seeedstudio.com/wio_sx1262_with_xiao_esp32s3_kit/)
for the board footprint, included radio and firmware setup.

`CONFIG_MESH_EXTERNAL_NODE_ENABLED=1` enables the client UI. The UART is still
**off at every boot**, until Connect and the on-screen PROTO-setup confirmation.
Maps, saved data and navigation remain independent. The current main sketch
still receives GPS directly. The approved next architecture moves the BN-220
to the XIAO and carries local GPS + messaging on the same UART. Its **separate**
custom Meshtastic source is in [xiao_gateway](../xiao_gateway/README.md); do not
copy it into the main Arduino sketch. Only that node project uses PlatformIO
internally, not the touchscreen. The main sketch now optionally consumes its
OMG1 GPS extension; Direct GPS stays default and no UART is auto-opened at boot.
See [paired setup and physical test gates](XIAO_GPS_SETUP.md) before moving wires.

## Configure the RADIO before connecting UART wires

Use the Meshtastic app or its web client with the new node. Keep the touchscreen
UART wires disconnected during initial setup. Set the node's region to the
appropriate US profile for Oakland and configure the intended channels. Attach
the correct antenna before enabling its radio. The touchscreen does not change
regions, channel keys, radio roles or transmit power.

On the **XIAO radio node**, configure the Serial module:

| Setting | Value |
| --- | --- |
| Enabled | On |
| Mode | PROTO |
| Receive GPIO (`serial.rxd`) | 2 (XIAO D1) |
| Transmit GPIO (`serial.txd`) | 4 (XIAO D3) |
| Baud | 115200, explicitly selected |
| Echo | Off |
| Override console serial port | Off |

Save, allow its requested restart, and read back the settings. The Serial
module's default baud is 38400, not this sketch's 115200. If these options or
PROTO are unavailable, stop and confirm the installed firmware version; do not
try a text-forwarding mode instead. See [Meshtastic Serial module configuration](https://meshtastic.org/docs/configuration/module/serial/).

GPIO2/GPIO4 are proposed node-side UART assignments, separate from the XIAO
variant's GPS defaults on 44/43 and radio control/SPI pins. For the planned
gateway, **enable** GPS on the XIAO, RX44/TX43, fixed position off, 1-second local
update interval for initial testing. This supersedes the earlier stock-node
recommendation to set GPS Not Present. Do not change the LoRa position broadcast
interval to one second. See the separate gateway guide before migrating wiring.
Confirm the kit revision and accessible pads before soldering. References:
[XIAO pin map](https://wiki.seeedstudio.com/xiao_esp32s3_getting_started/),
[Meshtastic XIAO-S3 variant](https://github.com/meshtastic/firmware/blob/develop/variants/esp32s3/seeed_xiao_s3/variant.h).

## Proposed wiring for the XIAO ESP32S3 kit

Power off both devices while making connections. Use the **XIAO MCU board's**
pads, not similarly positioned pads on the Wio radio board. Do not solder a
header straight through both boards without checking their distinct nets.

| Touchscreen ES3C35P | XIAO ESP32S3 node |
| --- | --- |
| GPIO44, ESP RX | GPIO4 / D3, configured node TX |
| GPIO43, ESP TX | GPIO2 / D1, configured node RX |
| GND | GND |

For the **current working main build**, leave the existing BN-220 on touchscreen
GPIO46 RX / GPIO45 TX. The future gateway uses BN-220 TX -> XIAO D7/GPIO44 RX
and XIAO D6/GPIO43 TX -> BN-220 RX, plus common ground, after the matching main
receiver update and kit checks. Never connect GPS TX to both MCUs. Do not reuse
LCD, SD, touch, audio or USB pins. Both UARTs use 3.3V signaling; never connect
5V UART outputs. GPIO43 on the touchscreen emits boot-console bytes, so a node
left in SIMPLE/TEXTMSG mode could transmit them. Configure PROTO before wiring.
Never attach another external TX driver to either RX line at the same time.
The [ES3C35P supplier table](https://www.lcdwiki.com/3.5inch_ESP32-S3_Display)
has confusing RX/TX labels; follow GPIO numbers and signal directions above.

For the first bench test, power each board through its own USB connection and
join GND. **Do not bridge their 3V3 or 5V rails** or attach a battery until a
common power design is checked. Do not assume the touchscreen's 3.3V expansion
rail has enough spare current for the second ESP32 and LoRa transmit peaks.

## Client behavior and limitations

Open Home page 2 -> Meshtastic -> Connect. Check the displayed pins/baud and
confirm that the node is configured for PROTO. It synchronizes identity,
channels and reported nodes before enabling Send; no reply is not a connection.
`MeshtasticClient` talks to an already running node's client API, not its LoRa
chip. The node's firmware owns relaying and radio configuration.

Its host tests cover framing, bounded inbox/node reports, explicit message review
and send, queue/receipt distinctions, stale reports and opt-in plaintext SD chat
history. Tests do not establish interoperability with a real radio. There is no
automatic outbox replay or distress transmission. The compose keyboard currently
allows 144 bytes, while received payloads are bounded at 233 bytes.

The inbox and reported-node cache hold at most 32 items each. Reported coordinates
are timestamped reports, not live friend tracking or verified identity. Previewing
them does not start navigation. GPS sharing creates a text draft for explicit
review/Send; there are no automatic position beacons from this client.

Submitted/queued/ACK-reported are distinct from verified recipient delivery.
Only a direct-message proof reported as verified by the local node gets the
verified label. Broadcast ACKs never mean everyone received a message. Delivery
timeouts remain unconfirmed; restarting does not resend old messages.

Chat logging is opt-in and plaintext under `/mesh/messages.bin`. Keys are not
included in this journal. Only a bounded tail of 128 complete records is read
when history is opened; damaged tails are preserved and further appends stop.
Switching logging off does not erase existing logs. Preserve card data.

## Required physical checks (still pending)

Verify the actual kit/version, pin access and power arrangement. Test config
synchronization and two-way messages with another known node, no-radio timeout,
disconnect/reconnect, unread/read state, SD logging and failure behavior, reported
position previews, GPS reception during dense map/search use, and explicit
GPS-draft sharing. Compiling and mock protocol tests do not prove any of these
physical behaviors. This is not a distress transmitter or a safety guarantee.
