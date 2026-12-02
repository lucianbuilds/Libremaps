# Separate XIAO verification — 2026-10-15

## First physical installation — supersedes pre-arrival status below

The user confirmed the XIAO ESP32S3 + Wio-SX1262 915 MHz kit, with no GPS or
inter-board UART wires connected. USB identity/ROM queries confirmed ESP32-S3
rev 0.2, 8 MB flash and 8 MB embedded PSRAM. A full 8,388,608-byte pre-install
backup was saved under ignored `.build/backups`, independently verified against
the original flash, then the approved full erase/install was performed.
Stub reads failed around 0x13e000; the slower ROM reader completed and verified.
The backup is private, not a distributable firmware artifact.

The custom factory image and matching LittleFS image were written at 0x0 and
0x670000 using actual partition metadata. Both passed independent digest
verification, using the same explicit 8 MB flash-header setting. No separate
OTA-helper image was available/installed in app1. Application booted on COM37.
`probe_usb.py --port COM37` performed a read-only standard USB config request:
firmware **2.7.26.54e0d8d-g1**, hardware model **81**, config handshake **PASS**.
The helper prints no channel keys or peer data and sends no RF packet/config write.

Boot/runtime logs show GPS probing with no receiver attached and LoRa TX disabled
because the region remains unset. Region, channels, Serial PROTO/pins and GPS
settings still require configuration before wiring. No on-air or GPS-fix test
has passed yet. The touchscreen sketch/flash and all physical wiring were untouched.
The historical preparation-only statements below describe the earlier build stage.

Target: `offlinemaps-xiao-gateway`, extending the pinned upstream
`seeed-xiao-s3` (8 MB flash) profile. Actual received hardware is not yet checked.
Custom version: **2.7.26.54e0d8d-g1**. No upload, erase, reset or serial-port
connection was performed. This records the XIAO-only preparation stage; the
touchscreen was not edited during that stage. A later matching receiver update
is documented in [paired setup](../tools/XIAO_GPS_SETUP.md).

## Passed

- Full isolated ESP32-S3 build/link/application and factory-image generation.
  Final run: 411.83 seconds, exit 0. Program 1,951,233 bytes out of the profile's
  3,342,336-byte application limit; static RAM 105,656 bytes. The board definition
  reports RAM against 8 MB including PSRAM; its percentage is not an internal
  free-heap measurement.
- Actual `GPS.cpp`, `SerialModule.cpp` and the new snapshot/encoder compile
  against the pinned Meshtastic/Arduino ESP32 toolchain, not just stubs.
- Host C++ GPS wire, producer, scheduling, bounds, CRC, age/wrap and concurrency:
  **10,058 checks, zero failures**.
- SHA-256 source archive check + pristine application/reversal of all five
  upstream source patches. Preparation is idempotent in PowerShell 5 and 7.
- Windows SCons include expansion and clone isolation: one test passed.
- API version length/terminator guard: two tests passed. The first experimental
  `-omg1` label was too long for the API's 18-byte string array; `-g1` fixes it.
  Obsolete `-omg1` outputs were moved into the temporary build directory's
  `not-for-flashing-old-omg1` subfolder, not deleted.
- Existing PlatformIO Python environment restored after an initial upstream
  bootstrap installed helpers. Final builds use the separate project's own
  Python environment, package cache and compiler. Arduino IDE was not changed.

Upstream warnings remain (fallthrough, unused variables, AES qualifiers/library
LTO declaration mismatch); they are not proof of runtime failure or hardware
compatibility. The corrected final build has no metadata-truncation warning.

## Local output fingerprints (not checked-in binaries)

Application `firmware-offlinemaps-xiao-gateway-2.7.26.54e0d8d-g1.bin`:
1,951,664 bytes; SHA-256
`764068b5d81b349ee4a813913e7b6c1de22148804c236ce2e2697b2230450b12`.

Combined `firmware-offlinemaps-xiao-gateway-2.7.26.54e0d8d-g1.factory.bin`:
2,017,200 bytes; SHA-256
`fff4d308309e8d0f33da81db8bd0bd150dc12608f8e94186b4cc42398a24f701`.

Generated artifacts are in the isolated temporary build cache, not the main
Arduino folder. A rebuild can change timestamps/hashes; compare against the
specific build being used, not an assumed permanent fingerprint. Board identity,
partition/image choice and power/pins must be checked before any future flash.

The baseline `arduino/OfflineMapNavigator/OfflineMapNavigator.cpp` SHA-256 before
the later optional receiver update was
`beb2095e810dfc2888fb2633a729ec785f906a0c938f907c4a3f221eeb38ee0d`.

## Still required

The touchscreen now has a matching, separately compiled and host-tested optional
OMG1 input (Direct GPS default). Confirm the actual kit/power/pins and use the
paired setup checklist before moving the BN-220. Hardware GPS, UART
reconnect/lost-fix behavior, on-air messaging with a second node, real memory/
power draw and no unintended 1 Hz LoRa broadcasts remain unverified. Keep the
working direct-GPS wiring until those migration prerequisites are met.
