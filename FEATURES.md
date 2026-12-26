# Libremaps: current interface and driving tools

Home contains **Maps, Driving, Waypoints, Compass, Settings, Workout, Weather,
Assistant, Calculator, Trails, Meshtastic, Bike**.
Emergency, Bookmarks, Routes, Elevation and
Device information are in Settings. Home has no GPS/offline sentence or map
copyright footer. Maps retains its OpenStreetMap attribution.

## Settings and status bar

Settings > Apps opens separate settings for Maps, Driving, Waypoints, Daylight,
and more. Compass is grouped into Maps settings. GPS / Power is a system Settings entry rather than a Home app.

The top bar reserves 24 physical pixels and shifts drawing and touch coordinates
together. It shows fresh GPS local time (using the selected fixed UTC offset),
GPS state and four quality bars, and the existing battery estimate / USB status.
Unknown time or battery is shown as unavailable. **Settings > Apps > Maps > Top
bar in Maps** hides it only while viewing Maps.

GPS states distinguish **disconnected** (no recent bytes), **data?** (bytes but no
recent valid protocol messages), **no fix** (valid messages, no trusted position),
**locked**, and **check** (rejected position). Connection freshness is five seconds.
Bars use satellite count and fresh HDOP as a quality proxy, not measured RF signal
strength: 4 bars needs at least 12 satellites / HDOP <=1.5; 3 needs 8 / <=2.5;
2 needs 5 / <=5; other known-quality locks show 1. Unknown quality shows 0 bars.

## Waypoints

Each saved waypoint has an ellipsis button. It opens Rename, Delete, Move on map,
Favorite, and Hide. Deletion needs a second tap within four seconds. Favorites
show a star and can sort first; map labels and favorite sorting are controlled
in Waypoints app settings.

Move opens Maps with a red pin. Drag the pin to reposition it; drag empty map
to pan. Save commits the new coordinate; Cancel leaves it unchanged. Moving does
not replace GPS position or silently save a drag.

Edits use `/waypoints/.state.bin`, with checksums, FAT rename recovery, and up to
128 edited/deleted/hidden identities. Existing CSV files are preserved. Identity
includes the source record ordinal so identical saved points remain independent.
Hide first archives the full waypoint to `/waypoints/.hidden.bin`, then removes
it from active lists and map markers. These are separate dot-prefixed files;
there is intentionally no unhide UI yet. Keep them with the original waypoint
CSVs when backing up the card; manually changing/reordering those CSVs can break
identity matching. Up to 64 active waypoints remain visible at once.

## Search

Search infers a category from the leading whole word, case insensitively. Examples:
Lake/Pond/Reservoir/Water, River/Creek, Park/Forest, Trail/Path, Mount/Summit/Peak,
Road/Street/Highway, Railway/Station, Building/School/Library, Cliff/Hazard,
Camp/Parking/Shelter/Restaurant/Hotel, Contour, and Boundary. A proper name such as
Lakewood is not mistaken for the category Lake.

The inferred category is searched first, with its geographic shards ordered by
distance from the fresh GPS position (or map center when GPS is unavailable).
The remaining categories are then searched from nearby shards outward. Exact
names rank ahead of partial names within the category, followed by distance.
For `Lake Temescal`, water names can match `Temescal` even when their saved name
does not include the word Lake. Other categories still search the full query.

Search continues through **all indexed map features on the card**, even after
the 64-result display fills. It does not search arbitrary audio, track, or text
files. Each shard has a CRC, and the full original CSV is checked before search
is marked complete. Read errors or stale/corrupt index pairs clear partial results.
The UI shows category, phase, and progress; partial results remain provisional.

Copy the supplied updated **entire `search` folder** onto the card. The added
`spatial.idx` and `spatial.csv` enable real nearest-tile traversal. Old cards with
only `places.csv` use the explicitly labeled legacy sequential scan with category
passes and distance-ranked results. Rebuild after any source-index update:

If your card has an expanded/custom `places.csv`, rebuild the shards against
that card instead of replacing it with the supplied Oakland index.

```powershell
py tools/build_search_tiles.py --sd-root X:\
```

The GeoJSON map converter now generates these files automatically when publishing
a new map/search pack. The directory uses 0.01-degree cells (roughly 1 km in
latitude) and supports up to 32,768 geographic/category shards, allocated in
PSRAM when available; records stay streamed from SD. Large-directory sorting
also yields to GPS parsing.

## Ten driving additions

Driving now cycles through **Speed, Cameras, Trip, Radar, Ahead, My dash**.
Its Tools button and Settings > Apps > Driving expose the related controls.

1. **Camera radar:** heading-up while GPS course is fresh and moving, otherwise
   north-up; F means ALPR and S means speed camera. Local coverage is 1 km, with
   at most the nearest 64 supplied camera points and an overflow indication.
2. **Direction-aware alerts:** excludes distant points behind or well outside
   the forward corridor when moving with fresh course. Close points (<=50 m)
   and unknown heading retain ordinary proximity alerts. This cannot determine
   a camera's facing direction or guarantee exclusion of parallel-road cameras.
3. **Route awareness timeline:** Ahead projects locally loaded cameras onto the
   active offline road route, showing up to eight upcoming entries and moving
   ETA estimates. It checks a 40 m route corridor and the next 1.5 km of route;
   camera coverage still depends on the local 1 km database neighborhood.
4. **Dashboard editor:** choose four widgets, four-tile / hero-plus-two / single
   layouts, and favorite screens for Prev/Next. Settings survive restart. Widgets
   include speed, nearest camera, trip, peak, average, stored limit, course, profile.
5. **Driving profiles:** Manual, Auto, City, Highway, Night. Auto uses an 8-second
   75/60 km/h highway hysteresis and GPS local-clock night schedule 18:00–06:00.
   Profiles adjust following-map zoom, brightness, and camera radius (250 m;
   450 m Highway). They do not pan a manually explored map. This is a clock
   schedule rather than ambient-light sensing; local UTC offset remains manual.
6. **Trip replay/demo:** silent, separate simulation with pause, 1x/2x/4x, Stop,
   speed and radar. Replay uses recorded drives; Demo works without a GPS lock.
   It never injects fake positions into navigation, writes simulated journal
   points, or produces simulated audio. Live navigation remains independent.
7. **Driving journal:** Start / Finish in Tools records accepted GPS samples at
   up to 1 Hz, trip distance, moving time, peak speed, stopped intervals, and camera
   entries. Browse the latest 32 summaries and replay them. Traces stay in
   `/drive/trips/*.csv`; the index is `/drive/journal.bin`. Speed-integrated
   distance is an estimate. Missing GPS breaks accumulation; unfinished traces
   remain on SD but are not listed as completed drives. Replay supports up to
   24 hours per trace. Summary publication preserves earlier committed history.
8. **Camera-data health:** verifies every indexed camera tile's size, magic, and
   CRC32, plus record totals; displays source date/age when supplied and coordinate
   bounds. The provided 3,389-record pack has an unknown source date. Integrity
   and bounds do not establish current camera operation or complete coverage.
9. **Geofence reminders:** up to 32 named circular areas; add at a fresh GPS fix,
   rename, adjust radius, or delete. Two accepted inside samples trigger an entry;
   leaving by at least 50 m / 20% rearms it. GPS gaps do not rearm a reminder.
   Reminders are local, with optional SD voice clips and no transmissions.
10. **Offline speed-limit assistant:** streams explicitly supplied road segments.
    Displays Unknown for absent data, stale position, unmatched/ambiguous roads,
    or unsupported direction. It uses a 30 m corridor and heading checks; nearby
    conflicting limits within 10 m of the best match remain unknown. A sustained
    speed over the stored limit +5 km/h for three seconds produces a local warning.
    No real speed-limit dataset is fabricated or included; follow actual signs.

Driving sounds controls camera, geofence, and speed-limit speech separately from
route speech. All use the existing shared volume. Route speech gets first access
to an idle speaker, then camera advisories, then other driving reminders.

## SD data setup

Preserve personal tracks, waypoints, `/drive/trips`, journals, and reminder files.
Copy the updated `search` folder, the two new audio clips, and
`drive/camera-health.bin` from this project's `sdcard` folder. Existing map artwork
does not need replacing. A firmware upload alone does not install SD files.
The generated `release/Libremaps-sd-update.zip` bundles the supplied search,
camera, health, and four alert-audio assets. It contains no personal waypoint,
journal, trip, or reminder files. Use its Oakland search files only with the
matching supplied map dataset; rebuild search metadata for custom maps.

Regenerate camera integrity metadata after camera updates:

```powershell
py tools/drive_data.py health --sd-root X:\
```

Only add `--source-date YYYY-MM-DD` if the actual camera source date is known.
To import explicit limits and/or named reminders into a new staging directory:

```powershell
py tools/drive_data.py pack --limits your-limits.json --geofences your-reminders.json --output new-drive-pack
```

Limits JSON is an array of records with `a` and `b` objects containing `latitude`
and `longitude`, `limit_kmph`, `name`, and optional boolean `oneway`. A one-way
segment runs from a to b. Up to 4,096 segments are supported. Reminder JSON is
an array with `latitude`, `longitude`, `radius_m` (25–10,000), and `name`.
Copy only the intended generated files from `new-drive-pack/drive` to the card;
replacing geofences.bin replaces the saved reminder list.

## Wireless and verification

Meshtastic is on the home screen. It talks to the optional XIAO radio board over one
wire (screen GPIO44 to XIAO D3 / GPIO4, plus ground) and has no effect without it. The
XIAO runs its own firmware from `xiao_gateway`, and once connected it can transmit
messages and, if sharing is on, positions. The display stops any enabled Bluetooth
controller at startup. Wi-Fi is station-only: it is off at boot, starts when the user
turns it on in Settings > Wi-Fi (or when "On at boot" is set), and shows a 1-3 bar
icon in the top bar while connected. Saved network passwords are stored in flash.

See VALIDATION.md for compile and host-test results. New display appearance,
touch interactions, SD concurrency, audio, receiver status transitions, and RF
silence still need physical verification. No new firmware was flashed as part
of implementing these features.
