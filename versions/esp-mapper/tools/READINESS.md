# Navigator readiness audit

Audit date: 2026-10-04. Target: classic ESP32-WROOM DevKit and Hosyond
MSP3526 3.5-inch ST7796U SPI IPS / FT6336U capacitive display.

The objective remains an iOS-style offline mapper usable instead of a Garmin
navigator. It is **not yet proven field-ready**. Compilation and simulated
tests establish software behavior, not navigation accuracy, weather resistance,
physical controls, storage latency or battery endurance.

## Requested capabilities and evidence

| Requirement | Current implementation / evidence | Remaining proof or work |
| --- | --- | --- |
| Arduino IDE sketch; all firmware beside `.ino`; no prebuilt firmware | `arduino/OfflineMapNavigator` contains source-only sketch, headers and implementations; ESP32 Dev Module build succeeds | Upload and start the actual assembled DevKit |
| New 320x480 ST7796U display and capacitive touch | TFT setup and FT6336U driver; 52 host touch checks including rotations and failed reads | Verify module revision, level shifting, colors, four corners and full display in both orientations |
| iOS-inspired map, blue dot, Locate arrow, Search, hamburger/sidebar, +/− and scale | Main renderer and interaction code; map projection/interaction/scanline tests | Inspect actual screen readability and all normal/glove-sized control hit areas |
| Portrait/landscape, metric/imperial, persistent settings | Settings renderer, handlers and Preferences persistence | Restart device and compare orientation, units and saved settings |
| Efficient SD maps and converter; no runaway gigabyte output | Streaming MPK2 converter; 27 Python conversion/contour tests; actual reader validates 313 Oakland packs, 57,565 records and 839 polygon chunks | SD throughput and dense-map redraw timing on wired hardware |
| Map layers: contours, street/river names, trails, water, boundaries, mountains, summits; additional parks/buildings/railways/hazards | Configurable layer fields and map reader; real Oakland contour overlay and terrain grids | Inspect source coverage and layer visibility in known places; missing features must not be inferred |
| Feature name/category search | SD-backed nearest-first search and paged input; search host tests | Verify usability and delay while receiving GPS on actual SD card |
| TX-only GPS; automatic baud/protocol detection | Nonblocking repeated baud scan, including configured custom rate; late-powered receiver simulation; live NMEA and 92-byte UBX-NAV-PVT feed the same trusted navigation filter; binary tests cover corrupt/partial frames, validity, duplicate epochs and NMEA fallback | Identify GPS model and verify reception at its real rate; UBX messages other than NAV-PVT do not supply positions |
| Meaningful redraws, GPS health, stale-position warnings | Movement/speed deadbands, accepted-fix age, plausibility filter and cached telemetry; actual TinyGPSPlus integration tests | Stationary and walking trials, dense-map/search/GPX reception stress test |
| GPX following, distance remaining, off-route alert | Full-source checksummed spatial route index, visual delayed off-route alert; NavigationData tests include long routes and switchbacks | Short familiar route, out-and-back, controlled deviation and reload tests; no audible alert or generated road-routing graph |
| Breadcrumb recording and backtrack | Complete SD records, full-source reverse guidance, restart/outage breaks, latest-continuous-segment Backtrack with distance to gap and boundary stop; fault-injection and 600-point segmented switchback tests | Record, restart and backtrack a safe short hike; inspect saved original track and verify no guidance across gaps |
| Camp/trailhead/water/vehicle/hazard/custom waypoints and saved home | Save/load/destination selection and staged writes; host persistence tests | Save each type and restart; confirm positions against a reference |
| Elevation, profile, contour interval, ascent/descent | HGT terrain reader, GPX/HGT profile, gain/loss gate; terrain reference samples and contour generator tests | Compare broad terrain in Oakland hills; SRTM3 cannot resolve small hazards or bridge heights |
| Lat/lon, UTM/MGRS, coordinate export and quick marking | Coordinate conversion tests; SD/USB export; GPS Mark/map hold actions | Compare actual displayed/exported values; UTM/MGRS coverage limited to 80S–84N |
| Standing-still compass | Optional HMC/QMC level magnetometer calibration and orientation compensation; host compass tests | Select/install sensor, calibrate and check cardinal directions; tilt-compensated IMU heading is not implemented |
| Emergency information and saved-home direction | Coordinates, power/fix-age information and relative/north-up arrow; last-fix guidance labeled | Verify after lost GPS; no distress transmission is provided |
| Night/red theme and low power | Theme selection, reduced movement/detail refresh and optional backlight control | Measure energy savings; backlight cannot dim with LED disconnected |
| Battery voltage/percentage, USB detection, charging and low warning | Optional voltage/status inputs and UI; disabled by default rather than reading floating pins | Identify protected battery/charger/regulator, wire conditioned sensing, compare voltage with meter and measure runtime |
| Terrain hazards | Supplied hazard geometry classification and toggled layer | Acquire/verify appropriate local datasets; absence of hazards on screen is not evidence of safe terrain |
| Map bookmarks | Named centers/zoom, staged persistence; latest 12 displayed | Save/restart/jump on device |
| Large glove controls and optional physical controls | Larger paged controls and optional Locate/Back GPIO inputs | Capacitive-compatible gloves or wired buttons; ordinary insulating gloves will not work |
| Offline sunrise/sunset and weather notes | Validated fresh GPS calendar, configured local UTC offset, solar calculations and persisted notes | Check local date/DST offset on device; notes are not a weather forecast |
| Future e-ink display support | Geometry/data modules are separable, but current UI is directly TFT_eSPI-based | An e-ink rendering/refresh backend and exact display hardware remain unimplemented |

## Actual card data

The audit found 313 MPK files totaling 2,904,022 bytes; largest 134,994 bytes.
Search CSV is 873,621 bytes. Two HGT grids are 2,884,802 bytes each. Index,
metadata and source-attribution files are additional small files. The old
1.2+ GB conversion behavior is not present in this supplied set.

Oakland base data does not contain a coastal ocean polygon for San Francisco
Bay. Contours are generated from the supplied terrain grids, not from ordinary
OSM roads. Extra coastline and hazard coverage require actual source data.

## Device evidence still absent

Read-only Arduino board discovery on the audit date returned COM1 with no board
identity; it did not identify a connected ESP32. This does not establish whether
an unrecognized device is connected, but supplies no usable hardware-test result.
No automatic firmware upload, power cycling or physical test was performed.

Use `DEVICE_TEST_CHECKLIST.md` to collect device and short-hike results. Record
the GPS model, board/display revisions and power arrangement first. Battery and
charging sensing cannot be completed in software without that hardware. Keep
independent navigation throughout validation. Do not mark the full goal complete
until the relevant device gates and remaining requested capabilities are resolved.
