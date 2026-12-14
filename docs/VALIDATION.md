# Validation

- The ZS-304Z pin map was recovered from the stock flash dump and confirmed with the `--hw-test` bench image; see `docs/HARDWARE.md`.
- `tools/build.py --board zs304z --compile-check` and `--board zg303z --compile-check` both compile and link against the pinned pvvx revision.
- The ZS-304Z target uses the TLSR8251 stack end `0x848000`; the ZG-303Z target keeps the upstream `0x850000`. The build checks startup stack literals, linker symbols, RAM and flash size.
- `tests/test_quirk.py` covers the ZS-304Z identity, raw ADC attributes, calibration, sweep, light entities and switch contract.
- Illuminance support is compile-checked; the light sensor voltage/lux curve still needs validation on a unit with the optional part fitted.
- `ota/index.json` is empty until a hardware-tested ZS-304Z OTA release exists.
- The adaptive radio and parent-rejoin logic is inherited from Fortify; it has not been re-tested on the ZS-304Z hardware.
