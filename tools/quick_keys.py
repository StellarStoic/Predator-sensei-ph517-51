# SPDX-License-Identifier: GPL-2.0-or-later
"""Predator macro keys. Only consume the dedicated WMI event node."""
import json
import os
import sys
from pathlib import Path

import gi

gi.require_version("Gtk", "3.0")
from gi.repository import Gio, GLib, Gtk, Pango

try:
    from gi.repository import GioUnix, GLibUnix
except ImportError:  # Older PyGObject
    GioUnix = Gio
    GLibUnix = None

import hardware as hw

BANKS = ("Red", "Blue", "Green")
# Physical P LEDs observed on PH517-51 BIOS V1.16, independent of UI order.
BANK_BY_ID = {0: None, 1: "Blue", 2: "Green", 3: "Red"}
CONFIG = Path(GLib.get_user_config_dir()) / "predator-sensei" / "quick-keys.json"


def assignments(path):
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError:
        return {}
    if not isinstance(data, dict):
        raise ValueError("Invalid quick key configuration")
    slots = {f"{bank}-{n}" for bank in BANKS for n in range(1, 6)}
    return {slot: app for slot, app in data.items()
            if isinstance(app, str) and app.endswith(".desktop") and "/" not in app
            and "\0" not in app and slot in slots}


def save(path, data):
    path.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    GLib.file_set_contents(str(path), json.dumps(data, indent=2, sort_keys=True).encode())


def event(raw):
    sequence, bank, number = map(int, raw.split())
    if sequence < 0 or not 0 <= bank <= 3 or not 0 <= number <= 5:
        raise ValueError("Invalid quick key")
    return sequence, BANK_BY_ID[bank], number


def launch(app_id):
    # WMI notifications also arrive while the desktop is locked.
    bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
    service = "org.cinnamon.ScreenSaver"
    active, = bus.call_sync(service, "/org/cinnamon/ScreenSaver", service, "GetActive",
                            None, GLib.VariantType.new("(b)"), Gio.DBusCallFlags.NO_AUTO_START,
                            500, None).unpack()
    if active:
        raise ValueError("Desktop locked")
    app = GioUnix.DesktopAppInfo.new(app_id)
    if not app or not app.should_show():
        raise ValueError("Choose an installed application")
    # Redirect only spawned apps. Sensor diagnostics still use our terminal.
    flags = GLib.SpawnFlags
    quiet = flags.SEARCH_PATH | flags.STDOUT_TO_DEV_NULL | flags.STDERR_TO_DEV_NULL
    if not app.launch_uris_as_manager([], None, quiet, None, None, None, None):
        raise ValueError(f"Could not launch {app_id}")


class QuickKeys:
    def __init__(self, window, row):
        self.window = window
        self.fd = self.watch = None
        self.status = Gtk.Label(xalign=0)
        self.status.set_ellipsize(Pango.EllipsizeMode.END)
        row.pack_start(self.status, True, True, 0)
        button = Gtk.Button(label="Configure P + 1–5")
        button.connect("clicked", self.configure)
        row.pack_end(button, False, False, 0)
        try:
            self.fd = os.open(hw.SYSFS / "quick_key", os.O_RDONLY | os.O_CLOEXEC)
            self.sequence, bank, _ = self.read()
            self.status.set_text(f"{bank} bank active" if bank else "Press P to select a color bank.")
            watch_fd = GLibUnix.fd_add_full if GLibUnix else GLib.unix_fd_add_full
            self.watch = watch_fd(
                GLib.PRIORITY_DEFAULT, self.fd, GLib.IO_PRI | GLib.IO_ERR | GLib.IO_HUP, self.receive)
        except (OSError, ValueError):
            self.close()
            self.status.set_text("Quick keys unavailable · You can still assign apps.")

    def read(self):
        return event(os.pread(self.fd, 80, 0))

    def close(self):
        if self.watch is not None:
            GLib.source_remove(self.watch)
            self.watch = None
        if self.fd is not None:
            os.close(self.fd)
            self.fd = None

    def receive(self, fd, condition):
        try:
            sequence, bank, number = self.read()
        except (OSError, ValueError):
            self.watch = None
            self.close()
            self.status.set_text("Quick key listener disconnected.")
            return False
        if sequence == self.sequence:
            return True
        self.sequence = sequence
        if not bank:
            self.status.set_text("Press P to select a color bank first.")
        elif not number:
            self.status.set_text(f"{bank} bank active")
        else:
            slot = f"{bank}-{number}"
            try:
                app_id = assignments(CONFIG).get(slot)
                if app_id:
                    launch(app_id)
                self.status.set_text(f"{slot} · {app_id or 'Unassigned'}")
            except (GLib.Error, OSError, ValueError, TypeError) as error:
                self.status.set_text(f"{slot} · {error}")
                print(f"Quick keys · {slot} · {error}", file=sys.stderr, flush=True)
        return True

    def configure(self, button):
        try:
            current = assignments(CONFIG)
        except (ValueError, OSError) as error:
            self.status.set_text(f"Cannot read assignments · {error}")
            return
        dialog = Gtk.Dialog(title="Predator quick keys", transient_for=self.window, modal=True)
        dialog.add_buttons("Cancel", Gtk.ResponseType.CANCEL, "Save", Gtk.ResponseType.OK)
        grid = Gtk.Grid(column_spacing=12, row_spacing=10, margin=18)
        dialog.get_content_area().add(grid)
        grid.attach(Gtk.Label(label="Press P to switch colors. Choose an app for each dedicated button."), 0, 0, 4, 1)
        apps = sorted((app for app in Gio.AppInfo.get_all() if app.get_id() and app.should_show()),
                      key=lambda app: app.get_display_name().casefold())
        choices = {}
        for n in range(1, 6):
            grid.attach(Gtk.Label(label=str(n)), 0, n + 1, 1, 1)
        for column, (bank, color) in enumerate(zip(BANKS, ("#ff6666", "#619cff", "#53ce87")), 1):
            title = Gtk.Label()
            title.set_markup(f'<span foreground="{color}">●</span> <b>{bank}</b>')
            grid.attach(title, column, 1, 1, 1)
            for n in range(1, 6):
                slot = f"{bank}-{n}"
                choice = Gtk.ComboBoxText()
                choice.get_accessible().set_name(slot)
                choice.append("", "Unassigned")
                for app in apps:
                    choice.append(app.get_id(), app.get_display_name())
                renderer = choice.get_cells()[0]
                renderer.set_property("ellipsize", Pango.EllipsizeMode.END)
                renderer.set_property("width-chars", 20)
                if not choice.set_active_id(current.get(slot, "")):
                    choice.append(current[slot], "Missing · " + current[slot])
                    choice.set_active_id(current[slot])
                choices[slot] = choice
                grid.attach(choice, column, n + 1, 1, 1)
        dialog.show_all()
        if dialog.run() == Gtk.ResponseType.OK:
            try:
                save(CONFIG, {slot: c.get_active_id() for slot, c in choices.items() if c.get_active_id()})
                self.status.set_text("Assignments saved. Press P to select a bank."
                                     if self.watch else "Saved · Quick key listener unavailable.")
            except (OSError, GLib.Error) as error:
                self.status.set_text(f"Cannot save assignments · {error}")
        dialog.destroy()
