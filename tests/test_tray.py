# SPDX-License-Identifier: GPL-2.0-or-later
import sys
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import tray


class StartupTests(unittest.TestCase):
    def test_autostart(self):
        with patch.object(tray.GLib, "file_set_contents") as write, patch.object(Path, "mkdir"), \
                patch.object(tray, "HERE", Path("/tmp/Fan App")):
            for active in (True, False):
                tray.set_enabled(active)
                content = write.call_args.args[1].decode()
                entry = tray.GLib.KeyFile()
                entry.load_from_data(content, len(content), tray.GLib.KeyFileFlags.NONE)
                self.assertEqual(entry.get_string("Desktop Entry", "Exec"), '"/tmp/Fan App/sensei" gui --tray')
                self.assertEqual(entry.get_boolean("Desktop Entry", "Hidden"), not active)
                self.assertEqual(entry.get_boolean("Desktop Entry", "X-GNOME-Autostart-enabled"), active)

    def test_panel_fallback(self):
        item = tray.Tray.__new__(tray.Tray)
        item.icon = Mock()
        item.window = Mock()
        item.icon.is_embedded.return_value = True
        item.check_panel()
        item.window.present.assert_not_called()
        item.icon.is_embedded.return_value = False
        item.check_panel()
        item.window.present.assert_called_once()
