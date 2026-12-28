# WMI protocol notes (AcerGamingFunction)

Class GUID: `7A4DDFE7-5B5D-40B4-8595-4408E0CC7F56`

Each method takes one packed integer and returns one packed integer.
Byte 0 of the output is a status code (0 = OK, 1 = unsupported,
2 = invalid parameter); the payload starts at byte 1 (`output >> 8`).

Method indexes used by this project (same numbering the kernel's acer-wmi
fork "facer" uses for 2018-2021 models):

| Method | Name                    | Input                              | Output                       |
|--------|-------------------------|------------------------------------|------------------------------|
| 5      | GetGamingSysInfo        | `(sensor_id << 8) \| 1`            | status byte 0, value bits 8..23 |
| 5      | GetGamingSysInfo (list) | `0`                                | supported bitmap in bits 24+ |
| 5      | GetGamingSysInfo (power)| `2`                                | byte 5 = "battery boost" flag |
| 14     | SetGamingFanBehavior    | slot bitmap (bits 0..15) \| (2-bit mode per slot << 16) | status |
| 15     | GetGamingFanBehavior    | `1 << slot`                        | status, 2-bit mode at raw bit 8 + 2*slot |
| 16     | SetGamingFanSpeed       | `fan_id \| percent << 8`           | status                       |
| 22     | SetGamingMiscSetting    | `index \| value << 8`              | status                       |
| 23     | GetGamingMiscSetting    | `index`                            | status, value << 8           |

Fan mode codes (2 bits): 1 = Auto, 2 = Max, 3 = Custom (0 = no fan / unset).
Fan speed fan ids = slot + 1 (slot 0 = CPU fan; GPU-side fans depend on the
model — PT515-51 uses slots 3 and 4, ids 4 and 5).

Sensor ids:

| id | Reading              |
|----|----------------------|
| 1  | CPU temperature °C   |
| 2  | CPU fan RPM          |
| 3  | System temperature °C|
| 6  | GPU fan RPM          |
| 9  | Fan 3 RPM            |
| 10 | GPU temperature °C   |
| 12 | CPU fan duty %       |
| 16 | GPU fan duty %       |
| 17 | Fan 3 duty %         |

Important: the firmware's "fan percent" is not a duty cycle (Rusty Predator
measured: firmware 60 % -> CPU duty ~35 %). If we ever add Custom fan control,
convert through a measured table instead of sending the percent straight.

## Where this comes from

- Rusty Predator (https://github.com/yavicosod/rusty-predator), `docs/firmware-interface.md`
  and `src/protocol.rs` — decoded from PredatorSense 3.0.3136 and verified on a
  Predator Triton 500 (PT515-51, BIOS V1.13).
- "facer" / acer-predator-turbo-and-rgb-keyboard-linux-module (JafarAkhondali) —
  same method numbering for 2018-2021 models, including PH517-51.
- PreySense Linux docs — confirms the method numbers on newer models.

## Status on PH517-51

[The signed probe](PH517-51-PROBE.md) returned bitmap `0x227` (bit ID − 1)
and readings for IDs 1, 2, 3, 6 and 10. Unadvertised IDs returned status
zero and value zero. Keep the full raw probe for diagnosis and filter
ordinary readings by the bitmap.

Slots 0 and 3 reported Auto. The optional diagnostic requests Max for one
slot via method 14, then requests Auto if needed. Slot 0 uses `0x20001`
and `0x10001`, slot 3 uses `0x800008` and `0x400008`. Slot 0 was verified on the CPU fan.
Slot 3 was verified on the GPU fan. No percentage or power commands are used.

## PH517-51 static lighting

The native `keyboard_rgb` attribute accepts 26 hex characters, four RGB
triples from left to right and one brightness byte (0–100). Sensei always
sends the original default 100 (hex 64) for compatibility. The PH517-51
showed no visible response to adjusting this field. The driver
derives each mask. No method numbers or arbitrary packets come from userspace.
The sequence follows the previously installed facer driver's
`gaming_kbbl_poll_and_enable_zones`, static device handler and `facer_rgb.py`.

| WMI method | Input |
|---|---|
| 2 | Little-endian 64-bit `8 \| (15 << 40)` to enable four keyboard zones |
| 6 | Four bytes per call, mask 1/2/4/8 followed by red, green, blue |
| 20 | 16 bytes, brightness at offset 2, one at offset 9, others zero |

Method 5 input zero is already read at module load. Lighting writes occur
only on explicit request. An accepted packet does not verify visible color.

## Custom calibration

Use the verified slot bitmap for method 14, mode 3, then immediately
send method 16 with ID = slot + 1 and the firmware level in byte 1.
This order and the packed inputs match Linuwu-Sense's
`acer_set_fan_speed` and `fan_val_calc`. The [PH517-51 log](PH517-51-PROBE.md#custom-calibration-v040)
records measured RPM separately for each tested setting. The driver never asks for speed zero.

| Fan | Slot | Speed ID | Custom mode input | Level 90 | Level 80 |
|---|---:|---:|---|---|---|
| CPU | 0 | 1 | `0x30001` | `0x5a01` | `0x5001` |
| GPU | 3 | 4 | `0xc00008` | `0x5a04` | `0x5004` |

Record the baseline and both fans' RPM throughout. The final three samples
give an approximate steady RPM and spread. Keep the CPU and GPU data separate.
A nonzero method status, lost telemetry or failure to restore Auto invalidates
the trial. No PT515-51 duty conversion is applied.

## Manual slider mapping

The slider supplies an RPM target. Use the separate CPU and GPU curves in
`tools/hardware.py` from the measured levels 15, 30, 80, 90 and Max.
Treat Max as endpoint 100 for linear interpolation only. Round the inverse
interpolation to a whole firmware level within 15–99. Clamp targets below
the first measurement to level 15. The right endpoint explicitly selects
Max mode. Intermediate speeds are estimates. Changes during Manual use
method 16 directly and do not restart the session deadline.

## Independent Auto transitions (v0.6.0)

The control interface accepts `cpu auto` and `gpu auto`. When switching
from Max or Custom, the driver samples the opposite slot. If it is running
in Auto and passes the Manual checks, the driver first selects Custom on
that slot with the nearest calibrated level (15–99). It then requests Auto
only on the selected slot. A peer in Manual or Max receives no hold request.

`fan_hold` reports CPU, GPU or none. Hold is a driver state. Method 15
still reports Custom. The watchdog starts counting recovery after 12 s
and releases after three consecutive samples at 500–10,000 RPM or on a
55 s timeout. A mode change or guard failure also ends the hold.
`cpu release` and `gpu release` restore Auto directly during session
cleanup. Watchdog expiry, rollback and module unload likewise bypass hold
creation. Firmware controls RPM once both slots are in Auto.

## Predator macro events (v0.7.0)

The PH517-51 exposes WMI GUID `676AA15E-6A47-4D9F-A2CC-1E6D18D14026`
with notification ID BC on PCI0.WMID. The dashboard enables a WMI
event driver alongside the existing legacy acer_wmi handler.
[Linux 7.0 WMI core](https://github.com/torvalds/linux/blob/v7.0/drivers/platform/wmi/core.c#L1305-L1342)
dispatches the same object to both. Skip binding if the ACPI WEBC
method exists, since unregistering could disable shared notifications.

The [facer macro handling](https://github.com/JafarAkhondali/acer-predator-turbo-and-rgb-keyboard-linux-module/blob/main/src/facer.c#L3176-L3196)
documents the eight-byte event. Function 7, selector 1 gives the P bank
in bytes 2–3 (little endian). The PH517-51 V1.16 LED test identified
1 Blue, 2 Green, 3 Red. Keep this mapping separate from the picker
column order and the generic facer color names. Selector 2 gives the
dedicated button (1–5). Ignore other functions and selectors, including
Turbo. No keyboard input device is opened.

The owner-readable `quick_key` attribute contains the event sequence,
bank (0 until known) and button (0 on bank change), or `unavailable`.
The dashboard reads an initial snapshot without launching and watches
for new events via POLLPRI. The kernel associates each button with its
bank so missing a P notification cannot desynchronize the app.

## CoolBoost and Turbo fans · PH517-51 V1.16

[Hardware results](PH517-51-PROBE.md#cooling-controls--bios-v116) distinguish
these two features. The stock Acer driver and this driver share the WMI
interface. The dashboard does not subscribe to a Turbo event.

- APGeAction GUID `61EF69EA-865C-4BC3-A502-A0DEBA0CB531` maps to WMAA.
  Method 2 with input 7 must return exactly 0x100 on this model. A separate
  method 2 query with 0x207 must return 0 (off) or 0x100 (on). A state
  reply by itself does not establish support.
- The driver sends method 1 with 7 (off) or 0x10007 (on) only on a change.
  It holds the fan control lock, checks both Auto modes, temperatures and
  tachometers and reads back the result. Disabling requires positive RPM.
  Enabling accepts valid zero readings in Auto. On a failed disable
  request, rollback requires a fresh query confirming that the state
  actually changed. No arbitrary WMI command interface is exposed.
- The `both max` and `both release` fan commands use methods 14 and 15 on
  slots 0 and 3. Both modes and both RPMs are checked after enabling.
  The two writes are sequential and other Sensei fan requests wait until
  they finish. A failure triggers Auto for the affected slots.
- Firmware Turbo, Turbo LED and GPU level writes are excluded. The protocol
  described in [Rusty Predator](https://github.com/yavicosod/rusty-predator/blob/HEAD/docs/firmware-interface.md)
  for a PT515-51 cannot be assumed on this model.
