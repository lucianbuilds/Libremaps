# Generate SD maps

Use Python 3.10 or newer. The converter needs no installed Python packages and
processes GeoJSON features one at a time. Search entries are sorted/deduplicated
in a temporary on-disk database; each source feature gets at most one entry.

The **base-only** 43,212,387-byte Oakland export was checked with this converter: 59,768 input
features became 231 MPK2 map packs totaling 1,972,480 bytes and an 873,621-byte
search file using 2 km tiles (2.71 MiB together). Conversion took about 19 seconds
with a measured peak working set of 19.6 MiB. The largest individual pack was
131,426 bytes. Validation reconstructed all 417 source water/park/building
polygon components from the packs and confirmed their E6 shells and holes were
preserved. 17,414 unhelpful traffic/control features were omitted.

The current supplied map also includes generated **20 m SRTM contours**:
313 packs / 57,565 records, maps+index+search 3.62 MiB, largest pack 134,994 bytes.
With the two terrain grids the runtime card data totals about 9.12 MiB. Extra
packs hold clipped contours on tile edges; they do not invent roads or POIs.
The 11,011-line contour GeoJSON is about 5.67 MiB as converter input, not needed
on SD. Conversion with it took about 20 seconds. Place search excludes contour
elevation labels, while roads, trails and outdoor POIs remain searchable.

From the project folder in **Command Prompt**:

```bat
py tools\geojson_to_mpk.py "%USERPROFILE%\Downloads\export-oakland.geojson" sdcard --tile-km 2 --overlay examples\oakland-contours.geojson
```

In **PowerShell**, the input path syntax is different:

```powershell
py tools\geojson_to_mpk.py "$env:USERPROFILE\Downloads\export-oakland.geojson" sdcard --tile-km 2 --overlay examples\oakland-contours.geojson
```

Copy the completed `sdcard/maps` and `sdcard/search` folders to the card, replacing
their old versions. Leave `tracks`, `routes`, `waypoints`, `bookmarks`, and `notes`
alone. Restart the mapper after changing its map files. A successful conversion
replaces the computer's `maps` and `search` folders as a complete generated set.
Keep other hand-maintained files outside these two generated folders.

The previous gigabyte output was caused by a loop that repeatedly wrote the
final point of any geometry longer than 96 vertices. This has been fixed; every
line or ring terminates after finite chunks of at most 96 vertices. A record
shares only one endpoint with the next record. The converter now emits MPK2;
update the sketch at the same time as the maps. Old MPK1 maps remain readable as
outlines. Tiles have consistent bounds within each latitude band. Crossing
lines are clipped into each affected tile. Water, park, and building polygons
retain complete shells and holes, including tiles wholly inside an area, for
correct filled backgrounds. See [the binary format](MAP_PACK_FORMAT.md).

By default, line vertices are simplified to a 2-meter tolerance, retaining line
endpoints. Polygon shells and holes retain their distinct E6 vertices to avoid
independent simplification changing topology. Use `--simplify-m 0` to keep every
distinct E6 coordinate, or `--simplify-m 5` for smaller maps. Use `--tile-km 2`
or `--tile-km 5` if a dense city tile takes too long to redraw. All settings are
shown by `py tools\geojson_to_mpk.py --help`.

Output goes to a temporary folder until the input and packs have been fully
processed. Ctrl+C, malformed input, or a limit error during conversion leaves
your existing maps in place. Folder moves at publication roll back if an error
occurs. A forced kill or power failure in the final folder-move step can leave a
`.map-convert-*` folder with `previous_maps`/`previous_search`; preserve it for
recovery rather than deleting it. Normal completed/cancelled runs clean up their
temporary files.

The converter prints progress at least every 5,000 features or between features
after 5 seconds. Defaults cap one JSON value at 16 MiB, total tiles at 4,096 and
map pack output at 256 MiB. Large or malformed exports fail clearly rather than
growing without a limit. Memory use depends chiefly on the largest single
feature, not the full export size. Geometry crossing the antimeridian should be
split in GIS software first.

Contours, elevations and hazards are only present when supplied by the source.
Pass `--contour-interval 10` only if the source really has 10-meter contours; the
value is written as `contour_interval_m` in `maps/metadata.cfg`. Generated
contour GeoJSON carries its interval and the converter detects it automatically;
conflicting intervals fail without publishing. Without that source metadata or
an explicit interval, `0` means unknown. OSM peaks tagged `ele` do not constitute an elevation grid. For
external hazard geometry, set `map_type` to `hazard`. Existing OSM cliff,
avalanche, landslide, burn-area, ford and explicit steep-slope tags are recognized;
non-road features with private access/boundary tags go to the boundary layer. Untagged unnamed
objects are omitted. Unsupported unnamed land/utility geometry is not useful
map content on this screen. Useful unnamed points such as water taps, campsites,
toilets, shelters, trailheads and stations get readable names and source-category
keywords in the search index. Traffic signals, stop signs, crossings, lamps and
railway switches are omitted instead of being misclassified as point roads.

The current Oakland export contains Lake Merritt, Lake Chabot, Lake Temescal and
regional park boundaries, but no contour geometry, elevation grid, or coastal
ocean polygon. A blue San Francisco Bay background requires additional coastline
or ocean-area data; the converter does not infer missing geography from lakes.

## Generate contours from terrain grids

The new generator uses signed big-endian 1201/3601 HGT grids, marching squares
with a saddle decider, and a disk-backed graph to join segments. It skips void
cells, clips lines to requested coverage, bounds line length, and stages the
output until complete. It refuses to overwrite an existing contour output.
Default limits are 2 million cells, 500,000 segments and 64 MiB output. Reducing
coverage or increasing the interval is preferable to raising limits blindly.
No GIS packages are required.

For a fresh region: convert your road/park GeoJSON first (without overlay), then
generate contours using that map index. Example from the project folder:

```bat
py tools\hgt_to_contours.py sdcard\elevation\N37W123.hgt sdcard\elevation\N37W122.hgt --map-index sdcard\maps\index.csv --interval 20 --output examples\my-contours.geojson
```

Alternatively specify geographic coverage with `--bounds WEST SOUTH EAST NORTH`
instead of `--map-index`, e.g. `--bounds -122.35 37.70 -122.10 37.90` for part of
Oakland. Filenames identify each grid's southwest corner; supply all grids
covering the region. Missing required grids or duplicate grids for one corner
fail explicitly rather than silently generating partial terrain coverage.
Finally rebuild the original map with the overlay:

```bat
py tools\geojson_to_mpk.py "C:\path\your-region.geojson" sdcard --tile-km 2 --overlay examples\my-contours.geojson
```

Omitting overlays regenerates the base map and removes previously generated
contours. Repeat `--overlay` to merge additional GeoJSON sources. Keep overlays
outside maps/search so replacing those folders cannot erase converter input.

SRTM3 has approximately 90 m spatial sampling (SRTM1 about 30 m); 20 m contour
spacing does not imply comparable vertical accuracy or capture small terrain
hazards. Do not use these contours to infer avalanche safety, precise cliff
positions, property access, or safe stream crossings. Keep provider attribution
from sdcard/elevation/SOURCES.txt with derived data.

Run contour and converter regressions together:

```bat
py -m unittest discover -s tools -p "test_*to*.py"
```

Run converter regressions with:

```bat
py -m unittest discover -s tools -p "test_geojson_to_mpk.py"
```
