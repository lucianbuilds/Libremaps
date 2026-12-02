# OMG1 local GPS feed, version 1

This is a **local UART extension**, not a new LoRa port or a raw-NMEA stream.
Keep the standard Meshtastic PROTO framing: `94 C3`, two-byte big-endian
protobuf length, then one `FromRadio` message (maximum frame payload 512 bytes).

The extension uses `FromRadio.packet`, decoded `Data.portnum=PRIVATE_APP` (256),
with a 64-byte payload. Packet `from` and `to` both equal this node's MyInfo node
number, packet ID is zero, and RF metadata (`rx_time`, `rx_rssi`, `rx_snr`,
`via_mqtt`) remains zero. It is emitted directly by this SerialModule's StreamAPI,
not through MeshService/router queues. Existing mesh APIs remain unchanged.

## Binary layout

Integers are little-endian; signed fields use 32-bit two's-complement.

| Offset | Bytes | Field |
| --- | --- | --- |
| 0 | 4 | ASCII `OMG1` |
| 4 | 1 | Version = 1 |
| 5 | 1 | Validity flags, below |
| 6 | 2 | Payload size = 64 |
| 8 | 4 | Emission sequence, nonzero; skips zero on wrap |
| 12 | 4 | GPS location capture time, node uptime milliseconds |
| 16 | 4 | Original GPS solution UTC epoch seconds |
| 20 | 4 | Signed latitude, degrees × 10^7 |
| 24 | 4 | Signed longitude, degrees × 10^7 |
| 28 | 4 | Signed altitude MSL, centimeters |
| 32 | 4 | Speed, 0.001 km/h units (not integer km/h) |
| 36 | 4 | Course, degrees × 10^5 |
| 40 | 2 | HDOP × 100 |
| 42 | 2 | PDOP × 100 |
| 44 | 2 | Satellites |
| 46 | 1 | GPS fix quality; zero when no valid fix |
| 47 | 1 | GPS fix type; zero when no valid fix |
| 48 | 4 | Nonzero random boot ID, stable for this boot |
| 52 | 4 | GPS sample age at emission, milliseconds |
| 56 | 4 | Reserved, all zero |
| 60 | 4 | IEEE CRC32 of bytes 0–59, reflected polynomial 0xEDB88320 |

Flags: bit 0 fix, 1 UTC, 2 speed, 3 course, 4 altitude, 5 HDOP, 6 PDOP,
7 satellites. Missing data must not be interpreted as zero measurements.
CRC uses initial/final XOR 0xFFFFFFFF; check vector `123456789` → 0xCBF43926.

At most one emission per second while the PROTO client is connected and its
configuration transfer is finished. Reconnection permits an immediate snapshot.
The producer captures TinyGPS location age rather than resetting age whenever
an observer is notified. Location/date/time must be valid and younger than 2s,
GPS connected/enabled/locked, and fixed-position mode off. The encoder clears
the fix flag when sample age exceeds 2500ms, coordinates are out of range, UTC
is missing or the original epoch is outside 2000–2099. All validity flags except
UTC are cleared with an invalid fix; consumers must ignore unflagged values.
No-fix status continues when the GPS stops publishing or was never connected.

## Touchscreen receiver rules

The separate touchscreen sketch now implements the v1 receiver in `GatewayGps.h`
and `MeshtasticClient`; source selection is explicit and Direct GPS stays default.
The rules below are tested in software; physical interoperability remains pending:

1. Accept the extension only from a synchronized local node whose MyInfo identity
   is known; require own-to-own packet, PRIVATE_APP, zero packet ID/RF metadata,
   exact size/magic/version, reserved zeros and valid CRC.
2. Track boot ID and monotonically advancing emission sequence with wrap handling;
   ignore duplicates/out-of-order packets. On a node restart, clear the old
   session/filter state rather than making a new fix from cached reports.
3. Apply coordinate/field bounds and validity flags itself, not merely trust CRC.
   Require live-fix + UTC, plausible original GPS epoch/progression, and bounded
   sample age. Repeated epochs are not new position measurements. A new emission
   sequence is not necessarily a new GPS fix.
4. Anchor freshness to original capture/sample age plus locally elapsed time;
   don't compare the two MCUs' absolute uptimes. Reject internally inconsistent
   capture time/age progression within a boot. Retain stale/no-fix status and
   invalidate the live location after link loss, not continue breadcrumb/routing
   updates from an old point.
5. Feed accepted fixes through existing motion/plausibility filtering. Do not use
   the ordinary mesh-node position cache, remote packets, fixed-position reports
   or phone-provided positions as this device's live GPS.
6. Bound work/queues, service the link during rendering and recover from corrupt
   framing without accidental Send or arbitrary data-as-GPS fallbacks.

CRC, a random boot ID and own-node fields are **not authentication**. This design
trusts the physically connected node and does not establish trusted identity,
cryptographic GPS authenticity or protection from a malicious wired peer.
