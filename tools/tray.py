# SPDX-License-Identifier: GPL-2.0-or-later
"""Cinnamon/X11 notification area and per-user desktop login settings."""
from pathlib import Path

import gi

gi.require_version("Gtk", "3.0")
from gi.repository import GLib, Gtk

HERE = Path(__file__).resolve().parent
ICON = str(HERE / "predator-sensei.svg")
STARTUP = Path(GLib.get_user_config_dir()) / "autostart" / "predator-sensei.desktop"


def enabled():
    entry = GLib.KeyFile()
    try:
        entry.load_from_file(str(STARTUP), GLib.KeyFileFlags.NONE)
        return (not entry.get_boolean("Desktop Entry", "Hidden")
                and entry.get_boolean("Desktop Entry", "X-GNOME-Autostart-enabled"))
    except GLib.Error:
        return False


def set_enabled(active):
    # Quote a source checkout path too, including spaces and literal percent signs.
    executable = str(HERE / "sensei").replace("%", "%%")
    for character in ('\\', '"', '$', '`'):
        executable = executable.replace(character, '\\' + character)
    entry = GLib.KeyFile()
    for key, value in {"Name": "Predator Sensei", "Type": "Application",
                       "Icon": ICON, "Exec": f'"{executable}" gui --tray'}.items():
        entry.set_string("Desktop Entry", key, value)
    entry.set_boolean("Desktop Entry", "Hidden", not active)
    entry.set_boolean("Desktop Entry", "X-GNOME-Autostart-enabled", active)
    STARTUP.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    GLib.file_set_contents(str(STARTUP), entry.to_data()[0].encode())


class Tray:
    def __init__(self, window, bar):
        self.window = window
        self.icon = Gtk.StatusIcon.new_from_file(ICON)
        self.icon.set_title("Predator Sensei")
        self.icon.set_tooltip_text("Predator Sensei")
        self.icon.connect("activate", self.toggle)
        self.menu = Gtk.Menu()
        for title, action in (("Show dashboard", window.present),
                              ("About", window.show_about), ("Quit", window.destroy)):
            item = Gtk.MenuItem(label=title)
            item.connect("activate", lambda _, fn=action: fn())
            self.menu.append(item)
        self.menu.show_all()
        self.icon.connect("popup-menu", self.popup)
        self.icon.set_visible(True)
        startup = Gtk.CheckButton(label="Start in tray at login")
        startup.set_active(enabled())
        self.save_id = startup.connect("toggled", self.save)
        bar.pack_start(startup, False, False, 0)
        self.hide = Gtk.Button(label="Hide to tray")
        self.hide.connect("clicked", self.toggle)
        bar.pack_end(self.hide, False, False, 0)
        self.icon.connect("notify::embedded", self.update)
        self.update()

    def save(self, checkbox):
        try:
            set_enabled(checkbox.get_active())
        except (GLib.Error, OSError) as error:
            with checkbox.handler_block(self.save_id):
                checkbox.set_active(enabled())
            dialog = Gtk.MessageDialog(transient_for=self.window, modal=True,
                                       message_type=Gtk.MessageType.ERROR, buttons=Gtk.ButtonsType.OK,
                                       text="Unable to save startup preference")
            dialog.format_secondary_text(str(error))
            dialog.run()
            dialog.destroy()

    def toggle(self, *_):
        if self.window.get_visible() and self.icon.is_embedded():
            self.window.hide()
        else:
            self.window.present()

    def popup(self, icon, button, timestamp):
        self.menu.popup(None, None, Gtk.StatusIcon.position_menu, icon, button, timestamp)

    def update(self, *_):
        self.hide.set_sensitive(self.icon.is_embedded())

    def check_panel(self):
        if not self.icon.is_embedded():
            self.window.present()
        return False
