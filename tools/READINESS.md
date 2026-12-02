# Navigator readiness audit

2026-10-15 full regression follow-up: all 20 groups in `run_host_tests.ps1`
completed with exit 0, including actual regional routing, real TinyGPS parsing,
XIAO producer/main receiver, ordinary mesh client, SD persistence, touch, search
and 4,105,562 map-render/interaction checks. All 45 Python tests also pass.
Exact current main sketch compiles as recorded below. Existing host compiler
warnings (numeric narrowing and upstream string-function deprecation) remain;
this is not a warning-free or physical-device verification claim. Corrected
the device checklist and capability matrix to use the integrated ST77922 board,
separate XIAO firmware and current routing/audio behavior. No upload, UART/RF
test, battery connection or real-world navigation test was performed.

2026-10-15 incremental routing-load follow-up: touchscreen navigation now uses
`beginAsync` and bounded SD read/node/edge/turn-validation/search-initialization
batches. Cancel/Back closes the file and frees partial graph/workspace; Home
can leave calculation active. Map prefetch stays disabled throughout loading
and search. The stage/percentage display only requests a progress redraw after
its reported values change. Individual file open, allocation and SD reads can
still block; hardware responsiveness is not established by desktop tests.

Latest host checks: routing/session/WAV 149; real packs/reference/cancel-restart
187 across 12 cases; UI 376; all pass. Latest main source SHA-256:
`664b8232c6e89ddce59abfcb43b0055ec8e814dacc0d4830f4136ae463cfc8fc`.
Final stage/percentage-redraw ES3C35P Arduino build now passes: 708,055 program
bytes (22% of the 3 MiB application partition), 108,348 static RAM bytes.
This supersedes the earlier approval-service usage-limit interruption and the
intermediate 707,787-byte build. No upload occurred. On-board load/cancel,
speaker, GPS, power and XIAO/RF checks remain required. The device checklist now
uses the integrated ES3C35P hardware instead of obsolete DevKit/ST7796 wiring.

2026-10-15 Oakland routing follow-up: supplied separate Driving/Walking starter
packs under `sdcard/routing` (5,511,744 bytes combined), from original OSM XML
with snapshot 2026-07-24T11:04:51Z. This is partial Oakland coverage, not current
road conditions. Firmware disables/releases the map-data cache during route
search, caps routing allocations at 6 MiB and checks 1 MiB free PSRAM headroom.
The cache resumes after graph/search release or failure. Converter Python suite:
45 tests pass; actual regional firmware/reference: 12 cases, 139 checks pass;
routing/session/WAV: 105; cache: 12; UI: 376; map reader: 727 checks pass.
Hardware memory pressure, initial SD load latency and road/voice field behavior
remain unverified. See [starter pack details](../sdcard/routing/README.md).
Earlier ES3C35P Arduino compile passes: 706,987 program bytes, 108,276 static
RAM bytes. Main source SHA-256:
`0375bf13779eb40f7461a8e1c67c3d8032701172256257f1894e21cc6a717a30`.
No firmware was uploaded. The build figures below describe earlier stages.

2026-10-15 matching touchscreen follow-up: added the optional OMG1 receiver in
the existing Arduino sketch, separately from `xiao_gateway`. Direct GPS remains
default; source choice persists but no radio UART auto-opens. Gateway selection
uses the one Meshtastic UART, hides unsupported direct-GPS controls and retains
the existing movement/jump filter. Strict own-node/PROTO/CRC/timestamp/cadence
checks reject stale queued data, RF reports and duplicate GPS epochs. Source
changes end guidance and split tracks; disconnect/lost fix cannot keep a live
dot or spoken turns alive. Normal API refresh can repeat a snapshot without
rejuvenating it or needlessly dropping a valid fix. Fixed chat/snapshot timestamps
to use Unix UTC seconds rather than the track-format HHMMSS value.

Final Arduino ES3C35P build: 706,575 program bytes, 108,260 static RAM bytes.
Targeted checks pass: gateway sender/client/navigation 219, Meshtastic 1,586,
UI 376, direct TinyGPS navigation 49, UBX navigation 158. The gateway test uses
the separate node's actual encoder but not physical UART hardware. Main source
SHA-256: `c593c0ee59d7f5371d3d63a86542490de82a69300967649f1032e781f4ee0464`.
No upload or physical migration occurred. Actual kit/pads/power, paired UART/GPS,
on-air delivery and load/field tests remain pending. See [paired setup](XIAO_GPS_SETUP.md).

2026-10-15 earlier XIAO-only preparation: the user ordered the XIAO and approved moving
GPS + Meshtastic onto it, with one UART to the touchscreen. The custom node
project is isolated under `xiao_gateway`; the working main Arduino sketch
was unchanged during that stage. Pinned Meshtastic source + 5 guarded source patches
apply/reverse cleanly; preparation is idempotent under PowerShell 5 and 7.
The local GPS wire/producer/scheduling suite passes 10,058 checks; the Windows
SCons include-path/clone test and two API-version regression tests pass. Final
separate node build `2.7.26.54e0d8d-g1` passes (1,951,233 program bytes;
105,656 static RAM bytes). These are not physical UART/GPS/radio tests.
The matching touchscreen receiver was added subsequently as recorded above.
Keep direct GPS wiring until the actual kit/power/pins are checked for migration.
See [the separate gateway guide](../xiao_gateway/README.md). This supersedes
earlier recommendations to disable the XIAO GPS or use stock-only firmware.

2026-10-14 latest clarification supersedes the earlier radio proposals: the user
approved a compact second MCU after requesting UART and retaining Arduino IDE.
Enabled the prepared external-node client (still no UART at boot), added a
PROTO-before-wiring confirmation page and documented the proposed XIAO-S3 kit's
GPIO2 RX / GPIO4 TX connection to touchscreen TX43 / RX44. No radio has arrived
or been configured/flashed here; interoperability, board revision/pads and power
remain unverified. Radio configuration stays with the separate Meshtastic node.
Also reproduced five missed-turn regression failures at same-name one-way
junctions, fixed choice detection without turning normal bends into maneuvers,
and made empty cue access safe. New routing tests pass 101 checks.

Earlier, superseded radio architecture clarification: the user selected a bare LoRa module
on the touchscreen MCU, not a separate Meshtastic MCU. A prepared bounded serial
client/message UI passed 1,586 host checks, but it cannot drive a bare radio.
It is now disabled by default; the app explicitly shows backend/wiring pending.
The user then confirmed full-node behavior (not a leaf) and has not chosen a
module. Exact module, pin feasibility, approval to change the Arduino IDE build
workflow, and actual on-air verification remain unresolved. No radio firmware/dependency was installed and
no radio pins were opened. See MESH_INTEGRATION.md. Maps and GPS are unaffected.

2026-10-14 phone/navigation follow-up: added a 2x3 local-app launcher, separate
system Settings, explicit Navigate-only guidance, Driving/Walking regional RNG1
graphs, incoming-edge shortest-path search with forbidden-turn pairs, and SD WAV
playback through ES8311/I2S. New OSM converter uses SQLite for source nodes and
bounded device memory; it excludes unsupported/conditional restrictions instead
of ignoring them. Road graphs load only on Navigate and are released after path
calculation; no road pack/GPX loads at boot. Startup warmup is the center plus
at most two neighbors, updated at the first accepted fix. Meshtastic is only a
future-app placeholder. New tests cover explicit instruction gating, generated
graph/firmware compatibility, restricted detours, access, one-ways, malformed/SD
failures, WAV parsing, and all supplied voice clips. Physical voice, launcher,
route matching, cancel/end silence and SD/GPS stress tests are still required.
See OFFLINE_NAVIGATION.md; there is no production navigation/road-safety claim.
Final S3 compilation: 679,475 bytes program, 87,340 bytes static RAM. Full host
suite passed, with 81 new routing/session/WAV checks and 40 Python tests. Eleven
voice clips total 1,080,826 bytes. At that stage no real RNG pack was bundled
(superseded by the Oakland starter packs above):
two attempts to retrieve the public Oakland source failed TLS negotiation in
this environment; the source query and manual-download instructions are supplied.
No firmware was flashed and no existing map/track/waypoint data was removed.

2026-10-14 follow-up: user confirmed 25 kHz PWM silences the whine. Corrected
ST77922 inversion to supplier INVON for negative-looking colors; expected color
names now appear in Legend. Generic POI dots follow Buildings/place dots and
are hidden in Fast. Added a 2 MiB PSRAM tile/index LRU with pinned leases, SD
fallback and idle-neighbor prefetch; cache clearing also invalidates the screen
background cache. Coordinates moved into GPS/battery with WGS84/UTM/MGRS labels.
GPS pins persist through a restricted number pad (current RX46 / TX45). Optional
BN-220/u-blox commands probe identity, query current settings, preserve unrelated
fields, check ACK/NAK and read back changes. No automatic GPS flash writes or
resets. Receiver power, GNSS capabilities, voltage levels, actual new colors,
warm-cache timings and physical receiver-command behavior still need board tests.

2026-10-14 UI follow-up: boot stage display; shared touch debounce/release guard;
separate settings/layers/waypoints; switch rows and explicit option pickers;
progressive, buffered nearest-so-far search with stable displayed snapshots;
GPS-anchored destination line with clear action, width-fitted names and waypoint
zoom; regional road/water overview; theme legend and Device diagnostics; NMEA/UBX
stationary motion filtering; 25 kHz backlight PWM. The installed 3.3.11 ESP32-S3
core enables task runtime statistics, so Device CPU load uses real counters.
Touch behavior, display layout, wide-zoom latency, drift under real reception
and brightness noise still require the user's physical tests after upload.

2026-10-14 follow-up: user confirmed the ST77922 display works after fixing
zero-payload QSPI commands. Added a persistent five-step Quality slider,
4 KB map/index read buffers, reuse of the last map background in PSRAM and
projection-scale reuse. Serial `[MAP]` timings distinguish map work from overlays
and LCD transfer. Actual redraw latency on the board is not yet measured; GPS,
battery and field/endurance validation remain outstanding.

2026-10-14 hardware update: default target is now the integrated Hosyond/LCDWIKI
ES3C35P ESP32-S3 with ST77922 QSPI, 0x55 touch and SDMMC. See S3_FLASHING.md.
Native PSRAM framebuffer/stripe transfer, software rotation, touch reset/driver,
SDMMC pins, GPIO41 dimming, GPIO8 battery divider and GPIO44 UART input replace
the external-DevKit setup below. Earlier physical evidence does not validate
this new board. GPS model, battery polarity, actual screen/touch/SD behavior and
field/endurance results remain outstanding. Separate USB/charging sense is not
available from a verified exposed signal. The old audit rows describe the legacy
baseline; their device-specific assumptions must not be applied to ES3C35P.

Audit date: 2026-10-04. Target: classic ESP32-WROOM DevKit and Hosyond
MSP3526 3.5-inch ST7796U SPI IPS / FT6336U capacitive display.

The objective remains an iOS-style offline mapper usable instead of a Garmin
navigator. It is **not yet proven field-ready**. Compilation and simulated
tests establish software behavior, not navigation accuracy, weather resistance,
physical controls, storage latency or battery endurance.

## Requested capabilities and evidence

| Requirement | Current implementation / evidence | Remaining proof or work |
| --- | --- | --- |
| Arduino IDE sketch; all firmware beside `.ino`; no prebuilt firmware | Source-only `arduino/OfflineMapNavigator`; exact current ES3C35P ESP32-S3 build passes | User upload and on-board acceptance of this revision; no automatic upload |
| Current integrated 320x480 ST77922 display and capacitive touch | QSPI/PSRAM renderer, 0x55 touch driver; 49 host touch checks; user previously confirmed display works | Inspect latest colors, corners, controls and orientations; no old DevKit touch level shifter |
| Local phone-style launcher | Twelve local apps, six per page in a 2x3 grid; separate map/system settings | Physical launch/return/paging/touch testing; no cellular calls or SMS |
| Separate GPS/Meshtastic XIAO | Isolated pinned custom node firmware builds; matching optional main receiver has 219 sender/client/navigation checks, ordinary API client has 1,586 checks | Confirm received kit/pads/power; paired UART/GPS and second-node on-air send/receive tests |
| Fully offline road routing and spoken maneuvers, only after Navigate | Separate RNG1 Driving/Walking packs, bounded incoming-edge search, SD WAV playback; 149 routing/session/WAV checks and 187 actual regional checks | Initial SD load/cancel timing, real PSRAM pressure, speaker and field validation; no automatic rerouting/live closure feed |
| iOS-inspired map, blue dot, Locate arrow, Search, hamburger/sidebar, +/− and scale | Main renderer and interaction code; map projection/interaction/scanline tests | Inspect actual screen readability and all normal/glove-sized control hit areas |
| Portrait/landscape, metric/imperial, persistent settings | Settings renderer, handlers and Preferences persistence | Restart device and compare orientation, units and saved settings |
| Efficient SD maps and converter; no runaway gigabyte output | Streaming MPK2 converter; 27 Python conversion/contour tests; actual reader validates 313 Oakland packs, 57,565 records and 839 polygon chunks | SD throughput and dense-map redraw timing on wired hardware |
| Map layers: contours, street/river names, trails, water, boundaries, mountains, summits; additional parks/buildings/railways/hazards | Configurable layer fields and map reader; real Oakland contour overlay and terrain grids | Inspect source coverage and layer visibility in known places; missing features must not be inferred |
| Feature name/category search | SD-backed nearest-first search and paged input; search host tests | Verify usability and delay while receiving GPS on actual SD card |
| TX-only GPS; automatic baud/protocol detection | Nonblocking repeated baud scan, including configured custom rate; late-powered receiver simulation; live NMEA and 92-byte UBX-NAV-PVT feed the same trusted navigation filter; binary tests cover corrupt/partial frames, validity, duplicate epochs and NMEA fallback | Identify GPS model and verify reception at its real rate; UBX messages other than NAV-PVT do not supply positions |
| Meaningful redraws, GPS health, stale-position warnings | Movement/speed deadbands, accepted-fix age, plausibility filter and cached telemetry; actual TinyGPSPlus integration tests | Stationary and walking trials, dense-map/search/GPX reception stress test |
| GPX following, distance remaining, off-route alert | Full-source checksummed spatial route index, visual delayed off-route alert; NavigationData tests include long routes and switchbacks | Familiar route, out-and-back, controlled deviation and reload tests; GPX/backtrack do not generate spoken road-junction turns |
| Breadcrumb recording and backtrack | Complete SD records, full-source reverse guidance, restart/outage breaks, latest-continuous-segment Backtrack with distance to gap and boundary stop; fault-injection and 600-point segmented switchback tests | Record, restart and backtrack a safe short hike; inspect saved original track and verify no guidance across gaps |
| Camp/trailhead/water/vehicle/hazard/custom waypoints and saved home | Save/load/destination selection and staged writes; host persistence tests | Save each type and restart; confirm positions against a reference |
| Elevation, profile, contour interval, ascent/descent | HGT terrain reader, GPX/HGT profile, gain/loss gate; terrain reference samples and contour generator tests | Compare broad terrain in Oakland hills; SRTM3 cannot resolve small hazards or bridge heights |
| Lat/lon, UTM/MGRS, coordinate export and quick marking | Coordinate conversion tests; SD/USB export; GPS Mark/map hold actions | Compare actual displayed/exported values; UTM/MGRS coverage limited to 80S–84N |
| Standing-still compass | Optional HMC/QMC level magnetometer calibration and orientation compensation; host compass tests | Select/install sensor, calibrate and check cardinal directions; tilt-compensated IMU heading is not implemented |
| Emergency information and saved-home direction | Coordinates, power/fix-age information and relative/north-up arrow; last-fix guidance labeled | Verify after lost GPS; no distress transmission is provided |
| Night/red theme and low power | Theme selection, reduced movement/detail refresh and integrated GPIO41 backlight at 25 kHz PWM | Measure actual energy savings and brightness behavior |
| Battery voltage/percentage, USB detection, charging and low warning | GPIO8 divided battery voltage and UI estimates; unverified USB/charge sense inputs stay disabled | Confirm battery polarity/protection and power design; compare meter voltage/runtime; USB/charge detection needs verified hardware |
| Terrain hazards | Supplied hazard geometry classification and toggled layer | Acquire/verify appropriate local datasets; absence of hazards on screen is not evidence of safe terrain |
| Map bookmarks | Named centers/zoom, staged persistence; latest 12 displayed | Save/restart/jump on device |
| Large glove controls and optional physical controls | Larger paged controls and optional Locate/Back GPIO inputs | Capacitive-compatible gloves or wired buttons; ordinary insulating gloves will not work |
| Offline sunrise/sunset and weather notes | Validated fresh GPS calendar, configured local UTC offset, solar calculations and persisted notes | Check local date/DST offset on device; notes are not a weather forecast |
| Future e-ink display support | Geometry/data modules are separable; NavigatorDisplay currently implements the TFT backend | An e-ink rendering/refresh backend and exact display hardware remain unimplemented |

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
