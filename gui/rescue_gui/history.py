import gi
gi.require_version('Gtk', '4.0')
gi.require_version('Adw', '1')
from gi.repository import Gtk, Adw, GLib


ACTION_LABELS = {
    'notify':         ('Notification sent', 'dialog-information-symbolic'),
    'suspend':        ('Suspended', 'media-playback-pause-symbolic'),
    'close':          ('Closed', 'window-close-symbolic'),
    'leak_detected':  ('Leak detected', 'dialog-warning-symbolic'),
}


class HistoryTab(Gtk.Box):
    def __init__(self, state):
        super().__init__(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        self._state = state
        self._filter = "all"
        self._filter_buttons = []
        self._ready = False

        self._scroll = Gtk.ScrolledWindow()
        self._scroll.set_vexpand(True)
        self._scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)

        self._list_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        self._scroll.set_child(self._list_box)

        self._empty_label = Gtk.Label(label="No events recorded yet.")
        self._empty_label.add_css_class("dim-label")
        self._empty_label.set_valign(Gtk.Align.CENTER)
        self._empty_label.set_vexpand(True)

        filter_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=4)
        filter_box.set_margin_top(12)
        filter_box.set_margin_bottom(8)
        filter_box.set_margin_start(12)
        filter_box.set_margin_end(12)

        for label, key in [("All", "all"), ("Notifications", "notify"),
                           ("Suspends", "suspend"), ("Closes", "close"),
                           ("Leaks", "leak_detected")]:
            btn = Gtk.ToggleButton(label=label)
            btn._filter_key = key
            btn.connect("toggled", self._on_filter_toggled, key)
            self._filter_buttons.append(btn)
            filter_box.append(btn)

        self.append(filter_box)
        self.append(self._scroll)

        self._filter_buttons[0].set_active(True)
        self._ready = True

    def _on_filter_toggled(self, btn, key):
        if not self._ready:
            return
        if btn.get_active():
            self._filter = key
            for b in self._filter_buttons:
                if b is not btn:
                    b.set_active(False)
            self.refresh()

    def refresh(self):
        if not self._ready:
            return

        while True:
            child = self._list_box.get_first_child()
            if child is None:
                break
            self._list_box.remove(child)

        events = self._state.events
        if self._filter != "all":
            events = [e for e in events if e.action == self._filter]

        if not events:
            self._list_box.append(self._empty_label)
            return

        for event in events:
            row = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
            row.set_margin_top(6)
            row.set_margin_bottom(6)
            row.set_margin_start(12)
            row.set_margin_end(12)

            header = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)

            icon_name, label_text = ACTION_LABELS.get(event.action, ('dialog-information-symbolic', event.action.title()))
            icon = Gtk.Image.new_from_icon_name(icon_name)
            icon.set_pixel_size(16)
            header.append(icon)

            ts_label = Gtk.Label(label=event.ts[:19] if event.ts else "")
            ts_label.add_css_class("dim-label")
            ts_label.add_css_class("caption")
            ts_label.set_xalign(0)
            header.append(ts_label)

            spacer = Gtk.Label()
            spacer.set_hexpand(True)
            header.append(spacer)

            action_label = Gtk.Label()
            action_label.set_xalign(1)
            action_label.add_css_class("body")
            if event.action == 'leak_detected':
                action_label.set_markup(f"<b>Possible leak</b> in {event.name} (PID {event.pid})")
            else:
                action_label.set_text(f"{label_text} {event.name} (PID {event.pid})")
            header.append(action_label)

            row.append(header)

            if event.reason:
                reason_label = Gtk.Label(label=f"  {event.reason}")
                reason_label.set_xalign(0)
                reason_label.set_wrap(True)
                reason_label.add_css_class("caption")
                reason_label.add_css_class("dim-label")
                row.append(reason_label)

            self._list_box.append(row)
