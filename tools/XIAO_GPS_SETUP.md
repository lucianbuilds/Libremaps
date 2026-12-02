# XIAO GPS + Meshtastic link — software prepared, hardware test pending

The projects stay separate:

- Touchscreen: `arduino/OfflineMapNavigator/OfflineMapNavigator.ino`, uploaded
  through Arduino IDE with the existing ES3C35P settings/libraries.
- Radio/GPS node: `xiao_gateway`, the separately built custom Meshtastic firmware
  **2.7.26.54e0d8d-g1** for XIAO ESP32S3 + Wio-SX1262. Never upload its image to
  the touchscreen or copy its sources into the Arduino sketch.

The touchscreen now has an optional **XIAO gateway GPS** source. Direct GPS stays
the default (`CONFIG_GPS_SOURCE_GATEWAY=0`); existing direct-GPS preferences and
wiring still work. Nothing has been flashed or physically reconnected here.
Confirm the received kit/revision and power/pad access before migrating.

## Configuration and migration order

1. Keep current wiring while preparing the two firmware projects. Verify both
   images/board selections; preserve any factory/current firmware you need.
2. With the inter-board UART wires disconnected, configure the XIAO using the
   Meshtastic app/web client. It needs the **custom g1 firmware**, not just stock
   firmware: stock position reports are not accepted as live GPS.
3. Read back these node settings: Serial enabled, **PROTO**, RX GPIO2 / D1,
   TX GPIO4 / D3, explicit 115200 baud, echo off, console override off. Configure
   GPS Enabled, RX GPIO44 / D7, TX GPIO43 / D6, enable/power GPIO unassigned,
   fixed position off and a 1-second local GPS update interval for testing.
   Initially disable node power saving/GPS sleep. GPS baud and the inter-board
   Serial baud are independent; the node's GPS driver probes the receiver.
4. Set the intended region/channels in Meshtastic and attach the proper antenna
   before transmitting. Do **not** set LoRa position broadcasts to one second;
   the local feed does not need frequent radio broadcasts.
5. Power both MCUs off before changing wires. Remove the BN-220's old RX/TX
   connections to touchscreen GPIO45/46 before attaching it to the XIAO. Use the
   MCU board's actual pads, not similarly positioned pads on the Wio board.

| Source | Destination |
| --- | --- |
| BN-220 TX | XIAO D7 / GPIO44 RX |
| XIAO D6 / GPIO43 TX | BN-220 RX |
| XIAO D3 / GPIO4 TX | Touchscreen GPIO44 RX |
| Touchscreen GPIO43 TX | XIAO D1 / GPIO2 RX |
| GPS GND + XIAO GND | Touchscreen GND |

Use only 3.3V UART signaling. GPS VCC must follow the actual module's supply
specification; 5V supply compatibility does not establish 5V UART compatibility.
Never connect two TX outputs together. For the first bench test, use separate
USB power for the MCUs, join GND, and **do not join 3V3/5V rails or a battery**
until the combined power design is checked.

Touchscreen GPIO43 emits ROM boot bytes. PROTO must be configured **before**
wiring; SIMPLE/TEXTMSG can broadcast incoming bytes. See the source references
and additional precautions in [the XIAO guide](../xiao_gateway/README.md).

## Select the input on the touchscreen

Under **GPS / battery → GPS settings → GPS source**, choose **XIAO gateway GPS**.
Then choose **Connect gateway UART**, or Connect in the Meshtastic app, and
confirm the PROTO setup. The UART remains off at every boot until Connect,
even when this GPS source is saved. Selecting the source alone does not open a
UART or send a radio message. If already connected, it reuses that same UART.

The gateway settings view shows link/GPS state and OMG1 report/rejection counts.
Configure BN-220 baud/rate/constellations/power on the **node**; the touchscreen's
direct-GPS controls are hidden in gateway mode and cannot send UBX commands to
it. Switch back to Direct GPS UART to use those controls with direct wiring.
Pin conflicts block opening both links on the same GPIOs.

Changing sources clears the position filter and ends active navigation, so it
does not join tracks or continue spoken guidance across an input change. Lost
GPS/link pauses location-dependent guidance; it does not start another source
automatically. No automatic mesh message or position-share draft is sent.

## Freshness and validation

The custom node emits an OMG1 snapshot over its existing PROTO UART, not raw
NMEA and not the LoRa transmit queue. The touchscreen accepts it only after a
fresh local identity/configuration synchronization, with own-to-own addressing,
PRIVATE_APP, zero RF metadata/packet ID, exact v1 layout, reserved zeros, CRC
and bounded fields. Ordinary mesh-node/stock-position reports remain reports;
they never become this device's GPS.

Two advancing GPS epochs at a plausible UART/node cadence establish the feed.
Duplicate epochs/sequences cannot refresh a fix; old queued data, buffered bursts,
recently retired boots and backwards capture time are rejected or reacquired.
Fix age includes the sender's reported sample age and elapsed local time, not
the time the UI happened to read it. Missing/no-fix data invalidates the live fix;
accepted samples expire after 2.5 seconds without a fresh solution. Restarts and
outages mark track gaps. Existing drift and position-jump filtering still runs.

UTC, sub-km/h speed, course, MSL altitude, satellites and dilution values feed
the same navigation/coordinate/daylight interfaces as direct GPS. Chat/snapshot
timestamps now use real UTC epoch seconds, not the HHMMSS value used in track
files. The feed is not authentication: it trusts the physically connected node
and its reported timing/GPS, not a cryptographically proven location or latency.

## Verification and remaining bench checks

The touchscreen's current Arduino build passes (708,055 program bytes, 108,348 static
RAM bytes), along with 219 gateway integration checks, 1,586 Meshtastic checks,
376 UI checks, 49 direct-GPS and 158 UBX navigation checks. The integration
test uses the **actual separate node encoder** as test input, then the real
touchscreen framing/client/GPS decoder/navigation code. It checks bounds/CRC,
source identity, RF/report exclusion, epochs/age, queue delays, bursts/restarts,
uptime/sequence wrap, drift/jumps, direct fallback and UTC conversion. This is
not physical UART or RF interoperability.

When the hardware arrives, verify the kit and wiring first, then check:

- Outdoor live fix, coherent coordinates/UTC and low-speed drift behavior.
- Lost GPS power/fix, unplugged UART, node reboot and reconnect: no stale live
  dot, track joins or spoken turns from old coordinates.
- GPS during dense map/search/audio/SD work and regular API refreshes.
- Bidirectional messages with a second known node, including delivery labels.
- The 1Hz local feed is not creating 1Hz LoRa broadcasts; check node policy.
- Real regulator/battery draw and memory; host/build results cannot prove them.

Keep this as a bench-test build until those checks pass; it is not an emergency
communications or navigation-safety guarantee.
