# Offline Map Navigator — ESP32 DevKit + Hosyond 3.5″ capacitive IPS

Arduino IDE firmware for a standard ESP32-WROOM DevKit with the Hosyond / LCDWIKI
MSP3526 3.5-inch 320×480 ST7796U IPS module and FT6336U capacitive touch.
Display and module microSD slot share SPI; touch uses I2C. This module does not
contain an ESP32. The cracked 4-inch CYD is no longer the default hardware target.
Every firmware .cpp and .h stays beside OfflineMapNavigator.ino.

## Upload through Arduino IDE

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

The hamburger opens a paged sidebar. Prev/Next moves through items. Every list
and Settings page uses larger rows, and glove mode enlarges them further. Search,
zoom and the arrow-shaped Locate control remain on the map. The SOS button opens
the emergency screen directly.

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
- **Emergency / home:** large coordinates, battery, fix age, and saved-home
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
- **Daylight / weather:** offline sunrise/sunset from GPS date and coordinates.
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
