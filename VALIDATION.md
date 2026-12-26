# Libremaps validation — October 29, 2026

## Firmware build

ESP32 Arduino 3.3.11; ESP32S3 Dev Module; 16 MB QIO flash; OPI PSRAM;
USB CDC; app3M_fat9M_16MB partitions. The integrated launcher, app settings,
status bar, waypoint management, six driving dashboards, ten driving tools,
and generalized spatial search compile successfully.

Final build from the published Libremaps project:

- Application: 847,499 / 3,145,728 bytes (26%).
- Static RAM: 156,496 / 327,680 bytes (47%); 171,184 bytes remain before runtime allocations.
- Search metadata uses PSRAM when available; the supplied 1,021 shards use about
  28 KiB for the sorted directory. Map and camera records remain streamed.
- Bluetooth is stopped at startup. Wi-Fi is off at boot and starts only on user
  request. The Meshtastic connect/poll paths stay gated off while wireless is disabled.

## Tests completed

- Display content offset, rotation, clip rectangle, and GPS state/quality models.
- Waypoint rename, drag-coordinate persistence, favorite, delete, hidden archive,
  independent identical points, Home generations, reload, short writes and failed renames.
  Repeated archive appends were tested to avoid CSV newline framing in binary data.
- Existing NavigationData suite: 4,685 checks passed, including saved data recovery.
- Trip integration, gaps, reset, clock rollover, portrait/landscape footer hit
  testing with and without the status bar, and screen cycling.
- Profiles, direction filtering, geofence entry/rearming, journal recording,
  summary publication/recovery, silent replay, speed-limit ambiguity/direction,
  overspeed hysteresis, and route-camera projection.
- Real supplied camera-pack CRC verification passed for 59 tiles / 3,389 records;
  a deliberately changed tile was detected. Source date remains unknown.
- General category inference, category-first / nearest-shard traversal, complete
  all-category scanning, cancellation, corruption, and same-size stale-source detection.
  The actual Oakland pack returns Lake Temescal as the exact first water match.
- Legacy search: 37 checks passed. It is explicitly labeled legacy in the UI;
  true nearest-shard order requires the supplied new spatial data files.
- Existing routing / explicit navigation / WAV checks: 149 passed.
- Existing UI touch / choices / drift checks: 376 passed.
- Existing actual TinyGPSPlus navigation checks: 49 passed; gateway GPS: 219 passed.
  Meshtastic protocol regression job also passed; no radio was connected/enabled by it.
- Python data-builder and GeoJSON-converter regressions: 19 tests passed.
- Four alert WAVs use mono 16-bit PCM at 16 kHz; the two new clips fit the player's size limits.
- The SD update ZIP passed archive CRC checks. Its 68 assets exclude personal
  waypoints, journals, traces, geofences and speed-limit files.

## Data and deployment

The supplied search index contains 16,275 records in 1,021 category/geographic
shards on a 0.01-degree grid. Per-shard CRCs and a complete source-CSV CRC are
verified before results are marked complete. Regenerate for custom map indexes.

The latest integrated build was flashed to ESP32-S3 COM36 on October 29, 2026.
All written flash hashes were verified and the board was hard-reset. The uploaded
application SHA256 matches release/build-manifest.json. Physical SD assets were
not installed by the upload; copy the SD update separately.

No real speed-limit or speed-camera dataset was invented. The speed assistant
stays unknown until explicit road-limit data is imported. Physical display
appearance, touch alignment, pin dragging, receiver transitions, audio, SD
concurrency and RF silence still require device testing. A separately powered
external radio cannot have its RF power controlled without a hardware link.
