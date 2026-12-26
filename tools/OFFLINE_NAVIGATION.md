# Phone-style launcher and offline navigation

Open `arduino/OfflineMapNavigator/OfflineMapNavigator.ino` in Arduino IDE. All
firmware sources remain beside the sketch; board/library settings are unchanged
from the working ES3C35P version. This update does not flash the board for you.

## What changed

The device opens a local-app launcher, two columns by three rows, six apps per
page. Page 1: Maps, Waypoints, Compass, GPS/Power, Daylight, Settings. Page 2:
Routes, Bookmarks, Emergency, Elevation, Device, Meshtastic. The radio app is a
UART client for the approved compact second MCU running Meshtastic. Connection
requires explicit Connect and PROTO-setup confirmation; there is no automatic
radio connection at boot. See [radio integration status](MESH_INTEGRATION.md).
Calls/SMS/cellular service are not implemented. Compatible extra hardware would
be needed for cellular or LoRa functions; this board alone is not a phone modem.

Use **Maps → hamburger → Home screen**, or tap the bottom home indicator, to
return to the launcher. Going Home leaves an explicitly started navigation
session running. **End**, the destination's red X, or double-tapping the map
stops guidance and immediately mutes queued voice. Selecting a different search
result or waypoint also ends the old navigation and opens a silent preview.

Orientation, theme, fixed UTC region, power, gloves, GPS receiver controls and
voice controls live in the Settings app. Map quality, units, track recording,
layers and legend remain in Maps. Existing saved preferences are retained.

## Storage and loading

```text
SD root/
  maps/                  existing MPK artwork, unchanged
  search/                existing feature-name index
  routing/
    driving.rng          separate original-OSM passenger-car road graph
    walking.rng          separate walking road/path graph
    driving.json         converter report, for your computer
    walking.json
  audio/                 supplied 16 kHz mono, 16-bit PCM WAV clips
  routes/active.gpx       optional imported GPX route
```

At boot, **no RNG routing pack or GPX route is loaded**. Maps cache the saved
last GPS area (or the configured Oakland default before the first saved fix):
the center tile and at most two neighboring tiles, within the existing 2 MiB
map cache. After the first accepted live GPS fix, the same small warmup runs
around the actual position. Later visible tiles load as needed; close-zoom idle
prefetch remains bounded by the LRU. No entire map collection is preloaded.

Only pressing the final **Navigate** button opens a routing pack. SD reads,
validation and search initialization now run incrementally, followed by bounded
path-search steps. The loading screen identifies the current stage and shows
approximate loading progress (not a time estimate). Cancel/Back frees the partial
graph and closes its file; Home leaves the requested calculation running.
Normal touch/GPS processing runs between batches. File open, allocation and an
individual SD read remain synchronous; a faulty/slow card can still delay them.
Actual on-board responsiveness/load latency still needs measurement.
The road graph and search workspace are
freed after a route is found. Only the chosen route geometry, bounded label table
and maneuvers remain. **End**
releases those too. Device shows whether a road graph is currently loaded.
Map/Search/waypoint previews never open the routing packs or speak instructions.

### Incremental-load bench checks (still required)

The exact loading-progress revision passes the ES3C35P Arduino build (708,055
program bytes, 108,348 static RAM bytes), superseding an earlier approval-service
interruption. Verify your board/settings before upload; no upload was performed here.

With each real Driving/Walking pack, request Navigate, then cancel while reading
SD and while checking nodes/roads/turns. Return via Back and confirm the partial
route disappears, no voice plays, and a fresh request still calculates normally.
Go Home during loading: launcher touch should work and the requested route may
finish in the background. End it and confirm voice stops and map-cache loading
resumes. Check GPS fix age during loading; repeat with the XIAO source once its
physical UART link is verified. Record actual touch delay and loading time on
your SD card. Do not infer road readiness from the desktop reference routes.

## Prepare a new routing download

The supplied [Oakland starter pack](../sdcard/routing/README.md) can be used first.
It covers only the query's small Oakland region and its source snapshot is
July 24, 2026. It is not a current closure/access feed or complete city download.

The existing GeoJSON/MPK map artwork cannot safely supply connectivity, one-way
streets or turn restrictions. Use original **OpenStreetMap data**, including
restriction relations, for this separate download. Your regular maps do not
need regeneration.

1. Open [Overpass Turbo](https://overpass-turbo.eu/).
2. Paste the contents of `tools/OAKLAND_ROUTING.overpassql` and Run. Its starter
   bounds cover part of Oakland, not all of the city or the Bay Area. Change the
   bounds for your desired region. Include margin around both endpoints so a
   connecting route does not need roads beyond the download boundary.
3. Choose **Export → raw data** and save the OSM XML as `oakland-routing.osm`
   in Downloads. Do **not** choose GeoJSON. A direct original `.osm.bz2` export
   also works. `.osm.pbf` needs the optional `py -m pip install osmium` package.
4. In Command Prompt, from this project folder, run:

   ```bat
   py tools\osm_to_routing.py "%USERPROFILE%\Downloads\oakland-routing.osm" sdcard
   ```

   In PowerShell, use:

   ```powershell
   py tools/osm_to_routing.py "$env:USERPROFILE/Downloads/oakland-routing.osm" sdcard
   ```

5. Copy the resulting `sdcard/routing` folder onto the SD card root, alongside
   your existing `maps` and `search` folders. Copy `sdcard/audio` too.

The converter writes one pack per travel mode, reports size/memory, and refuses
an oversized region rather than silently dropping roads to make it fit. Default
graph, search and peak route-geometry memory is capped at **6 MiB**. Before
loading, firmware disables/releases the 2 MiB map-data cache; map drawing can
still read SD directly. It restores that cache after success, failure or Cancel.
Every route allocation must also leave **1 MiB of currently free PSRAM** for
UI/other work; fragmentation or other allocations can still prevent loading.
Source nodes are staged in a temporary SQLite database rather than all
kept as Python objects. Road/reference retention also has a source-size guard.
Start with a neighborhood/city-sized extract, not an entire state/country.
Reports include source SHA-256, source snapshot when available, bounds and peak
memory. Partial/error Overpass XML is rejected rather than published as a pack.
If only Walking is too large, make a smaller export or generate only Driving:

```bat
py tools\osm_to_routing.py "%USERPROFILE%\Downloads\oakland-routing.osm" sdcard --profile driving
```

Both endpoints and a connected route must be in **the same regional pack**.
This version uses `driving.rng` and `walking.rng`, not a multi-region routing
catalog. Installing a new region replaces that mode's routing region only;
existing drawing map packs are unchanged. Keep older regional RNG files backed
up on your computer if you want to swap them later.

## Start navigating

1. Obtain a fresh GPS fix. Search for a feature or open a saved waypoint.
2. Select it: this is a **silent preview**, not an active navigation session.
3. Tap **Navigate**, choose Driving or Walking, then tap **Navigate** again.
4. The highlighted route appears with a maneuver banner, distance to the next
   maneuver, remaining route distance, and a rough travel-time estimate.
5. **End** stops instructions. To recalculate, stop safely, End, then Navigate
   again from the current GPS fix. Automatic rerouting is not implemented.

For an imported planned hike, open **Routes** (or Maps → GPX navigation), choose
**Follow /routes/active.gpx**, then **Navigate**. GPX guidance uses the original
source points, not the thinned display cache; it has remaining-distance and
off-route guidance, **not** generated road-junction turn commands. Likewise,
choose Breadcrumb backtrack and press Navigate to start original-track return
guidance. Those modes do not load a road graph.

## Voice clips and speaker

Eleven generated English voice clips are included in `sdcard/audio` (about
1 MiB altogether). They play from SD through the board's ES8311 codec and
amplifier. Touch and codec share the existing I²C bus; the audio DMA task never
accesses SD or touch, avoiding concurrent filesystem/bus operations. The
amplifier remains muted while idle. No online voice service or text-to-speech
library is needed on the ESP32. The microphone is only used by Other > Assistant, when you press Mic.

Enable **Settings → Spoken navigation** and choose **Voice volume**. Clips
play only in an explicitly started road-navigation session, with fresh GPS.
Early clips say “in a short distance”; near-turn clips say “turn left/right.”
Cue stages are deduplicated, and off-route audio is latched until the route is
rejoined. A stale/rejected GPS fix pauses instructions and mutes playback.
Missing/invalid clips leave visual guidance running with a notice.

To regenerate clips with your installed offline Windows voice:

```bat
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools\make_voice_prompts.ps1
```

Existing clips are preserved. To use your own recordings, supply WAV files
with the same names, **PCM format 1, mono, 16,000 Hz, 16-bit**, at most 192,000
audio-data bytes (six seconds) each. No MP3/float/stereo WAV support is claimed.

## Limits and field checks

This is a first, bounded offline routing implementation, not a certified road
navigation product. Routes minimize distance, not travel time. The estimate
uses a nominal 40 km/h Driving or 4.5 km/h Walking; it does not know traffic,
signals, slopes, stops or legal speeds. There is no live closure, lane,
speed-limit, toll avoidance, address geocoding or numbered-roundabout-exit
guidance. Search uses the existing named map features.

Roads connect only at shared OSM node IDs, never at visually crossing geometry.
Driving respects mapped direction and passenger-car access; walking has its own
access/direction rules. Via-node `no_*` and `only_*` restrictions are expanded
into forbidden incoming/outgoing edge pairs. Conditional restrictions, via-way
restrictions and other unsupported maneuvers conservatively close their approach
ways. Restricted/private/destination-only ways, unknown vehicle-clearance limits,
unknown barriers and all immediate driving U-turns are excluded. This can produce
detours or “no route,” including at dead ends. Source data can still be wrong or
incomplete, and jurisdiction-specific rules cannot be inferred from missing tags.

Endpoints snap to nearby **existing graph nodes**, not an arbitrary point on a
road segment: within 100 m Driving / 200 m Walking. No off-road connector is
presented as a legal drivable route. “Route ends” refers to the mapped endpoint;
the destination pin may still be some distance away. A destination more than
30 m from the snapped endpoint is labeled as nearby, not “arrived.” Use the map
and signs for the final approach. Only the selected regional graph is searched;
an absent connection can mean missing coverage, not an impassable real road.

Before relying on this update, test a short familiar route while stationary or
with a passenger operating the controls: confirm displayed colors, touch/Home,
speaker volume, cancel/end silence, GPS loss/recovery, route sides at divided
roads, and off-route behavior. Never operate it while driving. Host tests and a
successful Arduino compile do not verify the physical speaker or route safety.

Primary references: [OSM turn restrictions](https://wiki.openstreetmap.org/wiki/Relation:restriction),
[conditional restrictions](https://wiki.openstreetmap.org/wiki/Conditional_restrictions),
[LCDWIKI board pin allocation](https://www.lcdwiki.com/3.5inch_ESP32-S3_Display),
[Espressif ES8311 driver](https://github.com/espressif/esp-adf/blob/release/v2.x/components/esp_codec_dev/device/es8311/es8311.c).

OSM-derived routing data: © OpenStreetMap contributors, licensed under
[ODbL 1.0](https://www.openstreetmap.org/copyright). Retain the generated reports
and attribution when redistributing data packs.
