# Firmware overlay

- `extra/src/` contains new files copied into the pinned ZigbeeTLc tree before the patches.
- `patches/series` lists the patches applied to upstream files, in order.
- The patches are against `vendor/ZigbeeTLc` at the current submodule commit. If the submodule moves, rebase the series and update the patch files.

Build one board with:

```sh
python3 tools/build.py --board zs304z
python3 tools/build.py --board zg303z
```

Each run removes and recreates `build/<board>`. Normal builds finish in
`build/<board>/release/`; copy `release/ota/` to the Pi for ZHA OTA updates.
`--hw-test` and `--compile-check` use `build/<board>/hw-test/` and
`build/<board>/compile-check/` instead.

`board_zs304z.h` is the ZS-304Z pin map and identity, in the same style as upstream `board_zg303z.h`. `fortify_link.c` holds the adaptive TX power and link monitoring. `zs304z_probe.c` holds the raw probe calibration, sweep and debug features.
