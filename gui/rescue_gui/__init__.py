import gi
gi.require_version('Gtk', '4.0')
gi.require_version('Adw', '1')
from gi.repository import Gtk, Adw, Gio

from .window import RescueWindow


class RescueApp(Adw.Application):
    def __init__(self):
        super().__init__(application_id='com.rescue.app',
                         flags=Gio.ApplicationFlags.FLAGS_NONE)

    def do_startup(self):
        Adw.Application.do_startup(self)
        Adw.StyleManager.get_default().set_color_scheme(
            Adw.ColorScheme.PREFER_DARK
        )

    def do_activate(self):
        win = RescueWindow(application=self)
        win.present()
