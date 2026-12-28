# SPDX-License-Identifier: GPL-2.0-or-later
import sys
import unittest
from pathlib import Path
from unittest.mock import MagicMock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import hardware as hw


class Readings(unittest.TestCase):
    def test_partial_wmi(self):
        data = {"supported_sensors": "0x1ffff", "cpu_temp": "51000", "gpu_temp": "255000", "cpu_fan_rpm": "0",
                "gpu_fan_duty": "101", "fan3_duty": "42"}
        with patch.object(hw, "read", lambda path: data.get(path.name)), \
             patch.object(hw, "gpu_temp", return_value=44000), \
             patch.object(hw, "cpu_temp", side_effect=AssertionError):
            self.assertEqual(hw.temperatures(), {
                "CPU": ("51.0 °C", "Acer WMI"), "GPU": ("44.0 °C", "NVIDIA"),
                "System": ("—", "Unavailable")})
            self.assertEqual(hw.fans(), {"CPU": "0 rpm", "GPU": "—", "Aux": "42% duty"})

    def test_ph517_probe(self):
        data = {"supported_sensors": "0x227", "sys_temp": "50000",
                "cpu_temp": "46000", "gpu_temp": "40000",
                "cpu_fan_rpm": "2083", "gpu_fan_rpm": "1703"}
        with patch.object(hw, "read", lambda path: data[path.name]):
            self.assertEqual(hw.temperatures()["System"], ("50.0 °C", "Acer WMI"))
            self.assertEqual(hw.fans(), {"CPU": "2083 rpm", "GPU": "1703 rpm"})

    @patch("hardware.subprocess.run", side_effect=FileNotFoundError)
    def test_missing_nvidia(self, run):
        self.assertIsNone(hw.gpu_temp())


class Cooling(unittest.TestCase):
    def setUp(self):
        self.data = {"product_name": "Predator PH517-51", "supported_sensors": "0x227",
                     "fan_slots": "slot0=1 slot1=- slot2=- slot3=1 slot4=-",
                     "cpu_fan_rpm": "2079", "gpu_fan_rpm": "1711",
                     "cpu_temp": "41000", "gpu_temp": "40000"}
        self.enterContext(patch.object(hw, "read", lambda path: self.data.get(path.name)))
        self.sleep = self.enterContext(patch("time.sleep"))
        self.enterContext(patch("builtins.print"))

    def test_coolboost(self):
        with patch.object(hw, "write_control") as write:
            with self.assertRaises(OSError):
                hw.set_coolboost(True)
            self.data["coolboost"] = "0"
            hw.set_coolboost(False)
            write.assert_not_called()
            with self.assertRaisesRegex(OSError, "unconfirmed"):
                hw.set_coolboost(True)
            write.assert_called_once_with("coolboost", b"1\n")

    def test_turbo_fans(self):
        with patch.object(hw, "write_control") as write:
            self.data["fan_slots"] = "slot0=2 slot3=1"
            with self.assertRaises(OSError):
                hw.set_turbo_fans(True)
            write.assert_called_with("fan_mode", b"both max\n")
            self.data["fan_slots"] = "slot0=1 slot3=1"
            hw.set_turbo_fans(False)
            write.assert_called_with("fan_mode", b"both release\n")

    def test_mode_command_and_readback(self):
        self.data["fan_slots"] = "slot0=1 slot3=2"
        with patch("os.open", return_value=42), patch("os.close"), \
             patch("os.write", return_value=8) as write:
            hw.set_fan_mode("GPU", "Max")
            write.assert_called_once_with(42, b"gpu max\n")
            with self.assertRaisesRegex(OSError, "verified"):
                hw.set_fan_mode("CPU", "Max")
            with self.assertRaises(ValueError):
                hw.set_fan_mode("CPU", "Custom")

    def test_manual_scale(self):
        for name, curve in hw.MANUAL_RPM.items():
            samples = [hw.manual_target(name, rpm) for rpm in range(1, curve[100]+1)]
            self.assertEqual(samples, sorted(samples))
            self.assertEqual(samples[0], min(curve.items()))
            self.assertEqual(samples[-1], (100, curve[100]))
            self.assertEqual(set(level for level, _ in samples), set(range(min(curve), 101)))
            for level, rpm in curve.items():
                self.assertEqual(samples[rpm - 1], (level, rpm))

    def test_manual_commands(self):
        with patch.object(hw, "custom_available", return_value=True), \
             patch.object(hw, "write_control") as write:
            for name, curve in hw.MANUAL_RPM.items():
                slot = 0 if name == "CPU" else 3
                self.data["fan_slots"] = f"slot{slot}=3"
                hw.set_manual(name, 1)
                write.assert_called_with("fan_mode", f"{name.lower()} custom{min(curve)}\n".encode())
                self.data["fan_slots"] = f"slot{slot}=2"
                hw.set_manual(name, curve[100])
                write.assert_called_with("fan_mode", f"{name.lower()} max\n".encode())
            write.reset_mock()
            for rpm in (0, -1, "80", 4392, 1.5):
                with self.assertRaises(ValueError):
                    hw.set_manual("CPU", rpm)
            write.assert_not_called()

    def test_manual_readback(self):
        with patch.object(hw, "custom_available", return_value=True), \
             patch.object(hw, "write_control"), self.assertRaisesRegex(OSError, "verified"):
            hw.set_manual("CPU", 3973)

    def test_old_module_has_no_custom(self):
        with patch.object(hw, "control_available", return_value=True):
            self.data["version"] = "0.4.0"
            self.assertFalse(hw.custom_available())

    def test_auto(self):
        hw.check_cooling()
        self.assertEqual(self.sleep.call_count, 15)

    def test_recovery_after_delayed_restart(self):
        # Replay the observed drop after Auto and return around 50 seconds.
        def step(seconds):
            stopped = self.sleep.call_count < 25
            self.data["cpu_fan_rpm"] = "0" if stopped else "2060"
            self.data["gpu_fan_rpm"] = "0" if stopped else "1700"

        self.sleep.side_effect = step
        hw.check_cooling(recovery=True)
        self.assertEqual(self.sleep.call_count, 27)

    def test_recovery_does_not_accept_one_fan(self):
        self.data["gpu_fan_rpm"] = "0"
        with self.assertRaisesRegex(OSError, "recovery unconfirmed"):
            hw.check_cooling(recovery=True)
        self.assertEqual(self.sleep.call_count, 30)

    def test_recovery_waits_for_spin_down(self):
        hw.check_cooling(recovery=True)
        self.assertEqual(self.sleep.call_count, 6)

    def test_gpu_max(self):
        self.data["fan_slots"] = "slot0=1 slot3=2"
        self.assertEqual(hw.fan_modes(), {"CPU": "Auto", "GPU": "Max"})
        with self.assertRaisesRegex(OSError, "Stopped"):
            hw.check_cooling()
        self.sleep.assert_not_called()

    def test_hold_and_release(self):
        self.data.update(fan_hold="GPU", fan_slots="slot0=1 slot3=3")
        self.assertEqual(hw.fan_status()[0]["GPU"], "Hold · 1711 rpm")
        self.data.update(fan_hold="none", fan_slots="slot0=1 slot3=1")
        with patch.object(hw, "custom_available", return_value=True), patch.object(hw, "write_control") as write:
            hw.release_fan("GPU")
            write.assert_called_once_with("fan_mode", b"gpu release\n")

    def test_both_zero(self):
        self.data.update(cpu_fan_rpm="0", gpu_fan_rpm="0")
        readings, warning = hw.fan_status()
        self.assertEqual(readings["GPU"], "Auto · 0 rpm")
        self.assertIn("CPU and GPU", warning)
        with self.assertRaisesRegex(OSError, "CPU 16, GPU 16"):
            hw.check_cooling()

    def test_missing_rpm(self):
        self.data.pop("gpu_fan_rpm")
        with self.assertRaisesRegex(OSError, "Stopped"):
            hw.check_cooling()
        self.sleep.assert_not_called()

    def test_temperature_guard(self):
        self.data["gpu_temp"] = "85000"
        with self.assertRaisesRegex(OSError, "Stopped"):
            hw.check_cooling()
        self.sleep.assert_not_called()


class Lighting(unittest.TestCase):
    def setUp(self):
        self.native = self.enterContext(patch.object(hw, "native_lighting", return_value=False))
        self.zones = MagicMock()
        self.apply = MagicMock()
        self.enterContext(patch.object(hw, "STATIC", self.zones))
        self.enterContext(patch.object(hw, "APPLY", self.apply))
        self.enterContext(patch.object(hw, "read", return_value="Predator PH517-51"))
        self.write = self.zones.open.return_value.__enter__.return_value.write
        self.control = self.apply.open.return_value.__enter__.return_value.write
        self.write.return_value = 4
        self.control.return_value = 16

    def test_native_rgb(self):
        self.native.return_value = True
        with patch.object(hw, "write_control") as write:
            hw.set_colors(["ff0000", "#00ff00", "0000ff", "010203"])
            write.assert_called_once_with("keyboard_rgb", b"ff000000ff000000ff01020364\n")
        self.zones.open.assert_not_called()

    def test_packets(self):
        hw.set_colors(["ff0000", "#00ff00", "0000ff", "010203"])
        self.assertEqual([args[0].hex() for args, _ in self.write.call_args_list],
                         ["01ff0000", "0200ff00", "040000ff", "08010203"])
        self.control.assert_called_once_with(bytes([0, 0, 100] + [0]*6 + [1] + [0]*6))

    def test_validate_before_open(self):
        for colors in [["ffffff"]*3 + ["xyz"], ["ffffff"]*3]:
            with self.assertRaises(ValueError):
                hw.set_colors(colors)
        self.zones.open.assert_not_called()

    def test_wrong_model(self):
        with patch.object(hw, "read", return_value="Other"), self.assertRaises(OSError):
            hw.set_colors(["ffffff"]*4)
        self.zones.open.assert_not_called()

    def test_stock_driver_without_devices(self):
        self.zones.is_char_device.return_value = False
        with patch.object(Path, "is_dir", return_value=True):
            with self.assertRaisesRegex(OSError, "acer_wmi"):
                hw.set_colors(["ffffff"]*4)
        self.zones.open.assert_not_called()

    def test_short_write(self):
        self.write.return_value = 0
        with self.assertRaises(OSError):
            hw.set_colors(["ffffff"]*4)
        self.control.assert_not_called()
