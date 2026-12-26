# Libremaps

Offline maps, navigation, camera advisories, driving dashboards and local SD tools
for the Hosyond / LCDWIKI ES3C35P ESP32-S3 display with its built-in speaker.
Based on ESP Mapper and Flockalert, with a separate Git project and firmware.

The home screen has **Maps, Driving, Waypoints, Compass, Settings, Workout, Weather,
Assistant, Calculator, Trails, Meshtastic, Bike**. Emergency, Bookmarks, Routes,
Elevation and Device information are in Settings. Settings > Apps groups app
preferences. The status bar shows the time, GPS state, Wi-Fi and battery. Wi-Fi is
off until you turn it on. Meshtastic needs the optional XIAO radio board running the
firmware in [xiao_gateway](xiao_gateway/README.md); radio messages between two
nodes have not been fully tested.

Waypoints have rename, delete, drag-to-move, favorite, and hidden-SD-archive actions.
Map opening shows the shared startup-style loading screen without a fixed wait.
Search infers general categories and scans nearby geographic shards outward,
then continues through other categories and all indexed SD map features.

Driving has six screens and the ten requested tools: radar, approach filtering,
route-camera timeline, widget editor, profiles, replay/demo, journal, data health,
geofence reminders, and explicit offline speed-limit guidance. Unknown/missing
camera or speed-limit data is not inferred. The provided ALPR pack has 3,389
records; no real speed-limit or speed-camera dataset is fabricated.

See **[FEATURES.md](FEATURES.md)** for controls, limits, per-app settings, storage,
and data-import formats. **[VALIDATION.md](VALIDATION.md)** records the build and
regression evidence; physical display, touch, speaker and driving checks remain.

Open `arduino/OfflineMapNavigator/OfflineMapNavigator.ino` in Arduino IDE and follow
[the S3 board settings](tools/S3_FLASHING.md). The host-tested build script is
`tools/build_libremaps.ps1`. Firmware binaries are generated in the ignored
`build` directory; a firmware upload does not install SD assets.

The generated **release/Libremaps-sd-update.zip** contains the supplied camera
pack, matching search index, integrity metadata and alert clips. Preserve personal
waypoints, traces, journals and reminders. For custom/expanded map indexes, rebuild
search shards against the card's own `places.csv` instead of replacing it with the
supplied Oakland one. See FEATURES.md before copying SD data.

The original mapper reference follows. Its historical launcher / radio descriptions
are superseded by the current interface and wireless behavior described above.

---

# Offline Map Navigator — Hosyond ESP32-S3 capacitive IPS

## Current board: integrated Hosyond / LCDWIKI ES3C35P

The default is now the 3.5-inch ESP32-S3 N16R8 board with a 320x480 ST77922
QSPI display and built-in touch/SDMMC. Follow **[S3 flashing instructions](tools/S3_FLASHING.md)**.
Install LovyanGFX and TinyGPSPlus; select ESP32S3 Dev Module, 16 MB QIO flash,
OPI PSRAM and USB CDC enabled. No TFT_eSPI User_Setup.h changes are needed for
this board. GPS pins are editable under GPS / battery; this user's defaults are
ESP RX GPIO46 (from GPS TX) and ESP TX GPIO45 (to GPS RX). Existing SD maps remain usable.
The display now works on the user's board; full touch/SD/GPS and field verification
on this new board is still required. USB/charging detection is not inferred from
battery voltage. Do not use the old wiring guide for this integrated board.

### Phone launcher and separate offline navigation

New: a two-column, three-row local-app home screen, separate system Settings,
explicit **Navigate / End** controls, and optional SD-card spoken road maneuvers.
Search/waypoint selection stays a silent preview. Navigation instructions start
only after Navigate; End, red X, map double-tap or selecting a different target
stops them. Calls/SMS are not implemented. The approved radio design is a compact
second MCU running Meshtastic, connected over UART; the touchscreen stays an
Arduino IDE sketch. Its Meshtastic app includes a bounded inbox, reviewed sends,
reported-node map previews, UART settings and optional plaintext SD chat history.
The UART stays off until Connect and the PROTO-setup confirmation. No bare-radio
driver, leaf library or PlatformIO port is required on the touchscreen. Hardware
interoperability is not yet verified. See [radio setup and limitations](tools/MESH_INTEGRATION.md).

The ordered XIAO ESP32S3 + Wio-SX1262 will also host the BN-220 GPS. Its custom
Meshtastic firmware is kept entirely separate in **[xiao_gateway](xiao_gateway/README.md)**;
the touchscreen remains its own Arduino IDE sketch. The matching receiver now
supports **GPS / battery → GPS settings → GPS source → XIAO gateway GPS**, while
Direct GPS UART remains the default. The UART still requires explicit Connect
after PROTO setup; no GPS source or wiring is changed automatically. Both builds
and host integration checks pass, but physical interoperability is pending.
Follow [the paired setup and bench checklist](tools/XIAO_GPS_SETUP.md) before
migrating the current direct GPS wiring.

**[Offline navigation setup and limitations](tools/OFFLINE_NAVIGATION.md)** explains
the new original-OSM routing download and included voice clips. Existing map
artwork is unchanged. Routing data belongs in `/routing`, never `/maps`: it loads
only on Navigate, then the graph/search workspace is freed once the chosen route
is ready. No routing pack or GPX route loads at boot. Startup caches the center
map tile plus at most two neighbors around the saved/default area, then updates
around the first fresh GPS fix. The map LRU remains capped at 2 MiB.

Generate the separate road/path packs with `tools/osm_to_routing.py` using an
original `.osm` export including restriction relations, **not** the old GeoJSON.
The bounded first version supports shortest-distance Driving/Walking routes in
one regional pack, mapped one-ways/access and via-node turn restrictions. It
conservatively excludes unsupported restrictions and driving U-turns. It is not
a validated substitute for road signs or a production navigation system. Follow
the setup guide before copying `sdcard/routing` and `sdcard/audio` to your card.
An [Oakland starter routing pack](sdcard/routing/README.md) and the voice clips
are supplied. It covers only part of Oakland, using a July 24, 2026 source
snapshot, not current road conditions. Use the updated firmware with temporary
map-cache release during routing. Physical speaker/route/Home testing is pending.

### Colors, clutter, PSRAM and BN-220 update

- The ES3C35P ST77922 needs `CONFIG_LCD_INVERT=1`, matching the supplier INVON
  sequence. Turning inversion off caused the negative-looking light theme
  (black background, orange water, blue/red reversal, pink switches). The legend
  now writes the expected color beside every feature sample, plus GPS, destination,
  switch-on and background colors. This does not change the map palette.
- Parking, drinking-water and other generic place dots follow the **Buildings /
  place dots** switch. Fast hides those dots even if that switch is on. Saved
  waypoint/home/destination markers and hazard symbols are independent, and
  feature Search still finds the hidden places.
- A separate **2 MiB PSRAM map-data cache** holds up to 24 recently used tile/index
  files. Visible tiles load on demand; when idle at close zoom, one nearby tile
  is prefetched per half-second call. Active readers pin their bytes against
  eviction. Oversized tiles (over 512 KiB), insufficient PSRAM and failed fills
  fall back to buffered SD reads. Rendering/geometry work still happens after a
  cache hit; it is not an instant-render guarantee. Device shows cache usage and
  hit/miss counts, with **Clear cache** to reload map files changed on SD. Reboot
  also clears it. The saved-map-background cache is retained separately.
- **GPS / battery** now contains Coordinates, GPS signal/health, GPS settings and
  battery/power. Coordinates label WGS84 latitude/longitude, UTM components and
  MGRS (Military Grid Reference System). Coordinates is no longer a sidebar item.
- GPS settings include a number pad for ESP RX/TX, preferred host baud, auto baud,
  and an optional command link. The S3 exposes only GPIO43/44/45/46 here.
  Shared, USB, flash/PSRAM and display pins are rejected. GPIO45/46 are
  strapping pins: keep the existing confirmed wiring; do not attach an
  external driver that forces its boot level. TX=-1 disables receiver commands.
- With ESP TX connected to BN-220 RX, enable **GPS command link**, then **Probe /
  identify receiver**. Commands use documented u-blox 8/M8 UBX polls, ACK/NAK and
  readback, not assumptions based on the BN-220 label. Receiver baud is separate
  from the ESP listening baud. Rate choices are 1/2/5/10 Hz; 2/5 Hz require at
  least 38400 baud and 10 Hz requires 115200 to leave room for NMEA output.
  GNSS choices are GPS (+ existing augmentation), GPS+GLONASS and GPS+Galileo;
  unsupported channel combinations are rejected, with existing signal flags
  preserved. Receiver power-save requires GLONASS off. Sleeping or lost-fix GPS
  data still becomes stale normally; the app never pretends it remains live.
- Changes to the **receiver** are RAM-only, not automatically saved to GPS flash
  or reapplied on boot. Cold power loss can restore the GPS's own defaults; keep
  auto baud on, or explicitly reconnect at the receiver's baud and reapply changes.
  ESP pin/host preferences are saved locally. A successful ACK alone is not shown
  as success: readback must agree. Failed baud verification triggers a recovery
  scan even if normal auto baud is off. Some BN-220 variants may not support these
  UBX commands; receive-only NMEA operation remains available.

Protocol reference: [u-blox 8/M8 receiver and protocol specification](https://content.u-blox.com/sites/default/files/products/documents/u-blox8-M8_ReceiverDescrProtSpec_UBX-13003221.pdf).

### Touch, search and navigation UI update

- Startup shows the current stage: config, touch, GPS detection, SD mount,
  tracks, bookmarks, waypoints, metadata, a few maps, compass, power and Home.
  Navigation packs and GPX routes are deliberately not loaded at boot.
  Display initialization itself is reported on USB Serial before the LCD works.
- A shared touch guard filters press/release glitches and requires a clean
  release after page/sidebar changes. Settings, portrait paging and keyboard
  keys use this same guard, not independent timers that can leak taps between pages.
- Sidebar entries now separate **Map settings**, **Layers**, **Waypoints**,
  **Device** and a theme-matched **Legend**. Waypoints starts with **Mark waypoint**;
  opening the list never saves a point. Selecting a saved waypoint zooms to 2 m/px
  (`CONFIG_WAYPOINT_METERS_PER_PIXEL`). Without fresh GPS, marking explicitly
  saves a map pin instead of claiming a live GPS waypoint.
- On/off settings use switches. Orientation (including flipped), theme, units
  and UTC region/offset open selection lists. UTC offsets include half/quarter
  hours; they are **fixed offsets**, not automatic daylight-saving time rules.
- Search scans in short, cancellable slices with buffered SD reads. It publishes
  up to 64 nearest matches found so far, sorted by distance; the true nearest
  set is final only after the scan finishes. Displayed rows remain stable under
  a finger. Leaving Search cancels work; returning from its editor restarts it.
  Read errors clear partial results and explicitly mark the scan incomplete.
- Destination lines originate only at a **fresh GPS fix**, never the map center.
  The red X on the destination card clears the destination. Double-tapping the
  map also clears it while retaining double-tap zoom. This does not stop a
  separately active GPX route or Backtrack session. Long labels are ellipsized
  to measured pixel width; the full saved name is unchanged.
- At 18 m/px and wider, the map uses a basic major-road/water overview without
  map labels or optional detail; sub-three-pixel water polygons are skipped.
  Routes, breadcrumbs, destination pins and saved waypoints remain overlays.
- Device lists flash/firmware capacity, CPU frequency and measured two-core
  average CPU load, heap, PSRAM, SD capacity/usage, uptime, SDK and GPS filter state.
  CPU load needs two runtime-counter snapshots; cores without those counters
  show unavailable rather than estimating CPU usage from loop delay.
- The shared NMEA/UBX motion filter holds low-speed jitter inside the configured
  15 m stationary deadband, while continuing to refresh GPS health/time. Three
  spaced, consistent fixes outside it release slow movement; known moving speed,
  unknown speed and post-outage recovery do not freeze position. Held speed is
  shown as zero only when a valid low-speed reading exists. This is filtering,
  not an improvement to the receiver's underlying accuracy.
- Backlight PWM is now 25 kHz instead of 5 kHz (`CONFIG_BACKLIGHT_PWM_HZ`).
  The brightness-dependent whine is likely electrical/PWM noise, not an alert;
  whether this change silences the particular board needs physical confirmation.

### Quality and memory behavior

The first row of Layers & settings is a touch/drag **Quality** slider with five
positions: Fast, Light, Balanced (default), Detailed, Full. The choice survives
restart; the default for a fresh install is `CONFIG_DEFAULT_MAP_QUALITY` in config.h.
Lower quality reduces label counts and simplifies tiny decorative line segments.
Fast hides contours; Light/Balanced show only recognized 100 m index contours.
Below Detailed, buildings, railways and administrative boundaries are hidden.
Detailed/Full honor all selected layers, with Full allowing the most labels.
This does not alter the saved layer switches, trails, hazard markers, routes,
breadcrumbs, waypoints, GPS accuracy or navigation calculations. Missing source
hazards are still missing: no quality level makes the map a complete hazard survey.

Changed map views use the bounded PSRAM tile cache described above; cache misses
load eligible tiles, while oversized/uncacheable files use 4 KB SD read buffers.
ES3C35P also keeps the last rendered map background in a separate
307,200-byte PSRAM cache. Returning from a menu or updating GPS/route overlays
can reuse it if center, zoom, layers, quality, theme, orientation, units and glove
mode are unchanged. Panning/zooming can reuse cached tiles; missing tiles still need SD reads.
The live overlays are drawn fresh; the cache never freezes navigation data.
If cache allocation fails, drawing falls back to SD without failing startup.
Serial Monitor reports `[MAP]` cache hit/miss, SD-plus-map time, overlay time and
LCD transfer time. Hardware speed improvements must be measured on the device;
there is no claimed frame rate yet. Existing SD maps do not need regeneration.

## Legacy board: CONFIG_BOARD_PROFILE=0

Arduino IDE firmware for a standard ESP32-WROOM DevKit with the Hosyond / LCDWIKI
MSP3526 3.5-inch 320×480 ST7796U IPS module and FT6336U capacitive touch.
Display and module microSD slot share SPI; touch uses I2C. This module does not
contain an ESP32. The cracked 4-inch CYD is no longer the default hardware target.
Every firmware .cpp and .h stays beside OfflineMapNavigator.ino.

### Legacy DevKit upload through Arduino IDE

1. Install the ESP32 board package, TFT_eSPI by Bodmer, and TinyGPSPlus by Mikal Hart.
2. Copy arduino/OfflineMapNavigator/TFT_eSPI_User_Setup.h over your TFT_eSPI library's
   User_Setup.h (usually Documents/Arduino/libraries/TFT_eSPI/User_Setup.h).
3. Open arduino/OfflineMapNavigator/OfflineMapNavigator.ino.
4. Choose ESP32 Dev Module, 4 MB flash, the default partition scheme, and your COM port.
5. Upload. Settings and optional wiring are in the sketch's config.h.

Wire the module using [the DevKit wiring guide](tools/DEVKIT_WIRING.md) first.
The new ST7796 setup above is required; neither the old CYD pin setup nor an
ILI9341 setup matches this hardware. FT6336U support is included in the sketch;
no extra touch library is needed. Touch rotation follows portrait/landscape.
If a physical corner test shows mirrored/swapped coordinates, change the native
touch correction flags in config.h; resistive touch calibration is not used.
No prebuilt firmware or PlatformIO project is needed.

Connect GPS TX with **3.3 V logic** to GPIO25 (CONFIG_GPS_RX_PIN), share GND, and
power the GPS at its specified voltage. GPS RX is not needed. Baud/protocol
detection starts at CONFIG_GPS_BAUD, then scans 9600, 4800, 38400, 57600 and
115200 without duplicate rates. Scanning is nonblocking and repeats until a
checksummed protocol is received, so a GPS powered up late at a different baud
can be found without restarting. Once recognized, the baud stays locked even
while satellites/fixes are unavailable; losing a fix must not trigger baud
changes. CONFIG_GPS_AUTO_DETECT=0 keeps only the configured rate. The per-rate
window defaults to 1200 ms; increase it for receivers emitting messages less
often than once per second. Live position supports NMEA
and the 92-byte UBX-NAV-PVT message. This is receive-only: the receiver must
already emit a supported message; GPS RX wiring/configuration is not required.
Older UBX-only receivers without NAV-PVT need NMEA enabled externally.
NAV-PVT is preferred on mixed streams while fresh; NMEA can resume after five
seconds without a new binary epoch. Repeated binary epochs do not refresh a fix.
Checksums, fix-valid flags and coordinate ranges are checked before navigation;
no-fix packets pause guidance, and 2D fixes do not supply GPS altitude. UBX's
PDOP is labeled PDOP, never presented as HDOP or measured accuracy. NAV-PVT UTC
must be valid and fully resolved; leap-second minutes are unavailable rather
than normalized incorrectly. Binary parsing is fixed-memory with a timeout and
bounded packet length. Other checksummed UBX messages can identify the protocol
but cannot produce positions. Field layouts follow the
[u-blox interface specification](https://content.u-blox.com/sites/default/files/documents/u-blox-F9-HPS-1.30_InterfaceDescription_UBX-22010984.pdf).

## Oakland map card

The Oakland GeoJSON and generated 20 m SRTM contours are already converted into
sdcard/maps and sdcard/search: 313 small MPK2 packs, about **3.62 MiB combined**.
Copy those two complete folders to
the root of a FAT32 microSD card, replacing the old maps/search folders. Also
copy the supplied elevation folder for offline terrain altitude and profiles;
the two grids add 5.50 MiB (about 9.12 MiB for maps, search and terrain together). Your
tracks, routes, waypoints, bookmarks, notes and elevation files are separate.

The old gigabyte output came from a chunk loop repeatedly writing a long line's
final point. That loop is fixed and covered by regression checks. The new converter
streams input, uses a disk-backed search index, simplifies lines to a 2 m
tolerance, preserves polygon shells/holes, clips lines across tile edges, and
publishes completed map sets only. Base-only Oakland conversion measured 19.6 MiB
peak memory; conversion with the contour overlay took about 20 seconds. The
largest current pack is 134,994 bytes. Upload the updated
sketch alongside these new maps. Old MPK1 packs remain readable as outlines.

To regenerate Oakland from **Command Prompt**, run from this project folder:

~~~bat
py tools\geojson_to_mpk.py "%USERPROFILE%\Downloads\export-oakland.geojson" sdcard --tile-km 2 --overlay examples\oakland-contours.geojson
~~~

For **PowerShell**:

~~~powershell
py tools\geojson_to_mpk.py "$env:USERPROFILE\Downloads\export-oakland.geojson" sdcard --tile-km 2 --overlay examples\oakland-contours.geojson
~~~

Use 2 km tiles for dense cities, or 5–10 km for sparse areas. The firmware streams
all tiles intersecting the current screen, including neighboring tiles at edges.
See tools/MAP_GENERATION.md for options, measured output, and recovery behavior.
Source attribution: map data © OpenStreetMap contributors, https://www.openstreetmap.org/copyright.
Keep source/provider attribution with maps you distribute.

## SD layout

~~~text
maps/
  index.csv
  metadata.cfg
  tile_*.mpk
search/
  places.csv
routes/
  active.gpx
  active.rte                # automatically rebuilt full-point guidance index
tracks/
  current.csv
  hike_*.csv                 # archived when starting a new hike
waypoints/
  saved.csv
  home.csv
  coordinates.txt           # coordinate export
bookmarks/
  saved.csv
elevation/
  N37W123.hgt                # supplied west Oakland terrain grid
  N37W122.hgt                # supplied east-of-122° terrain grid
  SOURCES.txt
notes/
  weather.txt
~~~

Generated maps and search are replaced as complete sets by the converter. Keep
hand-maintained data in the other folders.

## Controls and backcountry tools

The hamburger opens a sidebar. Lists scroll by dragging (Settings > General >
Scrolling lists; turn it off to get Prev/Next buttons instead). Every list
and Settings page uses larger rows, and glove mode enlarges them further.

**Getting home:** tap the grey bar at the bottom centre of any screen, or press
the BOOT button (GPIO0). Both always go to the home screen.

**Top bar:** the clock, then a spinning circle while a slow task runs (a download,
search, chat reply or Wi-Fi join), then the satellite icon (green with a fix, red
without one, absent when no GPS receiver talks to the board), then Wi-Fi, then the
battery. **Settings > Autostart** opens Maps (last position), Driving, Weather or
Workout once the device has started, for cars and bikes. **Settings > Help** has eight
topics of common problems with expandable answers. Search,
zoom and the arrow-shaped Locate control remain on the map. **Settings >
Emergency** shows large coordinates.

On first boot, when flash has no saved setup, the device asks nine questions:
units, theme, clock format (12- or 24-hour), time zone, daylight saving time,
GPS TX pin confirmation, camera warnings, keyboard layout, and glove mode. Each answer applies
at once. Skip setup keeps the current values. Setup does not run again after
either path; every answer stays editable in Settings. The GPS pin itself is
set in GPS settings, not in setup.

Settings → Wi-Fi turns Wi-Fi on or off, lists nearby networks with their signal
and lock state, and joins one. Open networks join at once; secured networks ask
for a password on the keyboard. Joined networks are remembered, up to four, and
their passwords are stored in flash. Wi-Fi is off at boot unless "On at boot" is
set. While connected, a Wi-Fi icon with 1–3 bars sits in the top bar.

**Download maps** (Maps menu, or Settings > Apps > Maps, needs Wi-Fi) fetches OpenStreetMap data and
builds map tiles on the SD card: the area nearby, a searched city (tap grid squares), or a named trail
or park. Tiles are saved block by block, nearest first, so a stopped download keeps what it finished
and can be resumed. See [tools/MAP_DOWNLOADS.md](tools/MAP_DOWNLOADS.md).

Drag the map to browse, double-tap to zoom at the tapped location, and hold on a
map location to save a pin without a GPS fix. The Locate arrow is filled while
following GPS and outlined while browsing; pressing it recenters and restores
a useful local zoom. Search offers outdoor-category shortcuts, space/number
entry, paged results, and nearest-first matches around GPS or the map center.
Glove mode also provides a paged keyboard with larger keys.

- **Mark / waypoints:** save Camp, Trailhead, Water, Vehicle, Hazard, or a custom
  label. Choose Set home here to persist the return location. Saved waypoints
  can be selected as destinations. GPS Mark requires a fresh fix and SD card;
  holding a map location saves the selected map coordinate instead.
- **New hike (archive track):** archives current.csv without deleting it, starts
  a new recording, and saves the current GPS position as home.
- **GPX:** put the planned hike at /routes/active.gpx, then choose Follow GPX route.
  Shows the line, remaining source distance, and perpendicular distance to the
  nearest route segment. OFF ROUTE appears after exceeding 50 m for 5 seconds;
  thresholds are configurable. This is a visual alert.
- **Breadcrumbs / Backtrack:** accepted GPS points automatically append to SD.
  Backtrack follows targets in reverse recording order and pauses recording.
  Recording stays paused after arrival or stopping Backtrack. New hike or
  explicitly enabling recording resumes it; resumed recordings mark a gap.
  A jump over 100 m between logged points is also marked as a gap.
  Reloading a saved trail preserves it for Backtrack, but a subsequent append
  starts a new segment: movement while switched off was not recorded. A gap of
  30 seconds between trusted GPS fixes also breaks the next recorded segment,
  even if the recovered position is nearby (CONFIG_TRACK_MAX_FIX_GAP_MS).
  Shorter dropouts do not automatically split the trail; lines between recorded
  samples are not proof of the exact path traveled. Gap distance/altitude changes
  are excluded from recorded distance and ascent/descent totals.
  Startup pauses recording when a saved trail exists so its continuous path
  remains usable for Backtrack. Enable recording explicitly in Settings to
  resume with a break, or use New hike to archive it and start a fresh trail.
  The display cache preserves the start and newest points as it thins older
  ones, but guidance reads every original SD record in reverse, keeping
  switchbacks intact. On a trail with gaps, Backtrack follows only the latest
  continuous segment (at least two points). Remaining distance is to that
  segment's boundary, labeled “to gap,” not to the hike's original start. It
  stops with a warning at the gap and never jumps to the older segment. The
  older trail remains visible but is not highlighted as active guidance.
  New records have checksums; interrupted tails are preserved in a backup and
  recovered only to the last complete record. Home, waypoint, weather
  and bookmark writes use staged files and recovery backups instead of
  overwriting their only copy.
  SD read failures stop parsing and reject partial lists/routes. A failed track
  read is not treated as an interrupted tail: recording/backtrack require a full
  successful reload, and existing track bytes remain untouched.
  After correcting the card problem, enabling recording in Settings reloads
  the complete saved track before resuming with a gap. Stop active Backtrack
  first. Restarting also reloads saved track data.
- **Elevation / profile:** current terrain altitude from SRTM when available,
  otherwise fresh GPS altitude; recorded ascent/descent; contour interval if
  supplied; and the GPX elevation profile. GPX `<ele>` supplies route elevations,
  or the profile samples the supplied terrain grid. Elevation changes below
  the configured 5 m threshold are ignored for ascent/descent.
  The supplied Oakland map now includes 20 m terrain contours. Close zoom labels
  every 100 m index contour in your selected units. The 20 m interval is spacing
  between drawn elevation levels, not a claim of 20 m survey accuracy.
- **Coordinates:** WGS84 latitude/longitude, UTM and MGRS (UTM coverage 80°S–84°N).
  Export writes /waypoints/coordinates.txt and prints to USB Serial Monitor at
  115200 baud. A standalone mapper has no desktop clipboard. Stale coordinates
  and map-center coordinates are clearly labeled.
- **Compass:** optional calibrated HMC5883L/QMC5883L heading when stationary;
  GPS course when moving at least 3 km/h. The compass displays a north-up
  heading arrow. A stationary heading is unavailable without a working,
  calibrated sensor. The Calibrate compass screen captures a complete level
  rotation and saves calibration in device settings. Heading compensates for
  landscape/portrait changes relative to the calibration orientation.
- **Emergency (in Settings):** large coordinates, battery, fix age, and saved-home
  distance and arrow. With a valid heading the arrow is relative to the device;
  otherwise it is explicitly north-up. A stale fix is labeled. It provides
  on-device information and does not transmit a distress message.
- **GPS / battery:** satellites used, HDOP, fix age, voltage and coarse percentage,
  USB presence and charge status when the required sensing inputs are wired.
  HDOP measures dilution of precision; it is not measured accuracy in metres.
  The dot's fixed-size halo is decorative, not a claimed accuracy circle.
  Satellite count and HDOP expire when their source fields stop arriving.
  Implausible jumps show GPS CHECK and pause live guidance and location saving.
  A stable distant cluster needs three spaced fixes before acceptance; recovery
  marks a breadcrumb gap rather than drawing a false connecting trail. Fix age
  refers to the last accepted position. Speed/course/altitude are cached with that
  position and expire independently, so parsing new bytes during drawing cannot
  leak a rejected position's telemetry into navigation. These configurable checks
  reduce isolated spikes, but cannot establish that a consistently wrong fix is
  accurate. Keep an independent navigation reference.
- **Camera data download:** (Settings > Apps > Maps > Camera data download, needs Wi-Fi) adds
  ALPR cameras mapped in OpenStreetMap near the map position (25, 50 or 100 km) to the SD
  camera tiles, then rebuilds the camera health index. It only adds cameras and never removes
  any. The request goes to the public Overpass API and carries only the search rectangle.
- **Search Online:** in Maps > Search, a "Search Online" button appears while Wi-Fi is joined.
  It looks up places, streets, addresses and points of interest by name through OpenStreetMap
  Nominatim; tapping a result previews it on the map like an offline result.
- **Calculator:** (Other > Calculator, works offline) Basic, Sci and Graph tabs. Basic has the
  usual keys plus Ans, square root, square and reciprocal. Sci adds trig and inverse trig,
  hyperbolic, ln, log, exp, powers, roots, factorial, percent, pi, e and a Deg/Rad switch, with
  implicit multiplication (2pi, 3(4+1)). Graph takes two functions of x (y1, y2); Plot opens the
  graph: drag to pan, - / + to zoom, Fit to scale to the curves, tap to trace x and y.
- **Trails:** (main launcher, green tile, nature colours) Saved trails plus named trails read from the
  map on the card around you. Search sits at the top. Favorites come first, then trails within 10 km, then
  the rest. Every row has the activity icon (hike, bike, ski or row), the name and length, a blue workout
  button and a green go button (enter icon). Go opens a light map: your dot follows you, drag to pan (that
  stops following), + and - zoom, and the arrow button turns following off and on. Workout opens the
  Workout app with the trail already chosen: pick hike, bike, ski or row, then the goal, and go; the live
  trail view draws the trail in green. Tap a row for rename, favorite, activity, view, workout, save (map
  trails) and delete. Starting a hike, bike, ski or row workout within 150 m of a saved trail offers to
  follow it. Record a new one from the Maps menu: **New trail (record)**, then tap the red bar to stop.
  Files: `/trails/index.csv` and `/trails/t<id>.csv`; old `/tracks/hike_*.csv` archives are imported once.
  Folders: the "+" next to Search makes a folder (up to 8). Tap a folder to open or close it, "..." renames, favorites or
  deletes it (its trails go back to the main list). In a trail's page, Folder moves it through None, your folders and Roads.
  Map trails with street names (Main Street, Oak Rd and so on) sit in the Roads folder at the bottom; Settings > Apps > Trails
  > Hide roads removes them from the list.
  Recording is not kept if the board restarts while it runs.
- **Workout:** (main launcher, works offline; the SD card is needed to save) Opening it goes straight
  to the workout list (icons for Run, Walk, Hike, Bike, Weight lift, Row, Swim, Elliptical, HIIT, Yoga,
  Stretching, Ski, Other; a route icon marks the ones that can record GPS). **Choose for me** picks a
  random no-equipment workout (run, walk, hike, HIIT, yoga, stretching) for 5, 15, 30, 45 or 60 minutes,
  with a pace choice for run, walk and hike; Shuffle re-rolls. Weight lift asks for a muscle group (legs,
  abs, chest, back, shoulders, other, or skip). Workouts that cover no distance offer only a Time goal or
  none; the rest also offer distance in mi/km. Pacing is a pace, a speed (bike, ski) or a 500 m split
  (row, with 2 km and 5 km estimates; with GPS off the distance is estimated from the target split).
  Live tracking has Pause, End and Lap / Add Set. For run, hike, bike, ski and row, swipe sideways between
  the stats and the **Trail view** (a heading-up map from the offline map pack with the street or trail
  name at top left, side streets and the path behind you; rowing shows **Water view** and the water's
  name). Cancel on the list opens the menu: Settings, Repeat last, then previous workouts five at a time
  with a More button (history is read from the SD card only once, then on More). Paused and the end Summary
  show time, distance, pace, elevation, calories, splits and the route; Save, Resume or Discard. A workout
  interrupted by a reboot can be resumed. Files live in `/workouts/`. Visual notices only (no sound).
- **Bike:** choosing Bike in the Workout app opens the Bike app (`BikeUI.h`; ES3C35P only, other boards keep
  the Bike workout). **Find nearby trails** lists named trails within half a mile from the map on the card and
  from the Trails app; **Search trails** looks by name, nearest first, up to 25 miles out. Each trail shows its
  length, climb and a difficulty (Easy, Moderate, Intermediate, Technical) worked out from the elevation files;
  without one there is no climb and no rating. The map packs do not say whether bikes are allowed on a trail.
  Tap a trail to start riding it, or use **Free Ride**. The ride map turns with you or stays north up, and the
  tab above the speed opens time, climb and grade. Rides are saved in `/bike/` and continue after a restart.
  Settings has low power mode, the default map orientation and the screen brightness.
- **Assistant math keyboard:** the Assistant's message bar has a Math button. It opens the scientific
  keypad: Abc switches to the regular keyboard (with what you typed), Ask AI sends "Explain step by
  step: ..." to the assistant, and Note adds the device's own answer to the conversation.
- **Assistant:** (Other > Assistant, needs Wi-Fi) a plain chat. By default it uses the free
  Pollinations service with no account (about one reply per 45 seconds, short chats). Setup
  can point it at any OpenAI-compatible server instead (Ollama, LM Studio, a hosted API). Your
  messages are sent to that service, so do not share private information. The Mic button
  records up to 8 seconds with the board's microphone: with your own server that has speech
  to text (`/audio/transcriptions`, such as a Whisper server) it becomes a message; otherwise
  the recording is saved to `/voice` on the SD card as a voice note.
- **Weather:** (Other > Weather, needs Wi-Fi to download) an iOS-style city list and
  forecast page. Cards show a sky tint, icon, temperature and H/L. The forecast page has
  hourly and 14-day views and ten detail tiles: feels like, humidity, wind, precipitation,
  pressure, visibility, UV, cloud cover, dew point and sun times. Drag to scroll. Up to six
  cities (My location plus searched cities) are stored in `/weather` on the SD card. Data
  comes from Open-Meteo, with MET Norway as a fallback. The earlier sunrise/sunset page
  and weather note are under Daylight / note on the forecast page.
- **Daylight:** offline sunrise/sunset from GPS date and coordinates.
  Both GPS date and time must be fresh and calendar-valid; GGA-only updates
  cannot indefinitely reuse an old RMC date. Unavailable dates show a waiting
  message rather than a potentially wrong turnaround-time estimate.
  Local time uses the configured UTC offset: Oakland UTC-7 during daylight time,
  UTC-8 during standard time. Change Local time in Settings; DST is not automatic.
  Weather is a saved text note, editable on the screen or via /notes/weather.txt,
  rather than an online forecast.
- **Map bookmarks:** name saved map centers/zoom levels (Home, Yosemite, etc.).
  The screen retains the latest 12 bookmarks; the SD file keeps the saved list.
- **Themes:** Light, Night, or Red in Settings. Backlight dimming requires a
  correctly wired optional backlight control; with LED disconnected it stays on.
- **Low power / glove controls:** dimmed backlight, larger movement gate and
  slower detail updates; glove mode enlarges map controls and paged rows.
  Stationary GPS drift and small speed changes do not redraw the map. On this
  capacitive module, large controls do not make ordinary insulating gloves work;
  use capacitive-compatible gloves or optional physical controls.
  Map reads/fills, search scans, GPX loading/guidance, terrain samples and track
  recovery cooperatively drain GPS serial data during long operations. This
  parses received bytes only; position acceptance and SD track logging stay in
  the main loop, preventing mid-render view changes or reentrant SD access.
- **Terrain hazards:** uses supplied cliff, avalanche, landslide, steep-slope,
  burn-area and ford geometry. Private non-road areas/boundaries use the boundary
  layer. Coverage is entirely dependent on map sources; the app does not infer
  absent hazards from ordinary OSM roads.

Live tracks remain complete on SD. GPX loading builds a checksummed, spatially
blocked SD index of every original point: route drawing and off-route/remaining
distance use the full geometry, including switchbacks and seams between blocks.
The 384-point RAM cache is only for the small elevation-profile display. The
default source limit is 200,000 points, configurable in config.h. Index generation
must finish successfully before guidance starts; unreadable/corrupt data disables
guidance with a reload message. Index files are derived, not replacements for
your GPX. Supplied GPX ascent/descent use the original source points. Waypoint
display supports 64 saved locations. No turn-by-turn road routing is generated.

## Extra data and optional wiring

### Terrain elevation and contours

Copy uncompressed SRTM .hgt grids to /elevation. The reader accepts 1201×1201
(SRTM3) or 3601×3601 (SRTM1) signed big-endian grids and rejects void pixels.
The filename identifies the southwest integer-degree corner: Oakland normally
uses N37W123.hgt. HGT provides terrain altitude, not the elevation of a bridge
deck or building. Without these grids GPS altitude remains available.

OSM alone does not provide a full terrain grid or continuous contours. Import
actual contour lines as GeoJSON map_type=contour and use --contour-interval 10
only when the source really contains 10 m contours. metadata.cfg records the
interval; zero means not supplied. External hazard sources can use map_type=hazard.

The original Oakland GeoJSON includes lakes and park areas, but no contour
geometry, elevation grid, or coastal ocean polygon for San Francisco Bay. Two
SRTM3 terrain grids are now supplied separately in sdcard/elevation, retrieved
from the [ArduPilot terrain mirror](https://terrain.ardupilot.org/SRTM3/North_America/).
20 m contour geometry is now generated from those grids and included in the
supplied MPK2 packs. The bay polygon still requires additional source data;
blank geography is not inferred. SRTM3 is a roughly 90 m spatial grid: these
interpolated contours cannot resolve small cliffs, crossings, or avalanche
hazards and are not a surveyed topographic map. To fetch the same grids on another computer:

~~~bat
py tools\fetch_elevation.py N37W123 N37W122
~~~

To generate contours for another region or interval, see tools/MAP_GENERATION.md.
The provided examples/oakland-contours.geojson is converter input, not an SD-card
runtime file. The firmware uses the converted MPK2 contours.

### Compass

Use a 3.3 V-compatible HMC5883L or QMC5883L on exposed, unused I2C pins and GND.
Set CONFIG_COMPASS_SDA_PIN and CONFIG_COMPASS_SCL_PIN; defaults -1 disable it.
Keep the sensor level and away from speakers, battery wiring and steel. Set
magnetic declination for your region, then use Compass → Calibrate compass and
rotate the mounted device a complete circle while keeping it level. Save becomes
available after enough fresh samples, field span, and all directional sectors
are captured. Cancel retains the previous calibration. The saved calibration
survives restarts; manual offsets/scales in config.h are used as defaults when
CONFIG_COMPASS_CALIBRATED=1 and no saved calibration exists. The driver uses the
second ESP32 I2C controller.
This is a level-mounted magnetometer; there is no IMU tilt compensation.

Calibration uses xCorrected=(xRaw-offsetX)*scaleX, likewise Y. Obtain offsets
from (maximum+minimum)/2 during a full level rotation; scale axes to comparable
half-ranges. Heading adds CONFIG_COMPASS_DECLINATION_DEG. Verify cardinal
directions before relying on it.

### Power sensing and optional physical buttons

The DevKit has no built-in Li-ion charger or battery divider. Battery sensing
starts disabled (-1), so a floating ADC cannot invent a percentage. To enable
it, wire battery positive → 100 kΩ → GPIO34 → 100 kΩ → GND and set
CONFIG_BATTERY_ADC_PIN=34 and divider ratio=2.0. Never feed raw battery voltage
directly into GPIO34. A suitable protected battery supply/charger and regulated
5 V power for the module are separate hardware, not provided by firmware.
A battery-voltage reading alone cannot reliably distinguish USB from battery.

For optional USB sensing: USB VBUS 5 V → 100 kΩ → GPIO35 → 100 kΩ → GND,
then set CONFIG_USB_POWER_DETECT_PIN=35. Never connect 5 V directly to a GPIO.
Only use the USB rail for sensing, not a battery-powered rail on another revision.
USB presence displays USB instead of a battery percentage.

Charging status requires a separate correctly conditioned charger-status input
and CONFIG_CHARGE_DETECT_PIN. Leave -1 when absent; the screen reports that sensing
is not wired. USB connected does not automatically mean charging. Battery
percentage is a voltage-based estimate, not a fuel gauge.

CONFIG_LOCATE_BUTTON_PIN and CONFIG_BACK_BUTTON_PIN enable optional switches to
GND. Choose unused GPIOs with internal pull-ups; input-only GPIO34–39 need an
external pull-up. All optional pin assignments start disabled.

## Verification

The converter's regressions check long-line termination, polygon holes/interior
tiles, tile-edge clipping, header counts, output limits, and preserving old maps
on interrupted conversion. All regenerated Oakland packs and complete polygon
groups were validated. Executable host tests cover the actual navigation,
coordinate/daylight/elevation/compass, map-reader and rasterization code, including
simulated short writes and failed SD renames.
Run the executable host checks on Windows with Visual Studio C++ build tools
and TinyGPSPlus installed in Documents/Arduino/libraries. GPS integration checks
compile the actual installed NMEA parser rather than a substitute:

~~~powershell
& .\tools\run_host_tests.ps1
~~~

No test executables or prebuilt firmware are kept in the project; test builds
are temporary. The supplied real terrain files are also sampled by the tests.
The Arduino sketch is compiled against ESP32 Arduino 3.3.11 with the ST7796
display setup. Sensor, SD-card and touchscreen operation still need device testing.
Use tools/DEVICE_TEST_CHECKLIST.md for the physical-device and short-hike gates;
software tests alone do not establish a Garmin replacement.
See [the readiness audit](tools/READINESS.md) for the requirement-by-requirement
state, missing device evidence and remaining hardware/data/backend work. Saved
GPS timestamps use the validated navigation clock; zero indicates unavailable
time (and also midnight), rather than reusing a stale receiver clock. These
legacy numeric timestamps do not contain a timezone or a full calendar date.

The converter emits MPK2: bounded records with up to 96 E6-coordinate points,
a 47-byte name, explicit geometry kinds, and polygon shell/hole grouping.
Water/parks/buildings fill using a 19.2 KB crossing buffer, streamed from SD;
no full-color framebuffer or PSRAM is required. The reader also supports legacy
MPK1 outlines. See tools/MAP_PACK_FORMAT.md for the exact format.
