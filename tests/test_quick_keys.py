# SPDX-License-Identifier: GPL-2.0-or-later
import sys
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import quick_keys as keys


class QuickKeyTests(unittest.TestCase):
    def test_events(self):
        with patch.object(keys, "launch") as launch, patch.object(keys, "assignments") as mapping, patch("builtins.print") as output:
            listener = keys.QuickKeys.__new__(keys.QuickKeys)
            listener.fd = 42
            listener.status = Mock()
            listener.sequence = 0
            listener.read = Mock()
            for bank_id, bank in enumerate(("Blue", "Green", "Red"), 1):
                for number in range(6):
                    serial = bank_id * 10 + number
                    listener.read.return_value = keys.event(f"{serial} {bank_id} {number}")
                    mapping.return_value = {f"{bank}-{number}": "sample.desktop"}
                    listener.receive(42, None)
                    listener.receive(42, None)
                    self.assertEqual(launch.call_count, int(number != 0))
                    launch.reset_mock()
            for raw in ("100 0 1", "101 1 4"):
                listener.read.return_value = keys.event(raw)
                listener.receive(42, None)
                launch.assert_not_called()
            output.assert_not_called()
            listener.read.return_value = keys.event("102 3 2")
            mapping.return_value = {"Red-2": "broken.desktop"}
            launch.side_effect = ValueError("Launch failed")
            listener.receive(42, None)
            output.assert_called_once_with("Quick keys · Red-2 · Launch failed", file=sys.stderr, flush=True)

    def test_physical_leds(self):
        self.assertEqual(keys.BANKS, ("Red", "Blue", "Green"))
        for code, color in [(3, "Red"), (1, "Blue"), (2, "Green")]:
            self.assertEqual(keys.event(f"10 {code} 0"), (10, color, 0))

    def test_invalid(self):
        for raw in ("unavailable", "1 4 1", "1 3 6", "-1 2 3", "1 0 -1"):
            with self.assertRaises(ValueError):
                keys.event(raw)

    def test_config(self):
        path = Mock()
        path.read_text.return_value = '{"Red-1":"a.desktop","Blue-1":"../b.desktop","Green-1":"bash","Blue-6":"x.desktop"}'
        self.assertEqual(keys.assignments(path), {"Red-1": "a.desktop"})

    def test_launch(self):
        with patch.object(keys.Gio, "bus_get_sync") as bus, patch.object(keys.GioUnix, "DesktopAppInfo") as app:
            active = bus.return_value.call_sync.return_value.unpack
            active.return_value = (True,)
            with self.assertRaises(ValueError):
                keys.launch("app.desktop")
            app.new.assert_not_called()
            active.return_value = (False,)
            keys.launch("app.desktop")
            spawn = app.new.return_value.launch_uris_as_manager
            flags = keys.GLib.SpawnFlags
            spawn.assert_called_once_with([], None, flags.SEARCH_PATH | flags.STDOUT_TO_DEV_NULL |
                                          flags.STDERR_TO_DEV_NULL, None, None, None, None)
            spawn.return_value = False
            with self.assertRaisesRegex(ValueError, "Could not launch"):
                keys.launch("app.desktop")
