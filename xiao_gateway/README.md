# Separate XIAO GPS / Meshtastic gateway

This folder targets **Seeed XIAO ESP32S3 + Wio-SX1262**, not the Hosyond
touchscreen. The user-confirmed 915 MHz kit has now been backed up, flashed and
booted; its USB API identifies the custom firmware correctly. GPS/UART wiring,
configuration and on-air messaging remain untested. See the first-install
section in [VERIFICATION.md](VERIFICATION.md) before proceeding.

Verified 2026-10-15: the separate ESP32-S3 firmware builds successfully, the
GPS wire/producer suite passes 10,058 checks, and source-patch, Windows path and
API-version regression checks pass. This is build/host verification only, not a
paired GPS/UART or on-air test. The later physical installation/USB identity
check is recorded separately in [VERIFICATION.md](VERIFICATION.md).

The working touchscreen Arduino sketch stays in `../arduino/OfflineMapNavigator`.
Do not copy any files from this folder into that sketch, select its board for
this project, or upload XIAO firmware to the touchscreen. The preparation/build
script does not upload, erase, reset, open a serial port or edit that sketch.

## What is implemented

- An isolated source patch on official Meshtastic **v2.7.26.54e0d8d**, pinned by
  full commit and source archive checksum in `upstream.lock.json`.
  The custom build identifies as `2.7.26.54e0d8d-g1`, which fits the API's
  17-character firmware-version field; preparation rejects longer version labels.
- Normal Meshtastic node firmware still owns the LoRa radio, relaying, channels,
  and mesh messaging. No replacement mesh protocol or leaf-only library.
- A local GPS snapshot emitted at most once per second over the Serial module's
  existing PROTO client connection. The same UART carries regular Meshtastic
  API traffic. No raw NMEA is mixed into it.
- Fix age, original GPS UTC, speed, course, altitude and quality indicators.
  Stale/invalid GPS loses its live-fix flag; periodic retransmission cannot make
  it fresh again. Startup without a fix sends a no-fix status.
- These extra packets go **only to this UART**. They are not queued to the radio,
  Bluetooth, MQTT or the shared phone queue. Ordinary Meshtastic position
  broadcasts remain governed by its separate radio configuration.
- The XIAO profile does not drive the stock L76K standby pin: the BN-220 wiring
  below has no standby/control pin.
- Unattached environmental/air-quality/power sensors, accelerometers/magnetometers, radio
  audio and Wi-Fi paxcounter are omitted from this GPS/radio-only build. Core
  relaying, messages, GPS, serial, admin, Bluetooth and networking remain. Spoken
  navigation stays on the touchscreen's existing speaker, not the XIAO.

The touchscreen now has a matching, host-tested OMG1 input under GPS settings
→ GPS source → XIAO gateway GPS. Direct GPS remains default; no source is
auto-selected or UART auto-opened. Both builds pass, but the actual paired
hardware is still untested. Follow [paired setup](../tools/XIAO_GPS_SETUP.md)
before moving BN-220 wires. Direct-GPS controls cannot configure the XIAO's
receiver through this bridge; configure it in Meshtastic on the node.

## Planned wiring — connect only after board/configuration checks

All directions below are from the named MCU. Use the XIAO **MCU board's** pads,
not similarly positioned pads on the Wio radio board. Do not solder headers
straight through both boards without checking their distinct nets.

| Source | Destination | Purpose |
| --- | --- | --- |
| BN-220 TX | XIAO D7 / GPIO44 RX | GPS data into node |
| XIAO D6 / GPIO43 TX | BN-220 RX | Node GPS commands |
| XIAO D3 / GPIO4 TX | Touchscreen GPIO44 RX | GPS + Meshtastic API |
| Touchscreen GPIO43 TX | XIAO D1 / GPIO2 RX | Meshtastic API commands |
| GPS GND + XIAO GND | Touchscreen GND | Common signal reference |

GPS VCC must match the actual module's supply specification. A module accepting
5V power does not establish that its UART is safe for 3.3V GPIO. Never feed 5V
UART into either MCU. Do not attach two TX drivers to the same RX line.

For the first bench test, power each MCU from its own USB cable, with common
GND. **Do not join their 3V3 or 5V rails**, assume spare regulator capacity, or
connect a battery before checking the combined power design. Attach a suitable
antenna for the radio's band before transmitting.

Touchscreen GPIO43 emits boot-console bytes. Configure the node's Serial module
as **PROTO before connecting these UART wires**. SIMPLE/TEXTMSG can send incoming
bytes over LoRa, including unwanted boot chatter.

Pin references: [XIAO pin map](https://wiki.seeedstudio.com/xiao_esp32s3_getting_started/),
[pinned Meshtastic variant](https://github.com/meshtastic/firmware/blob/54e0d8d0ab2ff56b3a9ce967e53f79e49af560fb/variants/esp32s3/seeed_xiao_s3/variant.h),
[Wio kit guide](https://wiki.seeedstudio.com/wio_sx1262_with_xiao_esp32s3_kit/),
[touchscreen board](https://www.lcdwiki.com/3.5inch_ESP32-S3_Display).

## Node configuration (before UART wiring)

Use the Meshtastic app/web client to configure and read back:

| Node setting | Value |
| --- | --- |
| Serial module enabled | On |
| Serial mode | PROTO |
| Serial RX / TX GPIO | 2 / 4 |
| Serial baud | 115200, explicit (not default) |
| Serial echo / override console | Off / Off |
| GPS mode | Enabled, **not** Not Present |
| GPS RX / TX GPIO | 44 / 43 |
| GPS enable GPIO | Unassigned / 0; no power-control wire |
| GPS update interval | 1 second for initial test |
| Fixed position | Off |
| Power saving / GPS sleep | Off for initial test |

The Serial baud is independent of the BN-220 baud. The pinned Meshtastic GPS
driver probes its receiver; a configured 1-second interval does not guarantee a
fix, change a receiver's actual measurement rate, or bypass stale-data checks.
Do not set the **LoRa position broadcast interval** to one second. Choose region,
channels and ordinary broadcast policy in Meshtastic, independently of the local
GPS feed. The custom patch does not force these preferences or channel keys.
See [Serial module documentation](https://meshtastic.org/docs/configuration/module/serial/)
and [Position configuration](https://meshtastic.org/docs/configuration/radio/position/).

## Build and tests

PowerShell, from the repository root:

```powershell
.\xiao_gateway\run_tests.ps1
.\xiao_gateway\prepare.ps1
.\xiao_gateway\tests\check_patch.ps1
py -3.10 .\xiao_gateway\tests\version_host.py
.\xiao_gateway\prepare.ps1 -Build
```

`run_tests.ps1` uses installed Visual Studio C++ build tools. `prepare.ps1`
downloads the pinned official source ZIP, checks SHA-256, applies the small
patch and copies the overlay into ignored `xiao_gateway/.build/source`. It
requires local Git for patch application, not a network-capable Git installation.
An existing source ZIP can be supplied with `-ArchivePath` on the first run.
Rerunning recognizes the already-applied patch and preserves unexpected changes.
The host suite checks wire fields/units, CRC/bounds, original fix age, invalid
and fixed-position status, scheduling/wrap and concurrent snapshots. The patch
check starts with pristine files from the checksummed archive, applies all five
source changes and verifies reversal. `tests/build_paths_host.py` additionally
checks the Windows SCons expression and independent cloned include paths when
run with the isolated build's SCons package on `PYTHONPATH`.
The version regression tests ensure the custom label leaves room for the API
string terminator and future overlong labels fail before producing firmware.

Only this separate Meshtastic build uses PlatformIO internally; the touchscreen
remains an Arduino IDE project with its current libraries. A stable Python 3.10
is selected via the Windows `py` launcher by default; `-Python` can select a
different compatible Python executable. The script creates its own virtual
environment with pinned PlatformIO/protobuf build helpers, rather than updating
the user's ordinary PlatformIO environment. Build tools, libraries and output use a short, isolated
`%TEMP%\omx-pio-<project-id>` directory to avoid Windows path-length failures.
The script prints this directory. Output is under `b/offlinemaps-xiao-gateway`;
do not confuse its application image with a full-device image or use arbitrary
flash offsets. No upload instructions are automated before hardware inspection.
On Windows, a build-only hook uses existing short include-directory names to
keep the old compiler driver's command below its process-length limit. It does
not rename/move SDK files or change application behavior. Short-name support
must be available on the build volume; no registry/filesystem settings are
changed to enable it.

The upstream firmware commit/archive are pinned; not every upstream dependency
archive is content-locked by this project. Keep the build log and dependency
versions when reproducing a result. Do not disable TLS verification to download.

## Before calling the pair ready

- Verify the received MCU/radio model, band/antenna and actual pad access.
- Verify the exact compiled image/partition layout for that board.
- Select the separately built touchscreen's optional OMG1 input for the bench
  test, retaining direct GPS as a manual fallback. No automatic migration.
- Test live GPS outdoors, lost-fix/unplug behavior, original timestamps, slow
  fixes, restarts, UART noise/overload and reconnects during dense map rendering.
- Test bidirectional messaging with a second known Meshtastic node; queue/ACK
  reports must not be mistaken for verified delivery.
- Confirm the local 1Hz feed does not create 1Hz LoRa position broadcasts.

Host tests/compilation are not hardware interoperability, route-safety or
emergency-communications guarantees. The payload contract is in [PROTOCOL.md](PROTOCOL.md).
Meshtastic remains GPL-3.0; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
