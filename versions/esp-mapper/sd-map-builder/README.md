# SD Map Builder

A static web page that builds SD-card map files for the Offline Map Navigator
firmware. It fetches OpenStreetMap data from the Overpass API for a circle you
choose, converts it to MPK2 map packs, search places and metadata, and downloads
an SD package (`.zip`) you copy to a FAT32 microSD card.

The conversion is a browser port of `tools/geojson_to_mpk.py`, including the
`search/spatial.idx` and `spatial.csv` shards from `tools/build_search_tiles.py`
that the FlockMapper firmware uses for search. It produces the same bytes for the
same input (checked with SHA-256 against the Python converter).

The package also includes the 15 voice clips from `sdcard/audio` (copied to
`assets/audio`), which the firmware plays for spoken navigation and alerts. Routing
packs (`routing/`) are not built here; they need `tools/osm_to_routing.py`.

## Use it

Open `index.html` in a current browser, or publish the folder (see below). The
home screen offers two routes that build the same package:

- **Quick setup** (`#/quick`) shows one step at a time, with a short explanation
  for each. The last step checks the package against its index and offers
  install steps. The check can be skipped.
- **Advanced setup** (`#/advanced`) shows every option on one page: presets, share
  link, server options, and voice clips.

The header has a units switch (metric or imperial). Distances show in the chosen
units; settings, Overpass, and the 30 km boundary stay in kilometres internally.
Task buttons show a spinner while their task runs.

Steps in advanced setup:

1. Pick the center: click the map, type `latitude, longitude`, search a place, or use your location.
2. Set the capture radius (1–50 km). Within 30 km you get the features you check (Base is checked by default). Beyond 30 km you get one layer: Base or Trails.
3. Check the features you want in the dropdown (Trails is checked by default; **All** checks everything), then choose a detail level. **Estimate size** gives a rough size before you build.
4. Voice clips are always included. Optionally replace any clip with your own 16 kHz mono 16-bit WAV of the same name. Choose one camera option: none, **ALPR cameras from DeFlock for this area** (fetched live from Overpass), or the supplied Oakland pack.
5. Press **Build SD package**, then **Download**. Pick the card size to see what share of the card the package uses.
6. Optionally check coverage: the built package, or a card's `maps/index.csv`, against the circle. Tile outlines appear on the map.

Presets (Built in or saved in this browser) set features, radius, and detail. **Copy share link** puts the settings in the URL, including the center.

Copy the unzipped contents to the root of the microSD card (FAT32). Replacing
`maps/`, `search/` and `audio/` is safe; keep your own tracks, routes, waypoints,
bookmarks, notes and `drive/` data.

## Publish on GitHub Pages

Serve the `sd-map-builder/` folder with GitHub Pages (Settings → Pages → deploy from
a branch, folder `/sd-map-builder` if your Pages setup allows it, or copy the folder
into a `docs/` folder). The page has no build step and no server code.

## Privacy and data

- No accounts, cookies or analytics. This browser keeps the theme, saved presets, and saved Overpass responses (7 days). Clear them under Advanced, or in the browser's site data.
- The area you choose is sent only to the Overpass server you select. Place search sends the text you type to OpenStreetMap Nominatim. The map preview loads OpenStreetMap tiles.
- Map data © OpenStreetMap contributors, ODbL. The generated package includes this attribution in `README.txt`.

## Limits

- ALPR cameras are the OpenStreetMap nodes and ways tagged `surveillance:type=ALPR` inside the radius. The source date is not recorded, so `camera-health.bin` stores 0 (unknown). Camera alerts apply only where the device has tiles; see `tools/OFFLINE_NAVIGATION.md`.
- Overpass servers are shared public services. Large areas with many feature groups can time out; use a smaller radius, fewer groups, or another server from the Advanced section. The page shows elapsed seconds while a request runs, retries 429, 500, 502, 503, and 504 after 10 s and 30 s, and gives up after 200 s. **Check server** reads the server's `/status` page, which can be unavailable from a browser; then the status says so.
- The size estimate is a rough model based on one Oakland conversion; treat it as a range.
- Voice clips are the repository's bundled set. Custom clips must be 16 kHz mono 16-bit PCM WAV with one of the firmware's names; other files are skipped with a message.
- Routing packs are not built here. Use `tools/osm_to_routing.py` and the setup in `tools/OFFLINE_NAVIGATION.md`.
- Terrain (SRTM `.hgt`) grids are optional and not included. See `tools/fetch_elevation.py` in the repository.
- Generated maps are based on OpenStreetMap data and are not surveyed topographic maps.

## Files

| File | Purpose |
| --- | --- |
| `index.html` | Page layout and steps |
| `style.css` | Light and dark themes |
| `js/app.js` | UI, build pipeline, package contents |
| `js/overpass.js` | Overpass query, response to GeoJSON conversion |
| `js/mpk.js` | MPK2 pack writer (port of `tools/geojson_to_mpk.py`) |
| `js/search.js` | Search shard builder (`spatial.idx`/`spatial.csv`, FMSEAR02) |
| `js/zip.js` | Small ZIP writer for the download |
| `js/coverage.js` | Reads `maps/index.csv` and measures coverage of a circle |
| `js/cache.js` | Saved Overpass responses in IndexedDB (7 days) |
| `js/alpr.js` | ALPR points to the firmware's camera tiles, `cameras/manifest.json`, and `drive/camera-health.bin` (ports `tools/build_sd_database.py` and `tools/drive_data.py`) |

## Dependencies

- Leaflet 1.9.4, loaded from unpkg, for the map and circles. If it fails to load, typed coordinates still work.
- Browser APIs only otherwise: IndexedDB (saved responses), localStorage (theme and saved presets), Clipboard (share link), Web Crypto (cache keys).
| `assets/` | Bundled voice clips, camera alerts pack, and `manifest.json` |
