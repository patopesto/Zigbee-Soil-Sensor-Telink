# Arteco ZS-304Z: ZSSF21 V1.0

The verified pin map is in [`firmware/extra/src/board_zs304z.h`](../firmware/extra/src/board_zs304z.h). This file keeps the bring-up evidence and stock-firmware analysis.

- PCB silkscreen: **ZSSF21 V1.0**.
- MCU: **TLSR8251 / F512ET32 / ZH8M2612 / E08H11**, 512 KB flash, 32 KB SRAM.
- Crystal: **24.000 MHz**.
- Programming header: `S` = SWS/PA7, `GND`, `3V`.

## Firmware backup before any writes

Use a **read-capable Telink SWire programmer** and temporary contacts/pogo pins on the exposed pads. Reading need not require board removal or desoldering. Confirm adapter logic voltage and its supported wiring before connecting; do not power from both batteries and an adapter supply.

A write-only web flasher cannot back up firmware. [pvvx/TLSRPGM](https://github.com/pvvx/TLSRPGM) supports flash reads and lists TLSR8251 among tested chips; the exact adapter wiring depends on the programmer. Ordinary UART output is not the same as SWire access.

Read the full flash twice, compare hashes, and keep both dumps locally with the chip identification and flash size. A full dump may contain Zigbee keys and device identity; do not publish it in this public fork. The normal build output does not touch a programmer.

The original dump and the bench test confirmed the pin map. The OTA channel is image type 0xF304 with model ZS-304Z-Raw; see `docs/OTA.md`.

## Memory layout

The TLSR8251 has 32 KB SRAM (0x840000–0x847fff), not the 64 KB of TLSR8258. This fork limits the linker stack end to 0x848000 and uses that symbol in both startup stack literals. The build checks the linked stack boundary, RAM usage and flash size. See [Telink’s TLSR825x product table](https://www.telink-semi.com/products/bluetooth-le/tlsr825x).

## Stock firmware analysis (2026-11-24)

The stock flash was read over SWire with pvvx `TLSR825xComFlasher` (macOS variant) through a CH340 + 1 kΩ adapter. The `S` pad is SWS. The chip only answers SWire when caught at power-up (replug 3V during `-t 60000`); once halted, reads need `-t 0 -c 57` (SWS divider 0x7c) because its reply rate is above the script's auto-search range. A full 512 KB read takes ~29 min. Dumps stay local in the gitignored `backup/` folder.

The stock image is a plain Telink Zigbee SDK build (`KNLT` header, 0x24614 bytes; NV at 0x44000+, MAC at 0x76000). Driver functions were located by byte-matching our SDK build (`gpio_set_func` 0x20438, `gpio_set_input_en` 0x2037c, `gpio_setup_up_down_resistor` 0x20a78, `cpu_set_gpio_wakeup` 0x20c50); pins were read from the call arguments (Telink pin = port<<8 | bit mask) and the enums in Telink's `chip_8258/gpio.h`.

| Function | Pin | Evidence in stock firmware |
|---|---|---|
| Button | PB6, active low | `.data` pin variable = 0x0140; GPIO input, 1 M pull-up, deep-sleep wake on level 0 (`start init wakeup gpio`) |
| LED | PD2, active high | LED table at 0x23210 = {PD2, PD3}; all callers use index 0, write 1 = on |
| Probe/light power | PD3, active high | Driven high before each measurement, low after |
| Probe excitation | PC4, `AS_PWM2` | PWM2 cycle reg 0x79c = 480 ticks / 240 duty → 100 kHz, 50 % at 48 MHz |
| Probe sense | PB4, ADC (B4P = 5) | Read after 300 ms settle → printed as `soil_moisture` |
| Light sensor | PB5, ADC (B5P = 6) | Printed as `illumiance`; optional part |
| Battery | PC5, ADC VBAT mode | Same pin the existing port uses |
| Temp/RH | SHTC3 at 0x70, SDA PC0 / SCL PC1 | Bit-banged I²C; commands 0x3517 wake, 0x6458 measure, 0xB098 sleep |
| Debug log | PC2 software UART TX ≈1 Mbaud; HW UART PB1 TX / PB7 RX | `printf` path; likely the two unlabelled header pads (unverified) |

Stock moisture conversion: both end points scale with battery voltage V (mV): `vmin = 900·V/995 − 248`, `vmax = 800·V/995 − 347`; result is clamped to 0–100 %. Raw readings should therefore be reported alongside battery voltage.

Stock illuminance conversion (`0xe6fc`): with the light voltage in mV, `lux = (mv − 19) · 10000 / 1700` for `19..1719 mV`, `mv ≤ 18` gives 0, `1720..2999 mV` gives 10000, and `mv > 2999` keeps the previous value. The update path then adds the stored "illumiance calibration" offset and clamps the result to `0..10000` before sending Tuya DP 102. The 10000 is a firmware clamp, not a Zigbee/Tuya limit: it corresponds to 1.719 V, so a linear sensor that reaches the 3.0 V rail would be reported as 10000 instead of about 17,500 lx. The custom firmware uses the same zero/span defaults without the clamp.

Open items before setting `verified`: confirm the two unlabelled pads; check the PWM/ADC timing (stock: 100 kHz, 300 ms settle) against the inherited Fortify acquisition.

## Bench test results (2026-11-24, `--hw-test` image)

Flashed over SWire (write 272 s, read-back verified), powered from the adapter's 3V3, output read from the SWS pad at 1 Mbaud (`tools/hwtest_dashboard.py`).

| Function | Result |
|---|---|
| SHTC3 (PC0/PC1, 0x70) | ✅ plausible T/RH; reacts to touching the probe end (heat and skin moisture conduct along the PCB) |
| Button PB6 | ✅ reads 1 idle (active low) |
| Supply via PC5 | ✅ ≈3230 mV on the 3.3 V adapter |
| Probe PB4 with PD3 + PWM2 on PC4 | ✅ ≈2725 mV in air (stock dry point ≈2674 mV), reacts to touch |
| Light sensor PB5 | ❌ always 0 mV on this bench unit — also 0 with the stock firmware. The light sensor is an optional part and is not fitted here; units with it fitted read a voltage. |
