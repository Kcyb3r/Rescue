#!/usr/bin/env python3
import sys
import os

os.environ['G_MESSAGES_DEBUG'] = 'none'
os.environ['GTK_DEBUG'] = ''

# Adwaita warns if gtk-application-prefer-dark-theme is set system-wide
# We suppress by filtering GLib warnings before any imports
import gi
gi.require_version('Gtk', '4.0')
gi.require_version('Adw', '1')

from gi.repository import Gtk, Gio, GLib, Adw

# Filter out Adwaita dark-theme warnings
def _log_filter(log_domain, log_level, message, user_data=None):
    if log_domain == 'Adwaita':
        return GLib.LogWriterOutput.HANDLED
    return GLib.LogWriterOutput.UNHANDLED

GLib.log_set_writer_func(_log_filter)

from rescue_gui import RescueApp

def main():
    app = RescueApp()
    return app.run(sys.argv)

if __name__ == '__main__':
    sys.exit(main())
