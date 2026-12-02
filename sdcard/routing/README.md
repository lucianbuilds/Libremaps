# Oakland starter routing data

Copy this `routing` folder to the SD root, alongside `maps`, `search` and
`audio`. Do not put RNG files inside `maps`. Existing drawing maps are unchanged.
Use the updated touchscreen Arduino sketch with the 6 MiB routing budget and
temporary map-cache release; the earlier 4.5 MiB build cannot load Walking.
Nothing is loaded until you explicitly select Navigate.

| Mode | File bytes | Search memory | Worst-case peak memory |
| --- | ---: | ---: | ---: |
| Driving | 2,241,877 | 3,380,629 | 3,648,898 |
| Walking | 3,269,867 | 5,523,771 | 5,792,614 |

The two RNG files total 5,511,744 bytes (about 5.5 MB). JSON files are reports
for your computer; the device reads the RNG files. Firmware preserves 1 MiB of
currently free PSRAM at each allocation. Hardware/load testing remains pending.

## Coverage and provenance

This is **part of Oakland**, not the whole city or Bay Area. The source query
is [OAKLAND_ROUTING.overpassql](../../tools/OAKLAND_ROUTING.overpassql), with
south/west/north/east bounds 37.77, -122.30, 37.84, -122.23. Whole source ways can
extend outside these bounds; reported graph bounds do not imply full rectangular
coverage. Both endpoints and the entire connecting path must be in one pack.

The downloaded OSM XML reports snapshot **2026-07-24T11:04:51Z**, not the date of
download. Its SHA-256 is
`ae19e47caba26a76e29dbbfa7ba676376a9c25e5db8edd5998c22e08d4990fc7`.
Pack hashes, counts and provenance appear in the per-mode JSON reports and
`validation.json`. No roads or route geometry were thinned to force a memory fit.

Data: © OpenStreetMap contributors, [ODbL 1.0](https://www.openstreetmap.org/copyright).

## Verification and limits

Structural/checksum/memory validation and an independent Python shortest-path
reference cover six endpoint pairs per mode. The actual firmware router agrees:
four Driving pairs and all six Walking pairs have routes; two Driving pairs
report no connected route (187 checks, zero failures, including cancellation
and restart while reading each real pack). Those negative cases are
retained. A no-route result reflects this encoded graph, snapping and conservative
exclusions, not proof that real travel is impossible. These are software tests,
not field or safety certification.

Driving honors supported one-ways/access/via-node restrictions and excludes
unsupported/conditional restrictions and immediate U-turns conservatively.
There is no live closure, traffic, lane guidance or automatic rerouting feed.
Always follow signs and current access rules. See the full
[navigation setup and limitations](../../tools/OFFLINE_NAVIGATION.md).
