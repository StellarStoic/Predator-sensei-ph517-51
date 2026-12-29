# SPDX-License-Identifier: GPL-2.0-or-later
"""Run with a GTK display. All fan writes and background sampling are mocked."""
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from dashboard import Dashboard, GLib, Gtk
import hardware as hw


class ManualSlider(unittest.TestCase):
    def setUp(self):
        for method in ("control_available", "custom_available"):
            self.enterContext(patch("hardware." + method, return_value=True))
        self.write = self.enterContext(patch("hardware.set_manual"))
        self.held = self.enterContext(patch("hardware.held_fan", return_value=None))
        self.mode = self.enterContext(patch("hardware.set_fan_mode"))
        self.enterContext(patch.object(Dashboard, "refresh"))
        self.enterContext(patch("quick_keys.hw.SYSFS", Path("/nonexistent-test")))
        with patch.object(Path, "exists", return_value=True):
            self.window = Dashboard()
        self.addCleanup(GLib.source_remove, self.window.timer)

    def apply(self, name):
        w = self.window
        w.controls[name, "Apply"].clicked()
        w.mode_worker.join()
        while w.changing:
            GLib.MainContext.default().iteration(True)

    def test_about_versions(self):
        for driver in ("0.7.0", None):
            with patch.object(hw, "read", return_value=driver) as read:
                self.window.show_about()
            read.assert_called_once_with(hw.DRIVER_VERSION)
            dialog = next(w for w in Gtk.Window.list_toplevels()
                          if isinstance(w, Gtk.AboutDialog) and w.get_transient_for() == self.window)
            self.assertEqual(dialog.get_version(), hw.APP_VERSION)
            self.assertIn(driver or "unavailable", dialog.get_comments())
            dialog.response(Gtk.ResponseType.CLOSE)

    def test_independent_modes(self):
        w = self.window
        fans = {"CPU": "Auto · 2100 rpm", "GPU": "Auto · 1700 rpm"}
        for name in fans:
            w.display(w.generation, {}, fans, "", True)
            self.assertTrue(w.controls[name, "Apply"].get_sensitive())
            self.apply(name)
            fans[name] = "Manual · 2100 rpm"
        self.assertEqual(w.managed, {"CPU", "GPU"})
        w.display(w.generation, {}, fans, "", True)
        w.controls["CPU", "Auto"].clicked()
        w.mode_worker.join()
        while w.changing:
            GLib.MainContext.default().iteration(True)
        self.mode.assert_called_once_with("CPU", "Auto")
        fans["CPU"] = "Auto · 0 rpm"
        w.display(w.generation, {}, fans, "CPU reported 0 RPM", True)
        self.assertEqual(w.managed, {"GPU"})
        self.assertTrue(w.controls["GPU", "Apply"].get_sensitive())
        self.assertFalse(w.controls["CPU", "Apply"].get_sensitive())
        fans["GPU"] = "Auto · 1700 rpm"
        w.display(w.generation, {}, fans, "CPU reported 0 RPM", True)
        self.assertFalse(w.managed)

    def test_hold(self):
        w = self.window
        self.held.return_value = "GPU"
        w.write_mode("CPU", "Auto")
        while not w.auto_started:
            GLib.MainContext.default().iteration(True)
        self.assertIn("Holding GPU", w.feedback.get_text())
        self.assertEqual(w.managed, {"GPU"})
        fans = {"CPU": "Auto · 0 rpm", "GPU": "Hold · 1700 rpm"}
        w.display(w.generation, {}, fans, "CPU reported 0 RPM", True)
        for action in ("Apply", "Auto", "Max"):
            self.assertTrue(w.controls["GPU", action].get_sensitive())
        fans["GPU"] = "Auto · 1700 rpm"
        w.display(w.generation, {}, fans, "CPU reported 0 RPM", True)
        self.assertFalse(w.managed)

    def test_close_releases_without_requesting_hold(self):
        w = self.window
        w.managed.update(("CPU", "GPU"))
        with patch("hardware.release_fan") as release, patch("dashboard.Gtk.main_quit"), patch.object(GLib, "source_remove"):
            w.close_dashboard(w)
        self.assertEqual([call.args for call in release.call_args_list], [("CPU",), ("GPU",)])
        self.mode.assert_not_called()

    def test_app_chooser(self):
        from dashboard import Gtk
        def choose(dialog):
            grid = dialog.get_content_area().get_children()[0]
            for i in range(1, 4):
                for n in range(2, 7):
                    choice = grid.get_child_at(i, n)
                    self.assertEqual(choice.get_active_id(), "")
                    choice.set_active(1)
            return Gtk.ResponseType.OK
        with patch("quick_keys.assignments", return_value={}), patch("quick_keys.save") as save, \
                patch.object(Gtk.Dialog, "run", choose):
            self.window.quick_keys.configure(None)
        saved = save.call_args.args[1]
        self.assertEqual(len(saved), 15)
        self.assertTrue(saved["Green-5"].endswith(".desktop"))

    def test_late_auto_recovery(self):
        w = self.window
        w.auto_started = 100
        w.saw_zero = False
        stopped = {"CPU": "Auto · 0 rpm", "GPU": "Auto · 0 rpm"}
        with patch("dashboard.monotonic", side_effect=[102.3, 161, 185]), patch("builtins.print") as log:
            w.display(w.generation, {}, stopped, "0 RPM", True)
            self.assertIn("Auto is active", w.feedback.get_text())
            w.display(w.generation, {}, stopped, "0 RPM", True)
            self.assertIn("unconfirmed", w.feedback.get_text())
            w.display(w.generation, {}, {"CPU": "Auto · 1738 rpm", "GPU": "Auto · 1400 rpm"}, "", True)
            self.assertIn("+85.0s", w.feedback.get_text())
            self.assertIsNone(w.auto_started)
            log.assert_called_once()
        self.mode.assert_not_called()

    def test_boost_controls(self):
        w = self.window
        fans = {"CPU": "Auto · 2100 rpm", "GPU": "Auto · 1700 rpm"}

        def click(widget):
            widget.clicked()
            w.mode_worker.join()
            while w.changing:
                GLib.MainContext.default().iteration(True)

        w.display(w.generation, {}, fans, "", True)
        self.assertFalse(w.coolboost.get_sensitive())
        w.display(w.generation, {}, dict(fans, CPU="Auto · 0 rpm"), "CPU reported 0 RPM", True, True)
        self.assertFalse(w.coolboost.get_sensitive())
        self.assertIn("Waiting for RPM", w.coolboost.get_label())
        w.display(w.generation, {}, dict(fans, CPU="Auto · 0 rpm"), "CPU reported 0 RPM", True, False)
        self.assertTrue(w.coolboost.get_sensitive())
        with patch("hardware.set_coolboost") as change:
            click(w.coolboost)
            change.assert_called_once_with(True)
        self.assertFalse(w.managed)
        with patch("hardware.set_turbo_fans") as change:
            w.display(w.generation, {}, fans, "", True, True)
            click(w.turbo)
            change.assert_called_once_with(True)
            self.assertEqual(w.managed, {"CPU", "GPU"})
            fans["GPU"] = "Max · 4300 rpm"
            w.display(w.generation, {}, fans, "", True, True)
            self.assertFalse(w.turbo.get_sensitive())
            self.assertFalse(w.coolboost.get_sensitive())
            fans["CPU"] = "Max · 4300 rpm"
            w.display(w.generation, {}, fans, "", True, True)
            click(w.turbo)
            change.assert_called_with(False)
            self.assertFalse(w.managed)

    def test_preview_and_apply(self):
        w = self.window
        auto = {"CPU": "Auto · 2100 rpm", "GPU": "Auto · 1700 rpm"}
        for name in auto:
            w.display(w.generation, {}, auto, "", True)
            self.assertFalse(w.panels[name].get_reveal_child())
            w.controls[name, "Manual"].clicked()
            self.assertTrue(w.panels[name].get_reveal_child())
            slider = w.sliders[name]
            slider.set_value(1)
            self.assertIn("minimum", w.controls[name, "Apply"].get_label())
            self.assertIn("0%", w.previews[name].get_text())
            slider.set_value(2134)
            self.write.assert_not_called()
            self.apply(name)
            self.write.assert_called_once_with(name, 2134)
            self.write.reset_mock()
            w.display(w.generation, {}, dict(auto, **{name: "Manual · 2100 rpm"}), "", True)
            self.assertTrue(w.controls[name, "Apply"].get_sensitive())
            slider.set_value(slider.get_adjustment().get_upper())
            self.assertIn("100%", w.previews[name].get_text())
            self.apply(name)
            self.mode.assert_called_once_with(name, "Max")
            self.mode.reset_mock()


if __name__ == "__main__":
    unittest.main()
