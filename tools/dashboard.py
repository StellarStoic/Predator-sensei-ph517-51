# SPDX-License-Identifier: GPL-2.0-or-later
"""GTK 3 desktop dashboard."""
from threading import Thread
from time import monotonic

import gi

gi.require_version("Gtk", "3.0")
gi.require_version("Gdk", "3.0")
from gi.repository import Gdk, GLib, Gtk

import hardware as hw
from quick_keys import QuickKeys
from tray import ICON, Tray

AUTO_OBSERVATION_SECONDS = 60

STYLE = b"""
window { background: #10141b; color: #eef4fa; }
#title { font-size: 24px; font-weight: bold; }
.section { color: #61dfeb; font-weight: bold; letter-spacing: 2px; }
.tile { background: #1c2430; border-radius: 9px; padding: 16px; }
.value { font-size: 25px; font-weight: bold; }
.detail { color: #b6c4d5; }
button:checked, button.apply { background: #61dfeb; color: #10141b; font-weight: bold; }
"""


def label(parent, text, style="detail"):
    widget = Gtk.Label(label=text, xalign=0)
    widget.get_style_context().add_class(style)
    parent.add(widget)
    return widget


def row(parent):
    box = Gtk.Box(spacing=12, homogeneous=True)
    parent.add(box)
    return box


class Dashboard(Gtk.Window):
    def show_about(self):
        driver = hw.read(hw.DRIVER_VERSION) or "unavailable"
        dialog = Gtk.AboutDialog(
            transient_for=self, modal=True, destroy_with_parent=True,
            program_name="Predator Sensei", version=hw.APP_VERSION,
            logo=self.get_icon(), license_type=Gtk.License.GPL_2_0,
            comments=f"Linux controls for the Acer Predator PH517-51\nLoaded driver version: {driver}",
            website="https://github.com/StellarStoic/Predator-sensei-ph517-51",
            website_label="Project on GitHub")
        dialog.connect("response", lambda widget, _: widget.destroy())
        dialog.present()

    def __init__(self, application=None):
        super().__init__(title="Predator Sensei")
        self.set_icon_from_file(ICON)
        self.set_border_width(24)
        self.set_default_size(710, -1)
        css = Gtk.CssProvider()
        css.load_from_data(STYLE)
        self.get_style_context().add_provider_for_screen(
            self.get_screen(), css, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
        body = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=14)
        self.add(body)
        header = Gtk.Box(spacing=12)
        body.add(header)
        label(header, "Predator Sensei", "title")
        label(header, f"v{hw.APP_VERSION}")
        about = Gtk.Button(label="About")
        about.connect("clicked", lambda _: self.show_about())
        header.pack_end(about, False, False, 0)
        header.pack_end(Gtk.Label(label=hw.read(hw.DMI / "product_name") or "Linux"), False, False, 0)
        label(body, "TEMPERATURES", "section")
        cards = row(body)
        self.temps = {}
        for name in ("CPU", "GPU", "System"):
            tile = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=5)
            tile.get_style_context().add_class("tile")
            cards.add(tile)
            label(tile, name)
            self.temps[name] = label(tile, "—", "value"), label(tile, "Reading…")
        label(body, "COOLING", "section")
        cooling = row(body)
        self.fans = {}
        for _, name, *_ in hw.FANS:
            self.fans[name] = label(cooling, name + "   —")
        self.controls = {}
        self.generation = 0
        self.mode_worker = None
        self.managed = set()
        self.changing = False
        self.auto_started = None
        self.sliders = {}
        self.panels = {}
        self.previews = {}
        self.manual_available = hw.custom_available()
        self.turbo = None
        if hw.control_available():
            actions = row(body)
            for name in ("CPU", "GPU"):
                column = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
                actions.add(column)
                pair = row(column)
                for mode in ("Auto", "Manual", "Max"):
                    if mode == "Manual":
                        button = Gtk.ToggleButton(label="Manual")
                        button.connect("toggled", self.toggle_manual, name)
                    else:
                        button = Gtk.Button(label=mode)
                        button.connect("clicked", self.change_mode, name, mode)
                    button.set_sensitive(False)
                    pair.add(button)
                    self.controls[name, mode] = button
                self.add_slider(column, name)
            if (hw.SYSFS / "boost_probe").exists():
                self.boost_bar = Gtk.Box(spacing=12)
                body.add(self.boost_bar)
                self.turbo = Gtk.Button(label="Turbo fans")
                self.turbo.set_tooltip_text("Switch both fans from Auto to Max. No overclocking.")
                self.turbo.set_sensitive(False)
                self.turbo.connect("clicked", lambda b: self.change_mode(b, "Both", self.turbo_target))
                self.boost_bar.add(self.turbo)
                label(self.boost_bar, "Both fans · Auto ↔ Max")
                self.coolboost = Gtk.Button(label="Checking CoolBoost…")
                self.coolboost.set_sensitive(False)
                self.coolboost.set_tooltip_text("Firmware cooling boost. Requires both fans in Auto.")
                self.coolboost.connect("clicked", lambda b: self.change_mode(b, "CoolBoost", self.cool_target))
                self.boost_bar.pack_end(self.coolboost, False, False, 0)
            self.feedback = label(body, "Select Manual to adjust a fan for up to 60 seconds."
                                  if self.manual_available else "Reload the kernel module for Manual control.")
            self.feedback.set_line_wrap(True)
        self.note = label(body, "")
        self.note.set_line_wrap(True)
        label(body, "KEYBOARD  /  STATIC", "section")
        zones = row(body)
        self.colors = []
        for i, initial in enumerate(("#00ceff", "#416aff", "#943aff", "#ff326d"), 1):
            box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
            zones.add(box)
            label(box, f"Zone {i}")
            color = Gdk.RGBA()
            color.parse(initial)
            button = Gtk.ColorButton.new_with_rgba(color)
            button.set_title(f"Zone {i} color")
            box.add(button)
            self.colors.append(button)
        controls = Gtk.Box(spacing=12)
        body.add(controls)
        issue = hw.lighting_issue()
        self.message = label(controls, issue or "Preview only. Apply replaces all four zones.")
        self.message.set_line_wrap(True)
        self.message.set_hexpand(True)
        apply = Gtk.Button(label="Apply colors")
        apply.get_style_context().add_class("apply")
        apply.connect("clicked", self.apply_colors)
        controls.add(apply)
        apply.set_sensitive(issue is None)
        shortcuts = Gtk.Box(spacing=12)
        body.add(shortcuts)
        label(shortcuts, "QUICK KEYS", "section")
        self.quick_keys = QuickKeys(self, shortcuts)
        self.tray = None
        if application:
            self.set_application(application)
            bar = Gtk.Box(spacing=12)
            body.add(bar)
            self.tray = Tray(self, bar)
        self.busy = False
        self.refresh()
        self.timer = GLib.timeout_add_seconds(2, self.refresh)
        self.connect("destroy", self.close_dashboard)

    def add_slider(self, column, name):
        panel = Gtk.Revealer()
        column.add(panel)
        self.panels[name] = panel
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        panel.add(box)
        maximum = hw.MANUAL_RPM[name][100]
        slider = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, 1, maximum, 1)
        slider.set_draw_value(False)
        slider.set_round_digits(0)
        slider.set_increments(1, 100)
        slider.set_value(round(maximum / 2))
        slider.get_accessible().set_name(f"{name} target RPM")
        for position, text in ((1, "1 rpm"), (round(maximum / 2), "50%"), (maximum, "Max")):
            slider.add_mark(position, Gtk.PositionType.BOTTOM, text)
        self.sliders[name] = slider
        self.previews[name] = label(box, "")
        box.add(slider)
        apply = Gtk.Button()
        apply.get_style_context().add_class("apply")
        apply.connect("clicked", lambda b: self.change_mode(b, name, int(slider.get_value())))
        self.controls[name, "Apply"] = apply
        box.add(apply)
        slider.connect("value-changed", self.preview_speed, name)
        self.preview_speed(slider, name)

    def toggle_manual(self, button, name):
        self.panels[name].set_reveal_child(button.get_active())

    def preview_speed(self, slider, name):
        rpm = int(slider.get_value())
        level, estimate = hw.manual_target(name, rpm)
        percent = round(100 * (rpm - 1) / (hw.MANUAL_RPM[name][100] - 1))
        self.previews[name].set_text(f"{name} target  {rpm:,} rpm  ·  {percent}%")
        minimum = min(hw.MANUAL_RPM[name].values())
        text = "Apply Max" if level == 100 else f"Apply ≈{estimate:,} rpm"
        if rpm < minimum:
            text = f"Apply minimum ≈{minimum:,} rpm"
        self.controls[name, "Apply"].set_label(text)

    def change_mode(self, button, name, mode):
        if self.changing:
            return
        if isinstance(mode, int) and mode == hw.MANUAL_RPM[name][100]:
            mode = "Max"
        if isinstance(mode, str) and name != "CoolBoost":
            for fan in (("CPU", "GPU") if name == "Both" else (name,)):
                self.controls[fan, "Manual"].set_active(False)
        self.auto_started = None
        self.generation += 1
        self.changing = True
        for control in self.controls.values():
            control.set_sensitive(False)
        if self.turbo:
            self.turbo.set_sensitive(False)
            self.coolboost.set_sensitive(False)
        request = "Manual" if isinstance(mode, int) else mode
        self.feedback.set_text(f"Requesting {name} {request}…")
        self.mode_worker = Thread(target=self.write_mode, args=(name, mode))
        self.mode_worker.start()

    def write_mode(self, name, mode):
        try:
            if name == "CoolBoost":
                hw.set_coolboost(mode == "On")
                print("CoolBoost readback:", hw.coolboost_state(), hw.cooling_sample(), flush=True)
                GLib.idle_add(self.mode_done, f"CoolBoost {mode}.", name, mode)
                return
            if name == "Both":
                hw.set_turbo_fans(mode == "Max")
                print("Turbo fans:", hw.cooling_sample(), flush=True)
                message = f"Both fans set to {mode}."
            elif isinstance(mode, int):
                hw.set_manual(name, mode)
                _, estimate = hw.manual_target(name, mode)
                message = f"{name} Manual ≈{estimate:,} rpm. Auto resumes within 60 seconds."
            else:
                hw.set_fan_mode(name, mode)
                message = (f"{name} Auto selected. Checking both fans for {AUTO_OBSERVATION_SECONDS} seconds…"
                           if mode == "Auto" else f"{name} Max selected. Check the RPM below.")
            if name == "Both":
                if mode == "Max":
                    self.managed.update(("CPU", "GPU"))
                else:
                    self.managed.difference_update(("CPU", "GPU"))
            elif mode == "Auto":
                self.managed.discard(name)
                held = hw.held_fan()
                if held:
                    self.managed.add(held)
                    message = f"{name} Auto selected. Holding {held} near its previous speed for up to 55 seconds."
            else:
                self.managed.add(name)
        except (OSError, ValueError) as error:
            message = f"Check fan readings. {name} request failed ({error})."
            print(message, flush=True)
            mode = None
        GLib.idle_add(self.mode_done, message, name, mode)

    def mode_done(self, message, name, mode):
        self.generation += 1
        if mode == "Auto":
            self.auto_started = monotonic()
            self.saw_zero = False
        self.feedback.set_text(message)
        self.changing = False
        self.refresh()
        return False

    def apply_colors(self, button):
        colors = []
        for picker in self.colors:
            c = picker.get_rgba()
            colors.append(bytes(round(v * 255) for v in (c.red, c.green, c.blue)).hex())
        try:
            hw.set_colors(colors)
            self.message.set_text("Colors sent. Check the keyboard to confirm.")
        except (OSError, ValueError) as error:
            self.message.set_text(f"Lighting update incomplete. {error}")

    def refresh(self):
        if not self.busy:
            self.busy = True
            Thread(target=self.sample, args=(self.generation,), daemon=True).start()
        return True

    def sample(self, generation):
        state = hw.coolboost_state() if self.turbo else None
        GLib.idle_add(self.display, generation, hw.temperatures(), *hw.fan_status(), hw.SYSFS.is_dir(), state)

    def display(self, generation, temps, fans, warning, loaded, cool=None):
        # A read started before a mode change can arrive after confirmation.
        if generation != self.generation:
            self.busy = False
            self.refresh()
            return False
        for name, (value, source) in temps.items():
            first, second = self.temps[name]
            first.set_text(value)
            second.set_text(source)
        for name, widget in self.fans.items():
            widget.set_visible(name in fans)
            widget.set_text(f"{name}   {fans.get(name, '—')}")
        if not self.changing:
            ended = {name for name in self.managed
                     if fans.get(name, "").startswith("Auto · ")}
            if ended:
                self.managed -= ended
                self.auto_started = monotonic()
                self.saw_zero = False
                self.feedback.set_text(f"{' and '.join(sorted(ended))} returned to Auto. Monitoring Auto recovery.")
        if self.turbo:
            both_auto = all(fans.get(n, "").startswith("Auto · ") for n in ("CPU", "GPU"))
            both_max = all(fans.get(n, "").startswith("Max · ") for n in ("CPU", "GPU"))
            self.cool_target = "Off" if cool else "On"
            ready = (not warning or cool is False) and all(
                " rpm" in fans.get(n, "") for n in ("CPU", "GPU"))
            if cool is None:
                title = "CoolBoost unavailable"
            elif not both_auto:
                title = "Requires Auto"
            elif not ready:
                title = "Waiting for RPM"
            else:
                title = "Disable" if cool else "Enable"
            if cool is not None:
                title = f"CoolBoost {'on' if cool else 'off'} · {title}"
            self.coolboost.set_label(title)
            self.coolboost.set_sensitive(loaded and not self.changing and both_auto
                                         and ready and cool is not None)
            self.turbo_target = "Auto" if both_max else "Max"
            self.turbo.set_label("Both to Auto" if both_max else "Turbo fans")
            self.turbo.set_sensitive(loaded and not self.changing and (both_auto or both_max))
        for (name, mode), control in self.controls.items():
            current = fans.get(name, "")
            if mode == "Manual":
                allowed = self.manual_available
            elif mode == "Apply":
                allowed = (self.manual_available and " rpm" in current
                           and not current.endswith("· 0 rpm")
                           and current.startswith(("Auto · ", "Manual · ", "Hold · ", "Max · ")))
            elif mode == "Auto":
                allowed = not current.startswith("Auto · ")
            else:
                allowed = current.startswith(("Auto · ", "Manual · ", "Hold · "))
            control.set_sensitive(loaded and not self.changing and allowed)
        if self.auto_started is not None:
            elapsed = monotonic() - self.auto_started
            if elapsed <= AUTO_OBSERVATION_SECONDS:
                print(f"After Auto +{elapsed:.1f}s", fans, temps, flush=True)
            positive = not warning and all(" rpm" in fans.get(k, "") for k in ("CPU", "GPU"))
            # Stop verbose logging after a minute. Auto can stay at zero
            # longer, so keep the feedback live until both readings return.
            if not positive:
                self.saw_zero = True
                if elapsed >= AUTO_OBSERVATION_SECONDS:
                    self.feedback.set_text("Rotation unconfirmed. Check airflow and temperatures.")
                elif warning and all(fans.get(n, "").startswith("Auto · ") for n in ("CPU", "GPU")):
                    self.feedback.set_text("Auto is active. Firmware controls when the fans spin up.")
                else:
                    self.feedback.set_text("Waiting for RPM readings. Max remains available.")
            elif self.saw_zero:
                self.feedback.set_text(f"Both fans reported positive RPM again at +{elapsed:.1f}s.")
                self.saw_zero = False
            if positive and elapsed >= AUTO_OBSERVATION_SECONDS:
                self.feedback.set_text(f"Both fans reported positive RPM at +{elapsed:.1f}s.")
                self.auto_started = None
        self.note.set_text(warning or "Acer WMI readings · Refresh every 2 s"
                           if loaded else "Load predator_sensei for fan readings.")
        self.busy = False
        return False

    def close_dashboard(self, window):
        if self.tray:
            self.tray.icon.set_visible(False)
        self.quick_keys.close()
        GLib.source_remove(self.timer)
        # A reused module stays loaded, so its unload hook won't run here.
        if self.mode_worker:
            self.mode_worker.join()
        for name in sorted(self.managed):
            try:
                hw.release_fan(name)
            except OSError as error:
                print(f"WARNING: {name} Auto unconfirmed ({error}). Check fan status.", flush=True)



def run(start_hidden=False):
    if not Gtk.init_check()[0]:
        raise OSError("Open the dashboard from a graphical desktop session")
    app = Gtk.Application(application_id="io.github.StellarStoic.PredatorSensei")

    def activate(application):
        windows = application.get_windows()
        if windows:
            windows[0].present()
            return
        window = Dashboard(application)
        window.get_child().show_all()
        if start_hidden:
            # Give Cinnamon time to start its tray at login.
            GLib.timeout_add_seconds(12, window.tray.check_panel)
        else:
            window.present()
        GLib.unix_signal_add(GLib.PRIORITY_DEFAULT, 15, window.destroy)

    app.connect("activate", activate)
    app.run(["sensei"])
