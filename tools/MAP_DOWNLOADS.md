# Wi-Fi map downloads

The board downloads OpenStreetMap data over Wi-Fi and builds its own MPK2 tiles on
the SD card. Open it from **Maps menu > Download maps** or **Settings > Apps >
Maps > Download maps (Wi-Fi)**.

## What you can download

| Choice | How the area is picked |
| --- | --- |
| Nearby area | 3, 5, 10 or 20 km around the GPS position (or the map center) |
| City or town | Search by name, then tap grid squares over the city outline |
| Trail or park | Search by name. Parks use the grid. Trails follow the line; **Wider** adds 0, 1 or 3 km |

Detail is chosen on the confirm screen:

- **Basic:** roads, rivers, water, parks.
- **Standard:** Basic plus trails, streams, peaks, springs, camp / water / toilet /
  parking / viewpoint points, rail lines, protected areas, cliffs.
- **Full:** Standard plus buildings, all amenities and tourism points, shops, private
  ways, forests.

## How a download is split up

- The area is cut into the same 2 km grid the PC converter uses (or the
  `tile_km` in `/maps/metadata.cfg`, if it is 0.5 to 5 km).
- Tiles are fetched nearest first, in blocks of up to 3 x 3 (2 x 2 for Full).
- Each block is downloaded, converted and **published before the next one starts**:
  tile files, then `/maps/index.csv`, then new names in `/search/places.csv`.
- A block that is too big or times out is retried one tile at a time. A tile that
  fails twice is left in the job for the next Resume.
- A lost connection, Pause, leaving the page or a restart keeps every finished tile.
  **Resume** on the download page continues the saved job (`/maps/dl/job.txt`).
- One job is saved at a time. Starting another replaces it.

Tiles already on the card are skipped. **Update tiles already on card** replaces
them with fresh data. Downloaded tiles have no elevation contours, so updating a
tile that had contours removes them.

## Offline search

New names are appended to `places.csv`. The nearest-first shard index
(`spatial.idx`, `spatial.csv`) is removed while a job runs and rebuilt on the board
when it ends. Without the shards, search still works and reads `places.csv` from
the start. A `places.csv` over 3 MB is left unsharded.

## Limits

- 1500 tiles per job (about 6000 km² on the 2 km grid).
- One block response up to 14 MB, 360,000 vertices.
- Public servers (overpass-api.de, a backup and two mirrors) are rate limited and
  sometimes busy. The board waits, switches server, and gives up after ten failures
  in a row.
- Pause waits for a pending server reply, up to 60 seconds.
- County and city boundary lines are not downloaded.
- Large water and park polygons are clipped per tile on the board (the PC converter
  repeats the full ring instead).

## Privacy

Searches send the typed name and a rounded (0.5 degree) search area to
nominatim.openstreetmap.org. Downloads send each block's rectangle to an Overpass
server, which reveals roughly where you want maps. No device identifier is sent.
Map data is (c) OpenStreetMap contributors, ODbL.

**Backup server:** when overpass-api.de fails, downloads also try
`maps.mail.ru`, run by VK in Russia, which then sees the download rectangles and
your IP address. Turn it off with **Backup server: maps.mail.ru** on the Download
maps page (saved across restarts; on by default).

## Code

| File | Role |
| --- | --- |
| `MapGen.h` | Streams Overpass JSON into MPK2 tiles and search rows |
| `MapDownload.h` | Job file, worker task, publishing, search shard rebuild |
| `MapDownloadUI.h` | Screens, online search, area selection, serial test commands |

## USB serial test commands (115200 baud)

```
mapdl near <km> [0|1|2] [lat lon]    start a download (detail 0 basic, 1 standard, 2 full)
mapdl city <name>                    search a city
mapdl trail <name>                   search a trail or park
mapdl pick <n>                       choose a search result
mapdl confirm                        show the confirm screen for the selection
mapdl pause | resume | discard
mapdl status
mapdl verify                         read every indexed tile with the map reader
```
