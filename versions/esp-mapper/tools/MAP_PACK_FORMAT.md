# MPK2 vector packs

Coordinates are WGS84 latitude/longitude scaled by 1,000,000 into signed 32-bit
integers. All multibyte integers are little endian. Tiles are indexed by the
existing `maps/index.csv` format. A polygon's source rings may extend outside
its advertised tile bounds; the renderer clips its fill to those bounds.

The 26-byte pack header is `struct <4sHiiiiI`:

| Field | Bytes | Value |
| --- | ---: | --- |
| Magic | 4 | `MPK2` |
| Version | 2 | `2` |
| Minimum latitude, minimum longitude | 8 | Two E6 signed coordinates |
| Maximum latitude, maximum longitude | 8 | Two E6 signed coordinates |
| Record count | 4 | Number of records, including ring/line continuation records |

Each record starts with `struct <BBBBBB` (six unsigned bytes): feature type,
minimum zoom, point count, UTF-8 name length, geometry kind, and flags. Next come
the name bytes and `pointCount` pairs of signed E6 latitude/longitude. Records
have at most 96 points and 47 name bytes. Type IDs 1–14 are unchanged from MPK1.
Geometry kinds are `0` point, `1` line, `2` polygon.

Flag bits are:

| Bit value | Meaning |
| ---: | --- |
| 1 | First record of this feature group |
| 2 | Last record of this feature group |
| 4 | First record of this polygon ring |
| 8 | Last record of this polygon ring |
| 16 | This ring is a hole; repeated on all its continuation records |

Every feature group is contiguous and has exactly one start and end. An outer
ring and all its holes belong to one polygon group. MultiPolygon components
are separate groups. Rings retain their closure and source order. A long line
or ring is split into records sharing exactly one endpoint; renderers must not
add a closing edge to each chunk. Only the complete ring has a closing edge.
Names are repeated on continuation records for straightforward streaming.

The converter preserves all distinct E6 polygon vertices instead of separately
simplifying shell and holes. It keeps full rings in every intersecting tile,
including a tile wholly inside the filled polygon. A tile wholly inside a hole
can be omitted if no polygon edge crosses it. This avoids topologically invalid
clipping of disconnected shells/holes without requiring a GIS library. Invalid
source polygons are not repaired automatically.

Water, park, and building area geometry is emitted as polygons. Administrative
boundaries and hazard polygon outlines are emitted as clipped lines. POI area
footprints become one representative pin, chosen at the area centroid if it is
inside the shell and outside all holes, otherwise on the outer boundary.

Records are staged by drawing layer and assembled with park/water/building
backgrounds before boundary/hazard/rail/river/road/trail/point layers. Each
source feature group stays contiguous during ordering. A reader can use a
screen-sized bit mask for even/odd ring-edge filling (19.2 KB at 480 by 320)
and stream records through a 96-point buffer. Clip every filled span to the
current tile, so duplicate polygon rings in adjacent packs cannot cover roads
already drawn in a neighboring tile. Do not reject a polygon because all its
vertices lie outside the viewport; the viewport can be wholly inside its fill.

The converter now emits MPK2. The sketch may continue reading old MPK1 packs as
outlines, but newly generated filled-area maps need the MPK2-capable firmware.

The search CSV has a fifth optional `keywords` field containing sanitized source
categories, up to 79 UTF-8 bytes. Its first four fields remain name, type,
latitude E6, longitude E6. Firmware that only reads four columns remains able
to use names and basic types; updated firmware can also search `drinking_water`,
`camp_site`, `toilets`, `shelter`, `trailhead`, and similar source tags.
