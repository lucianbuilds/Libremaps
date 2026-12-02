# XIAO gateway licensing and upstream

This separate firmware is a modified build of [Meshtastic firmware](https://github.com/meshtastic/firmware),
Copyright Meshtastic contributors, licensed under GNU GPL version 3. The full
license is retained in `LICENSE.GPL-3.0.txt`. The additions under `overlay` and
the modifications in `patches/gateway.patch` are supplied under GPL-3.0 as well.
The main touchscreen Arduino project is separate and is not built or included
by this project.

`upstream.lock.json` identifies the exact original release/commit/source checksum.
`prepare.ps1` reconstructs the modified source with the patch and overlay; it
does not replace upstream copyright notices or dependency licenses. The stock
firmware's dependencies retain their own licenses and notices in the generated
source/package cache. Keep the corresponding source, patch, build configuration
and required notices with any distribution of the modified firmware.

Modified areas: GPS observer snapshot, a UART-only PROTO packet emission hook,
a guarded removal of the unused L76K standby GPIO in this BN-220 profile,
and source-ZIP version reporting with the pinned upstream SHA + `-g1` suffix.
This is not an official Meshtastic or Seeed release or a claim of endorsement.
