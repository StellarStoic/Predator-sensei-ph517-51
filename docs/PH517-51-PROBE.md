# PH517-51 probe log

Confirmed through read-only checks on the target laptop.

| Item | Observed |
|---|---|
| DMI product / BIOS | Predator PH517-51 / V1.16 |
| Running kernel | 7.0.0-56-generic |
| AcerGamingFunction GUID | Present |
| facer | Loaded, both keyboard character devices present |
| Independent temperature snapshot | CPU package 59 °C via coretemp, GPU 39 °C via NVIDIA |

## Signed module v0.1.1 on 2026-12-27

The user signed, loaded and unloaded the module successfully. Both reads
reported the same bitmap and slot modes.

```text
CPU     46.0 °C  (Acer WMI)
GPU     40.0 °C  (Acer WMI)
System  —  (Unavailable)
CPU fan  2083 rpm · 0% duty
GPU fan  1703 rpm · 0% duty
Aux fan  0 rpm · 0% duty
Fan slots: slot0=1 slot1=- slot2=- slot3=1 slot4=- slot5=- slot6=- slot7=-
Supported sensors: 0x227
Keyboard lighting: facer detected
Model: Predator PH517-51
BIOS: V1.16
Fan slots: slot0=1 slot1=- slot2=- slot3=1 slot4=- slot5=- slot6=- slot7=-
Supported sensors: 0x227
id=1 status=0 raw=0x0000000000002e00 value=46
id=2 status=0 raw=0x0000000000082900 value=2089
id=3 status=0 raw=0x0000000000003200 value=50
id=4 status=0 raw=0x0000000000000000 value=0
id=5 status=0 raw=0x0000000000000000 value=0
id=6 status=0 raw=0x000000000006a900 value=1705
id=7 status=0 raw=0x0000000000000000 value=0
id=8 status=0 raw=0x0000000000000000 value=0
id=9 status=0 raw=0x0000000000000000 value=0
id=10 status=0 raw=0x0000000000002800 value=40
id=11 status=0 raw=0x0000000000000000 value=0
id=12 status=0 raw=0x0000000000000000 value=0
id=13 status=0 raw=0x0000000000000000 value=0
id=14 status=0 raw=0x0000000000000000 value=0
id=15 status=0 raw=0x0000000000000000 value=0
id=16 status=0 raw=0x0000000000000000 value=0
id=17 status=0 raw=0x0000000000000000 value=0
id=18 status=0 raw=0x0000000000000000 value=0
id=19 status=0 raw=0x0000000000000000 value=0
id=20 status=0 raw=0x0000000000000000 value=0
id=21 status=0 raw=0x0000000000000000 value=0
id=22 status=0 raw=0x0000000000000000 value=0
id=23 status=0 raw=0x0000000000000000 value=0
id=24 status=0 raw=0x0000000000000000 value=0
```

The bitmap uses bit (ID − 1). The five advertised IDs agree with the
nonzero replies. ID 3 returned 50 °C. The original CLI looked up
`system_temp` instead of `sys_temp`. IDs 9, 12, 16 and 17 are absent.
The reported auxiliary RPM and duty zeros are placeholders.

Slots 0 and 3 reported Auto. Dashes combine firmware errors and unsupported
slots. No write or physical slot assignment was verified in this run.

## Slot 0 diagnostic, v0.2.0

Slot 0 controls the CPU fan. The GPU fan stayed between 1,704 and 1,725 RPM
during the Max samples. The firmware reported both slots back in Auto
immediately afterward. The original test did not capture the later RPM decay.

```text
Testing slot 0 (1=Auto, 2=Max)
before: slot0=1 slot3=1 CPU=49C 2083rpm GPU=40C 1704rpm
max: slot0=2 slot3=1 CPU=42C 3489rpm GPU=39C 1711rpm
max: slot0=2 slot3=1 CPU=41C 4099rpm GPU=39C 1715rpm
max: slot0=2 slot3=1 CPU=41C 4261rpm GPU=39C 1716rpm
max: slot0=2 slot3=1 CPU=42C 4373rpm GPU=39C 1709rpm
max: slot0=2 slot3=1 CPU=40C 4373rpm GPU=39C 1725rpm
max: slot0=2 slot3=1 CPU=40C 4382rpm GPU=39C 1704rpm
max: slot0=2 slot3=1 CPU=40C 4391rpm GPU=39C 1714rpm
after: slot0=1 slot3=1 CPU=40C 4391rpm GPU=39C 1714rpm
result=0
```

The following status snapshot showed 40 °C CPU, 39 °C GPU, 47 °C system,
4,391 CPU RPM and 1,711 GPU RPM. Bitmap remained 0x227. Keyboard lighting
was unavailable. A subsequent driver check showed stock acer_wmi loaded
and no facer DKMS registration. The earlier facer observation applies only
to the initial probe.

## Slot 3 diagnostic, v0.2.0

Slot 3 controls the GPU fan. CPU RPM stayed between 2,065 and 2,099 during Max.

```text
Testing slot 3 (1=Auto, 2=Max)
before: slot0=1 slot3=1 CPU=48C 2075rpm GPU=40C 1708rpm
max: slot0=1 slot3=2 CPU=44C 2065rpm GPU=40C 3611rpm
max: slot0=1 slot3=2 CPU=42C 2077rpm GPU=40C 4091rpm
max: slot0=1 slot3=2 CPU=42C 2075rpm GPU=40C 4261rpm
max: slot0=1 slot3=2 CPU=41C 2075rpm GPU=40C 4347rpm
max: slot0=1 slot3=2 CPU=42C 2077rpm GPU=40C 4338rpm
max: slot0=1 slot3=2 CPU=41C 2099rpm GPU=39C 4338rpm
max: slot0=1 slot3=2 CPU=41C 2079rpm GPU=39C 4338rpm
after: slot0=1 slot3=1 CPU=41C 2079rpm GPU=39C 4338rpm
result=0
```

Seven seconds later both slots still read Auto but both RPMs read zero.
Temperatures were CPU 41 °C, GPU 40 °C and system 49 °C. This single
sample cannot distinguish a physical stop from a telemetry issue.

The subsequent read-only observation recorded 16 samples over 30.8 seconds.
Both slots remained in Auto with positive RPM throughout.

| Fan | Slot | RPM range | Temperature |
|---|---:|---:|---:|
| CPU | 0 | 2051–2085 | 41–43 °C |
| GPU | 3 | 1705–1730 | 39–40 °C |

These tests establish the slot mapping. The v0.3.0 interactive control
session still needs hardware validation.

## Interactive session, v0.3.0

The user confirmed Max works and reported that returning to Auto leaves
fans at zero until restarting the program. The earlier follow-up after
module reload does not establish recovery in an uninterrupted session.
Both the dashboard and driver blocked Max at zero RPM in v0.3.0.

In v0.3.1 a zero tachometer reading triggers a read-only sensor list query
and one retry. The effect of this query on firmware is unknown. Max
can start from zero and checks the requested fan independently.

## Interactive session, v0.3.1

The user confirmed that all requested static color changes were visible.
The brightness slider had no visible effect and was removed along with the
CLI option. The packet format retains its original default level.

After returning to Auto, one sequence showed CPU/GPU RPM of 4347/1701,
3489/463 and then 0/0. A second sequence showed 4409/3080, 3379/120 and
then 0/0. During the zero readings CPU was 39–40 °C and GPU was 38 °C.
The user observed RPM returning after approximately 30 seconds or more.
The original 12-second logs ended too early to establish the exact delay
or determine whether airflow stopped. Dashboard observation now lasts
60 seconds and records elapsed time without changing fan settings.

## Timed Auto recovery, v0.3.1

The launcher reused the loaded module. In two transitions both fans
reported positive RPM again in the same session. Times are relative to
the Auto selection. RPM pairs are CPU/GPU. The preceding Max fan is
inferred from the starting RPM because the log starts after the switch.

| Previous Max | Starting RPM | Samples with both at zero | First subsequent positive pair | Last sample |
|---|---|---|---|---|
| CPU | 4391/1707 | +3.8 to +47.8 s (23 samples) | +49.8 s, 2067/2118 | +55.8 s, 2063/1689 |
| GPU | 2085/4347 | +2.3 to +14.3 s (7 samples) | +16.3 s, 1569/2145 | +26.3 s, 2067/1681 |

The samples are roughly two seconds apart. The actual return to positive
RPM occurred between samples. These traces show no need for a reload in
either run. They do not establish a fixed delay, a temperature threshold
or whether physical rotation stopped. Keep zero readings visible.

## Custom calibration, v0.4.0

### CPU, firmware level 90

Slot 0 entered Custom and slot 3 stayed in Auto. The CPU fan averaged
**3,973 RPM** over seconds 6–8 (3,963–3,985 RPM). The GPU fan remained
between 1,697 and 1,711 RPM during the trial. The CPU result was about
90.5% of the earlier 4,391 RPM Max sample. One point cannot establish
a linear relationship or the electrical duty cycle.

| Sample | CPU °C | CPU RPM | GPU °C | GPU RPM |
|---|---:|---:|---:|---:|
| Before, Auto | 60 | 2083 | 39 | 1699 |
| +1 s | 42 | 3213 | 39 | 1704 |
| +2 s | 41 | 3717 | 39 | 1697 |
| +3 s | 41 | 3970 | 39 | 1711 |
| +4 s | 43 | 3993 | 39 | 1704 |
| +5 s | 42 | 3993 | 39 | 1697 |
| +6 s | 41 | 3970 | 39 | 1699 |
| +7 s | 41 | 3963 | 39 | 1705 |
| +8 s | 40 | 3985 | 39 | 1711 |
| Immediately after, Auto | 40 | 3985 | 39 | 1711 |

The test returned `result=0`. Both slots read Auto afterward. Both fans
reported zero for 16 samples (+2.1 to +32.9 s after Auto). The next
three CPU/GPU pairs were 1990/2116 at +35.0 s, 2053/1637 at +37.1 s
and 2065/1695 at +39.1 s. The final status read 2061/1699 RPM.

### GPU, firmware level 90

Slot 3 entered Custom and slot 0 stayed in Auto. The GPU fan averaged
**3,988 RPM** over seconds 6–8 (3,985–3,993 RPM). The CPU fan stayed
between 2,398 and 2,414 RPM during the trial.

| Sample | CPU °C | CPU RPM | GPU °C | GPU RPM |
|---|---:|---:|---:|---:|
| Before, Auto | 45 | 2393 | 41 | 1996 |
| +1 s | 49 | 2398 | 41 | 3242 |
| +2 s | 48 | 2406 | 40 | 3756 |
| +3 s | 43 | 2403 | 40 | 3906 |
| +4 s | 43 | 2409 | 40 | 3985 |
| +5 s | 43 | 2411 | 40 | 3985 |
| +6 s | 45 | 2414 | 40 | 3985 |
| +7 s | 42 | 2411 | 40 | 3993 |
| +8 s | 41 | 2403 | 39 | 3985 |
| Immediately after, Auto | 41 | 2403 | 39 | 3985 |

The test returned `result=0`. Both slots read Auto afterward. Both fans
reported zero for 11 samples (+2.1 to +22.6 s). The next three CPU/GPU
pairs were 1819/1807 at +24.6 s, 1996/1705 at +26.7 s and 2069/1704
at +28.7 s. Final status read 2063/1696 RPM.

### CPU, firmware level 80

Baseline was 2,061 CPU RPM at 62 °C and 1,711 GPU RPM at 41 °C.
The eight CPU samples were 2990, 3401, 3593, 3599, 3599, 3599, 3599
and 3593 RPM. Seconds 6–8 averaged **3,597 RPM** (3,593–3,599).
GPU stayed in Auto at 1,683–1,716 RPM. CPU and GPU temperatures
during Custom were 43–44 °C and 41–42 °C.

The test returned `result=0`. Both slots returned to Auto. Six samples
showed zero RPM on both fans. Both readings returned by +14.5 s
(1876/1878 RPM), with positive readings at +16.5 and +18.6 s.
Final status was 2065/1700 RPM.

### GPU, firmware level 80

Baseline was 2,077 CPU RPM at 59 °C and 1,707 GPU RPM at 39 °C.
The eight GPU samples were 2941, 3406, 3575, 3642, 3648, 3642, 3648
and 3642 RPM. Seconds 6–8 averaged **3,644 RPM** (3,642–3,648).
CPU stayed in Auto at 2,077–2,095 RPM. CPU and GPU temperatures
during Custom were 41–42 °C and 39 °C.

The test returned `result=0`. Both slots returned to Auto. Fourteen
samples showed zero RPM on both fans. Both readings returned by +31.0 s
(2018/2132 RPM), with positive readings at +33.0 and +35.1 s.
Final status was 2061/1688 RPM. These four eight-second measurements
do not validate a longer interactive session or continuous speed curve.

### CPU, firmware level 30

The CPU fan started in Auto at 2,083 RPM and 64 °C. Its eight Custom RPM
readings were 1631, 1403, 1391, 1390, 1399, 1392, 1392, 1392. The final
three all read **1,392 RPM**. CPU temperature during Custom was 43–53 °C.
The GPU remained in Auto at 1,685–1,712 RPM and 41 °C.

The test returned `result=0`. After Auto, both fans reported zero for six
samples, then 1940/2015 RPM at +14.4 s. Both readings stayed positive
through +18.6 s. Final status was 2055/1726 RPM.

### GPU, firmware level 30

The GPU fan started in Auto at 1,714 RPM and 41 °C. Its eight Custom RPM
readings were 1586, 1532, 1512, 1519, 1542, 1526, 1547, 1527. The final
three averaged **1,533 RPM**. GPU temperature during Custom stayed at 41 °C.
The CPU remained in Auto at 2,053–2,071 RPM and 43–46 °C.

The test returned `result=0`. After Auto the CPU reported six zero samples
and the GPU five. Both showed positive readings by +14.4 s and stayed
positive through +18.5 s. Final status was 2079/1719 RPM.

### CPU, firmware level 15

Baseline was 2,075 CPU RPM at 61 °C and 1,711 GPU RPM at 42 °C.
The eight CPU RPM readings were 1189, 825, 670, 657, 676, 678, 663,
675. The last three averaged **672 RPM** (663–678). The GPU stayed in
Auto. The test returned `result=0`. After six samples with zero RPM,
both readings returned by +14.4 s and stayed positive through +18.5 s.
The last status showed 2051/1692 RPM. This is the lowest tested CPU
setting, not a measured stall threshold.

### GPU, firmware level 15

Baseline was 2,049 CPU RPM at 49 °C and 1,699 GPU RPM at 43 °C.
The eight GPU RPM readings were 1151, 811, 764, 769, 761, 762, 763,
774. The last three averaged **766 RPM** (762–774). The CPU stayed in
Auto. The test returned `result=0`. After six samples with zero RPM,
both readings returned by +14.4 s and stayed positive through +18.5 s.
The last status showed 2067/1689 RPM. Lower settings remain unverified.

## Quick keys (v0.7.0)

The dedicated P and 1–5 buttons produced no X11 KeyPress output in xev.
The WMI driver received both bank and number events. The first dashboard
used the generic Red, Blue, Green mapping. Comparing its labels with the
actual LEDs established this correction for BIOS V1.16.

| P event detail | First dashboard label | Physical LED |
|---|---|---|
| 1 | Red | Blue |
| 2 | Blue | Green |
| 3 | Green | Red |

The dashboard translates the ID before selecting an assignment. The
kernel reports the raw bank unchanged.

## Cooling controls · BIOS V1.16

The 2026-12-28 read-only test on the PH517-51 returned these values.
All five WMI calls completed. The low byte distinguishes firmware success
from unsupported operations.

| Query | Raw value | Interpretation |
|---|---|---|
| APGeAction GetFunction(7) | 0x100 | CoolBoost offered |
| APGeAction GetFunction(0x207) | 0x100 | CoolBoost on |
| AcerGamingFunction GetGamingLED(1) | 0x1 | Unsupported |
| Gaming method 23, index 1 | 0x1 | Unsupported |
| Gaming method 23, index 5 | 0x1 | Unsupported |

SSDT7 on this machine maps WMAA methods 1 and 2 to four-byte and
eight-byte replies respectively. WMBH has no method 22 or 23 case and
returns One for unrecognized methods. Subsequent probes omit those
misc queries. There is no separate Turbo key on this machine.

With both slots in Auto, the probe showed 0 RPM at 66 °C CPU and 39 °C
GPU. Later read-only observations showed 2,059 and 1,692 RPM, followed by
more zeros at idle. Neither the probe nor the dashboard needs to send a
fan command for both readings to reach zero.

Disabling CoolBoost changed the state reply from 0x100 to 0 while the
capability stayed 0x100. With it off, both Auto readings remained at zero
for several minutes at idle. A later sample showed 1,738 CPU and 1,411 GPU
RPM at 48 °C and 47 °C. These readings describe the test rather than fixed
thresholds. The driver allows increasing cooling from a valid zero reading.

### Turbo fans with CoolBoost off

Both slots reported Max (CPU 4,203 RPM, GPU 3,506 RPM) on the first
readback. The release command immediately confirmed Auto on both slots.
The fans were still reporting 4,409 and 4,364 RPM at that instant.

| Time after release | CPU °C | GPU °C | CPU RPM | GPU RPM |
|---|---:|---:|---:|---:|
| +0.4 s | 46 | 43 | 3,593 | 3,692 |
| +2.3 s | 44 | 43 | 0 | 0 |
| +36.3 s | 49 | 48 | 0 | 0 |
| +38.3 s | 49 | 48 | 1,799 | 1,831 |
| +60.3 s | 47 | 46 | 1,736 | 1,401 |

Positive readings persisted through the final sample. The timing fits a
temperature-dependent idle policy, but this trace cannot distinguish a
physical stop from missing tachometer feedback or identify a restart
threshold. No reload or additional fan command was needed.
