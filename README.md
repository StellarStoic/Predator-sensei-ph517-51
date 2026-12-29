# Predator Sensei

A Linux dashboard for Acer Predator fans, temperatures, four-zone keyboard
lighting and 15 application shortcuts. Experimental CoolBoost and Turbo fans
controls are available in the 0.8.0 development build.

First target: **Acer Predator PH517-51** (Predator Helios 500, 2018 — i7-8750H,
GTX 1070 Mobile, 4-zone RGB keyboard).

> Unofficial community project. Not affiliated with, endorsed by or supported
> by Acer. "Predator", "PredatorSense" and "Helios" are Acer trademarks, used
> here only to say which laptops we support. Use at your own risk.

## Install on the PH517-51

Tested on Linux Mint Cinnamon (X11), kernel 7.0.0-56-generic and BIOS
V1.16. Fan control is experimental. Review the [fan limits](#manual-fan-sliders-experimental)
before using Manual. Installation requires systemd, DKMS, matching kernel
headers, a C build toolchain, Python 3, PyGObject and GTK 3. With Secure
Boot, configure DKMS to sign with an enrolled key first.

To upgrade, return both fans to Auto and choose **Quit** from the tray
before running the same installer. Unload any temporary test module.
From the repository root, run the installer as the desktop user who will
control the laptop. The sudo prompt hides password keystrokes.

```sh
sudo bash packaging/install.sh
```

Open **Predator Sensei** from the applications menu or run `sensei gui`.
The header shows the app version. **About** in the dashboard or tray
shows both the app and loaded driver versions. Run `sensei --version`
to check the app version in a terminal.
Use `sensei status` for terminal readings. Select **Start in tray at login**
to start hidden on subsequent desktop logins. Uncheck it to disable this.
The preference lives in the user's XDG autostart directory.

- **Hide to tray** leaves monitoring, fan settings and shortcuts active.
  Click the fan icon or reopen the launcher to show the dashboard.
- **Quit** in the tray menu or closing the window releases managed fans
  to Auto and exits. If no tray appears within 12 seconds at login,
  the dashboard opens instead.
- Startup is off by default. The separate `predator-sensei.service`
  one-shot system unit loads the DKMS module at boot, even when the GUI
  is off. All processes under the installing user's UID can access the
  fan and RGB controls and the dedicated quick key event node while it
  is loaded. The dashboard runs without root privileges.

The installer places kernel sources in `/usr/src/predator_sensei-0.8.0`,
the application under `/usr/local/lib/predator-sensei`, the CLI link in
`/usr/local/bin`, the launcher and icon under `/usr/local/share`, and the
unit in `/etc/systemd/system`. For Cinnamon menu discovery it also links
the launcher into `~/.local/share/applications` for the installing user,
preserving any existing entry. DKMS handles future kernel builds.

To disable hardware access, quit the dashboard and stop boot loading.

```sh
sudo systemctl disable --now predator-sensei.service
```

To re-enable hardware access, start the unit again.

```sh
sudo systemctl enable --now predator-sensei.service
```

Stop the installed unit before running manual module diagnostics below.

## Run from a checkout

Early alpha for the PH517-51. The GTK dashboard and CLI can monitor CPU and
GPU temperatures without installing a new kernel module. They use Intel
coretemp and NVIDIA `nvidia-smi` as fallbacks and label each source.

From the repository root, open the desktop dashboard with this command.

```sh
./tools/sensei gui
```

The dashboard refreshes every two seconds. A dash means unavailable.
Run `./tools/sensei` for one terminal snapshot. Fan RPM, duty and system
temperature need the optional read-only WMI module below. The [hardware probe](docs/PH517-51-PROBE.md)
found three temperature sensors and two RPM readings. No duty sensors
were advertised.

### Predator quick keys · Cinnamon

Open the installed dashboard or run `make -C kernel dashboard` and choose **Configure P + 1–5**.
Pick an installed app for each dedicated button in the Red, Blue and Green
columns. Choose **Unassigned** to clear a slot. Press **Save**.
Use the physical **P** button to select a color before your first launch.
Pressing P changes banks without launching an app. Regular number keys
are unaffected.

Keep the dashboard running or minimized. Launches require an unlocked
Cinnamon session and an accessible quick key listener. If the listener
is unavailable, assignments can still be edited with `./tools/sensei gui`.
The Quick Keys row shows the active bank and last button.
Launch errors appear there and in the terminal. Routine key presses
and output from spawned applications stay out of the terminal. Very rapid presses may coalesce into the latest event.
Settings are desktop application IDs in
`~/.config/predator-sensei/quick-keys.json` (or under `$XDG_CONFIG_HOME`).


### Keyboard lighting

Use `make -C kernel dashboard` from the project root for native static
four-zone WMI lighting with the stock acer_wmi driver. Leave the dashboard
open while using the CLI. Existing facer devices remain a fallback.
The dashboard starts with preview colors. **Apply colors** replaces all
four zones. Opening the dashboard sends no lighting commands.

Static colors have been confirmed on the PH517-51. Brightness changes
had no visible effect, so the controls expose colors only.

This optional command sends four colors from left to right.

```sh
./tools/sensei rgb 00CEFF 416AFF 943AFF FF326D
```

Lighting requires the exact PH517-51 product name. Firmware color readback
is unavailable.
Check the keyboard visually. An interrupted update can change only some zones.

Normal monitoring leaves fans, Turbo, CoolBoost and power settings alone.
Slot 0 controls the CPU fan and slot 3 the GPU fan. Choose Manual under either fan to
open its speed slider.

### CoolBoost and Turbo fans (experimental)

Start with both fans in Auto. **Turbo fans** requests Max on both fans
and checks both modes and RPM readings. Use **Both to Auto** to release
them together. The preset leaves GPU clocks, power limits, the Turbo LED
and firmware Turbo flags unchanged. Individual fan buttons remain available.
A failed transition triggers an attempt to restore Auto.

**CoolBoost** adjusts Acer's automatic cooling policy only when the
firmware advertises a recognized capability and returns a valid state.
The driver checks temperatures and fan readings, verifies the result and
skips repeat writes. Both chips must be below 70 °C. Disabling requires
both fans to report 500–10,000 RPM. When disabled, the firmware can
report zero RPM in Auto for several minutes at idle. You can re-enable
CoolBoost during this period if the sensor readings remain valid.
CoolBoost is a firmware preference. Unlike Manual
and Max, it is not reset when the dashboard exits.

To inspect support before installing, quit the dashboard including its tray
and leave both fans in Auto. The command below temporarily replaces the
installed module with a signed read-only probe and then restarts the
previously active service. The sudo prompt hides password keystrokes.

```sh
make -C kernel probe-boost
```

With the updated driver installed, `sensei boost-probe` reads the same
three firmware replies without restarting anything.

To test the development controls temporarily, quit the existing dashboard,
return both fans to Auto and run this from the checkout. The development
module stays loaded until you quit the test dashboard.

```sh
make -C kernel try-boost
```

### Interactive fan control (experimental)

Open the opt-in dashboard from the project root. If needed, it signs and
loads the module and gives your user write access to its temporary fan mode
and keyboard files. It reuses an existing module when both controls are
writable. A second launcher from this checkout reports an active session. Run this as your normal desktop user. The sudo
password prompt hides keystrokes.

```sh
make -C kernel dashboard
```

The GUI runs under your account. Other processes under your account also
have access to this control during the session. Opening the dashboard
does not request Max. Choose CPU or GPU Auto or Max independently.

When you select **Auto** for one fan, the other fan keeps its Manual
setting and timer or its Max setting. If the other fan is already spinning
in Auto, the driver first tries to **Hold** it near its current RPM using
the measured speed curve. The dashboard shows Hold alongside the live RPM.
You can override Hold with Auto, Manual or Max.

After 12 seconds the driver looks for three consecutive readings of at
least 500 RPM on the fan you switched to Auto. It releases the hold on
recovery, after about 55 seconds, or earlier on a failed safety check.
The hold is an estimate and can be skipped if readings are unsuitable.
The driver never starts another hold when releasing one. Once both fans
are in Auto, firmware can still let both coast down.

Before this change, after switching back to Auto, both RPMs could
read zero. In two [timed observations](docs/PH517-51-PROBE.md#timed-auto-recovery-v031),
positive readings returned by 16.3 and 49.8 seconds without reloading.
With CoolBoost off, the [Turbo fans test](docs/PH517-51-PROBE.md#turbo-fans-with-coolboost-off)
confirmed Auto immediately. Both RPM readings reached zero at +2.3 seconds
and became positive again at +38.3 seconds. Idle intervals can last longer.
Mode readback confirms who controls the fans. It cannot confirm rotation.

The dashboard logs elapsed time, temperatures and RPM for 60 seconds
after Auto. If either RPM is still zero or missing, the dashboard keeps
checking and updates the warning when both readings return. Avoid suspend
and competing fan tools during testing.

The kernel checks the model, BIOS V1.16 and bitmap 0x227 before enabling
writes. A zero RPM reading triggers a fresh sensor-list query and a retry.
Max can be requested at zero RPM if both sensors are readable and temperatures
are within the diagnostic limits. The selected fan must report rotation
within three one-second checks or the driver attempts to restore Auto.
Auto remains available on sensor errors.
The driver checks mode after the change and logs readings to the kernel log.
Auto and Max checks run at command time.

### Manual fan sliders (experimental)

Start with both fans spinning in Auto and the laptop idle. Select **Manual**
under the CPU or GPU fan. Drag its slider or use the arrow keys to select
a target between 1 RPM and Max. The percentage describes slider position.
The live fan reading shows the actual RPM. Dragging only changes the preview.
Press **Apply** to send the setting.

The firmware accepts whole levels. Sensei interpolates between the measurements
below and rounds to a supported step. Several positions can produce the same
command. Below the lowest tested setting the Apply button explicitly shows
the minimum it will send. Selecting 1 RPM cannot produce a verified 1 RPM
rotation. The slider never requests firmware level zero.

| Firmware setting | CPU | GPU |
|---|---:|---:|
| 15 | 672 RPM | 766 RPM |
| 30 | 1,392 RPM | 1,533 RPM |
| 80 | 3,597 RPM | 3,644 RPM |
| 90 | 3,973 RPM | 3,988 RPM |
| Max | 4,391 RPM | 4,347 RPM |

At 100%, Apply selects the separate **Max** mode, which stays active until
you change it or end the session. Both fans can use Manual independently.
Adjusting a fan preserves its existing timeout, including when taking over
a hold. The kernel checks each Manual or held fan about once a second.
It requests Auto for that fan on expiry (about 60 seconds for Manual),
a mode or sensor error, a reading outside 500–10,000 RPM on that fan, or
a temperature of 70 °C or above on either chip. An Auto fan reporting zero
RPM does not cancel the other fan's setting. These are experimental limits.

Do not suspend, start a workload or use other fan tools during Manual.
The 60-second guard has been tested in simulation. On this laptop, both
fans can report zero RPM for a time after a trial. See the
[measurements](docs/PH517-51-PROBE.md#custom-calibration-v040).
If an older module is already loaded, close the dashboard, unload it and
relaunch to see Manual controls.

Keep the terminal open. On normal close the dashboard attempts to return
fans it set to Max, Manual or Hold to Auto. The launcher unloads only a module it loaded.
A reused module stays loaded with the same permissions until explicitly
unloaded. To load updated kernel code, close the dashboard and unload the
old module first. Watch for
another sudo prompt if your credentials expired. If unload fails, run
`make -C kernel unload` from the project root. If cooling remains abnormal,
stop testing and reboot.

### Read-only fan check

With the module unloaded, this observes both fans in Auto for 30 seconds,
then unloads the module. Any zero RPM sample is flagged for review.

```sh
make -C kernel check-fans
```

## Hardware

| Check | Value |
|---|---|
| Model | Predator PH517-51 (Helios 500) |
| Product name (DMI) | `Predator PH517-51` |
| Board / BIOS | Cayman_CFS / Insyde V1.16 (2018-10-24) |
| GPU | NVIDIA GeForce GTX 1070 Mobile (only GPU) |
| Keyboard | 4-zone RGB, Acer WMI (`7A4DDFE7-…`) |

Other models may work with the read-only probe; the module prints a warning
when the DMI product name is not PH517-51.

## Requirements

- Python 3.10+ for the CLI. The GUI also uses PyGObject and GTK 3.
- Optional Intel coretemp and NVIDIA `nvidia-smi` for fallback readings.
- Optional facer fallback for lighting outside native sessions.
- For the kernel module, matching kernel headers, Acer WMI support, make,
  GCC, kmod and an enrolled signing key for Secure Boot.

## Build and test the optional read-only probe

From the repository root, build the module for the running kernel.

```sh
make -C kernel
```

On this Mint laptop the next command signs the module with the enrolled
MOK key under `/var/lib/shim-signed/mok/` and loads it. The sudo prompt hides
password keystrokes.

```sh
make -C kernel load
```

Read the status and capture the model, BIOS, fan slots, supported bitmap and
raw replies for IDs 1–24. See [probe notes](docs/PH517-51-PROBE.md).

```sh
./tools/sensei
./tools/sensei probe
```

Unload the test module when finished, including after a failed read.

```sh
make -C kernel unload
```

## Optional fan identification test (experimental)

Only use this with the module unloaded, both fans in Auto, Turbo off
and the laptop idle. Do not press Turbo, suspend or run other fan tools
during the test. This **writes to the fan controller**. Both slot mappings were verified on the PH517-51.

From the project root, this signs and loads a diagnostic build, requests
Max on slot 0 for roughly seven seconds, records both RPMs and temperatures,
attempts to restore Auto and prints the log. On success it checks for Auto recovery
before unloading (see below).

```sh
make -C kernel test-slot0
```

The diagnostic checks model, BIOS V1.16, sensor mask, both initial modes
and sensor readings. It aborts on temperature readings of 85 °C or above,
missing RPM or unexpected modes. These are conservative test limits.
Check for `result=0` and both slots back at 1. Firmware can reject commands.
If Auto cannot be confirmed, unloading retries the affected slot. Stop
testing and reboot if fan behavior remains abnormal. Review the first log
before running `make -C kernel test-slot3` to check the GPU fan.

## Custom speed calibration (experimental)

The PH517-51 exposes RPM but no duty feedback. A firmware value of 90
does not establish 90% duty or 90% of maximum RPM. The dashboard estimates intermediate speeds between measured points.

Close the dashboard, unload any remaining Sensei module, turn Turbo off
and let the laptop idle in Auto with both fans spinning. Do not suspend,
start a workload or use another fan tool during calibration.

This command **writes to the CPU fan controller**. It signs and loads a
temporary test module, requests Custom at firmware level 90 for eight
one-second samples, tries to restore Auto, prints the log and unloads.

```sh
make -C kernel calibrate-cpu
```

Check the output before considering the separate `calibrate-gpu` target.
The corresponding lower-level targets use a suffix of 80, 30 or 15,
for example `calibrate-cpu30`.
Run only one trial at a time. Custom trials require both temperatures
below 70 °C and both RPM readings between 500 and 10,000 before and
during the trial. These limits are conservative diagnostic choices.
A failed check, rejected command or interruption ends the test and
triggers an Auto restoration attempt if the trial changed mode.

Look for the final three RPM readings, their mean and range, both slots
back at 1 and `result=0`. Compare the target RPM with the baseline and Max.
A successful command alone cannot prove speed control. Firmware may
retain the last Custom setting even after returning to Auto.

After a successful trial, the launcher observes Auto for roughly 12–60
seconds. It requires three consecutive positive samples for both fans,
reports any zero readings and stops on missing telemetry or a mode change.
If recovery is unconfirmed, stop testing and check cooling before proceeding.
If Auto restoration fails, unload retries it. Reboot if cooling remains abnormal.

## Offline tests

Run the offline tests with Python 3.11+ from the repository root.

```sh
python3 -m unittest discover -s tests -v
```

See [protocol notes](docs/PROTOCOL.md) for encodings and sources.

## Credits

- The WMI protocol was decoded by the **Rusty Predator** project
  (https://github.com/yavicosod/rusty-predator) — its
  `docs/firmware-interface.md` and `src/protocol.rs` are the reference for the
  method and sensor encodings used here.
- Method numbering for 2018–2021 models cross-checked against **facer**
  (`JafarAkhondali/acer-predator-turbo-and-rgb-keyboard-linux-module`) and
  **Linuwu-Sense**.
- Thanks to the wider Acer Linux community: Linuwu-Sense, PreySense, ASense,
  RaptorSense and friends.

## License

The whole project is licensed under GPL-2.0-or-later. See [LICENSE](LICENSE).
