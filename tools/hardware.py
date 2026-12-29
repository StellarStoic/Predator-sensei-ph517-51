# SPDX-License-Identifier: GPL-2.0-or-later
"""Read Linux sensors and send explicit static lighting requests to facer."""
import os
import re
import subprocess
from pathlib import Path

APP_VERSION = "0.8.0"
DRIVER_VERSION = Path("/sys/module/predator_sensei/version")
SYSFS = Path("/sys/devices/platform/predator-sensei")
DMI = Path("/sys/class/dmi/id")
HWMON = Path("/sys/class/hwmon")
STATIC = Path("/dev/acer-gkbbl-static-0")
APPLY = Path("/dev/acer-gkbbl-0")
FANS = (("cpu_fan", "CPU", 2, 12), ("gpu_fan", "GPU", 6, 16), ("fan3", "Aux", 9, 17))


def read(path):
    try:
        return path.read_text().strip() or None
    except OSError:
        return None


def number(path, maximum):
    raw = read(path)
    if raw and raw.isdecimal() and int(raw) <= maximum:
        return int(raw)
    return None


def cpu_temp():
    for chip in HWMON.glob("hwmon*"):
        if read(chip / "name") == "coretemp":
            for label in chip.glob("temp*_label"):
                if read(label) == "Package id 0":
                    return number(label.with_name(label.name.replace("label", "input")), 150000)
    return None


def gpu_temp():
    try:
        result = subprocess.run(
            ["nvidia-smi", "-i", "0", "--query-gpu=temperature.gpu",
             "--format=csv,noheader,nounits"],
            capture_output=True, text=True, timeout=2, check=True)
        value = int(result.stdout)
        if 0 <= value <= 150:
            return value * 1000
    except (OSError, ValueError, subprocess.SubprocessError):
        pass
    return None


def temperatures():
    readings = {}
    for label, name, fallback, source in (
        ("CPU", "cpu_temp", cpu_temp, "coretemp"),
        ("GPU", "gpu_temp", gpu_temp, "NVIDIA"),
        ("System", "sys_temp", None, None),
    ):
        value = number(SYSFS / name, 150000)
        if value is not None:
            source = "Acer WMI"
        elif fallback:
            value = fallback()
        readings[label] = (f"{value / 1000:.1f} °C", source) if value is not None else ("—", "Unavailable")
    return readings


def sensor_mask():
    try:
        return int(read(SYSFS / "supported_sensors") or "0", 16)
    except ValueError:
        return 0


def fans():
    readings = {}
    mask = sensor_mask()
    for prefix, label, rpm_id, duty_id in FANS:
        rpm = duty = None
        if mask & (1 << (rpm_id - 1)):
            rpm = number(SYSFS / (prefix + "_rpm"), 65534)
        if mask & (1 << (duty_id - 1)):
            duty = number(SYSFS / (prefix + "_duty"), 100)
        if label == "Aux" and rpm is None and duty is None:
            continue
        parts = []
        if rpm is not None:
            parts.append(f"{rpm} rpm")
        if duty is not None:
            parts.append(f"{duty}% duty")
        readings[label] = " · ".join(parts) or "—"
    return readings


def fan_modes():
    if read(DMI / "product_name") != "Predator PH517-51":
        return {}
    slots = read(SYSFS / "fan_slots") or ""
    modes = dict(re.findall(r"\bslot([03])=([0123-])\b", slots))
    names = {"1": "Auto", "2": "Max", "3": "Custom"}
    return {name: names.get(modes.get(slot), "Unknown")
            for name, slot in (("CPU", "0"), ("GPU", "3"))}


# Firmware level -> observed RPM. The endpoint 100 uses the separate Max mode.
MANUAL_RPM = {
    "CPU": {15: 672, 30: 1392, 80: 3597, 90: 3973, 100: 4391},
    "GPU": {15: 766, 30: 1533, 80: 3644, 90: 3988, 100: 4347},
}


def custom_available():
    return control_available() and read(Path("/sys/module/predator_sensei/version")) in ("0.7.0", "0.8.0")


def manual_target(name, rpm):
    """Use the nearest whole firmware step between measured RPM anchors."""
    if name not in MANUAL_RPM or type(rpm) is not int or not 1 <= rpm <= MANUAL_RPM[name][100]:
        raise ValueError("Choose CPU or GPU and a target from 1 RPM to Max")
    curve = MANUAL_RPM[name]
    if rpm == curve[100]:
        return 100, rpm
    points = sorted(curve.items())
    if rpm <= points[0][1]:
        return points[0]
    for (low, start), (high, end) in zip(points, points[1:]):
        if rpm <= end:
            level = min(99, low + round((rpm - start) * (high - low) / (end - start)))
            return level, round(start + (level - low) * (end - start) / (high - low))
    raise ValueError("Missing RPM calibration")


def set_manual(name, rpm):
    level, _ = manual_target(name, rpm)
    if level == 100:
        set_fan_mode(name, "Max")
        return
    if not custom_available():
        raise OSError("Reload the control module to enable Manual")
    write_control("fan_mode", f"{name.lower()} custom{level}\n".encode())
    if fan_modes().get(name) != "Custom":
        raise OSError(f"{name} Manual could not be verified")


def control_available():
    return os.access(SYSFS / "fan_mode", os.W_OK)


def write_control(node, command):
    fd = os.open(SYSFS / node, os.O_WRONLY | os.O_NOFOLLOW)
    try:
        if os.write(fd, command) != len(command):
            raise OSError("Incomplete control command")
    finally:
        os.close(fd)


def coolboost_state():
    return {"0": False, "1": True}.get(read(SYSFS / "coolboost"))


def set_coolboost(enable):
    if type(enable) is not bool:
        raise ValueError("Choose CoolBoost on or off")
    before = coolboost_state()
    if before is None:
        raise OSError("CoolBoost capability or readback unavailable")
    if before != enable:
        write_control("coolboost", b"1\n" if enable else b"0\n")
        if coolboost_state() != enable:
            raise OSError("CoolBoost change unconfirmed")


def set_turbo_fans(enable):
    """The driver holds its control lock across both fan requests."""
    write_control("fan_mode", b"both max\n" if enable else b"both release\n")
    expected = "Max" if enable else "Auto"
    if fan_modes() != {"CPU": expected, "GPU": expected}:
        raise OSError(f"Could not verify both fans in {expected}")


def set_fan_mode(name, mode):
    if name not in ("CPU", "GPU") or mode not in ("Auto", "Max"):
        raise ValueError("Choose CPU or GPU and Auto or Max")
    command = f"{name.lower()} {mode.lower()}\n".encode()
    write_control("fan_mode", command)
    if fan_modes().get(name) != mode:
        raise OSError(f"{name} {mode} could not be verified")


def release_fan(name):
    """Restore Auto on exit without initiating a hold."""
    if name not in ("CPU", "GPU"):
        raise ValueError("Choose CPU or GPU")
    if not custom_available():
        return set_fan_mode(name, "Auto")
    write_control("fan_mode", f"{name.lower()} release\n".encode())
    if fan_modes().get(name) != "Auto":
        raise OSError(f"{name} Auto could not be verified")


def held_fan():
    name = read(SYSFS / "fan_hold")
    return name if name in ("CPU", "GPU") else None


def fan_status():
    held = held_fan()
    modes = fan_modes()
    readings = fans()
    zero = []
    for name in modes:
        if readings[name].startswith("0 rpm"):
            zero.append(name)
        mode = modes[name]
        if mode == "Custom":
            mode = "Hold" if name == held else "Manual"
        readings[name] = f"{mode} · {readings[name]}"
    warning = ""
    if zero:
        warning = f"{' and '.join(zero)} reported 0 RPM. Fan rotation unconfirmed."
    return readings, warning


def cooling_sample():
    modes = fan_modes()
    return [(label, modes.get(label, "Unknown"), number(SYSFS / (prefix + "_rpm"), 10000),
             number(SYSFS / (label.lower() + "_temp"), 150000))
            for prefix, label, *_ in FANS[:2]]


def check_cooling(recovery=False):
    """Observe Auto at idle. A zero tachometer sample is inconclusive."""
    import time

    if sensor_mask() != 0x227 or read(DMI / "product_name") != "Predator PH517-51":
        raise OSError("Expected PH517-51 sensor mask 0x227. Check module and probe.")
    zeros = {"CPU": 0, "GPU": 0}
    start = time.monotonic()
    consecutive = 0
    for i in range(31 if recovery else 16):
        if i:
            time.sleep(2)
        sample = cooling_sample()
        fields = []
        for label, mode, rpm, temp in sample:
            speed = f"{rpm} rpm" if rpm is not None else "RPM unavailable"
            heat = f"{temp / 1000:g} °C" if temp is not None else "temp unavailable"
            fields.append(f"{label} {mode} {speed} {heat}")
            zeros[label] += rpm == 0
        print(f"{time.monotonic() - start:4.1f}s  " + "   ".join(fields), flush=True)
        if any(mode != "Auto" or rpm is None or not temp or temp >= 85000
               for _, mode, rpm, temp in sample):
            raise OSError("Stopped observation. Check modes, temperatures and sensor availability.")
        if recovery:
            consecutive = consecutive + 1 if all(row[2] for row in sample) else 0
            if i >= 6 and consecutive >= 3:
                print(f"Auto recovery observed. Zero RPM sample counts: {zeros}")
                return
    if recovery:
        raise OSError("Auto recovery unconfirmed. Stop testing and check cooling.")
    if any(zeros.values()):
        raise OSError(f"Zero RPM samples out of 16: CPU {zeros['CPU']}, GPU {zeros['GPU']}. "
                      "Fan rotation unconfirmed during those samples.")
    print("Both fans reported positive RPM in Auto throughout the observation.")


def native_lighting():
    return os.access(SYSFS / "keyboard_rgb", os.W_OK)


def lighting_issue():
    if read(DMI / "product_name") != "Predator PH517-51":
        return "Lighting requires a Predator PH517-51."
    if native_lighting() or (STATIC.is_char_device() and APPLY.is_char_device()):
        return None
    return "Run make -C kernel dashboard for native lighting with acer_wmi."


def send(device, packet):
    if device.write(packet) != len(packet):
        raise OSError("facer rejected a lighting packet")


# Preserve the known working packet layout. The PH517-51 ignores this field.
RGB_LEVEL = 100


def set_colors(colors):
    issue = lighting_issue()
    if issue:
        raise OSError(issue)
    if len(colors) != 4:
        raise ValueError("Expected four zone colors")
    packets = []
    for index, color in enumerate(colors):
        if not re.fullmatch(r"#?[0-9a-fA-F]{6}", color):
            raise ValueError("Use six hexadecimal digits for each color")
        packets.append(bytes([1 << index]) + bytes.fromhex(color.lstrip("#")))
    if native_lighting():
        payload = b"".join(packet[1:] for packet in packets) + bytes([RGB_LEVEL])
        write_control("keyboard_rgb", payload.hex().encode() + b"\n")
        return
    apply = bytearray(16)
    apply[2] = RGB_LEVEL
    apply[9] = 1
    # Open both before sending any changes. r+b never creates missing nodes.
    with STATIC.open("r+b", buffering=0) as zones, APPLY.open("r+b", buffering=0) as control:
        for packet in packets:
            send(zones, packet)
        send(control, apply)
