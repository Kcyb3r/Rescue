import gi
gi.require_version('Gtk', '4.0')
gi.require_version('Adw', '1')
from gi.repository import Gtk, Adw, GLib, Gio


PRIORITY_COLORS = {
    'never_close': ('#888888', 'Never Close'),
    'middle':      ('#4a9ede', 'Middle'),
    'close_first': ('#e5894b', 'Close First'),
}


def _format_idle(seconds):
    if seconds < 60:
        return f"{int(seconds)}s"
    if seconds < 3600:
        return f"{int(seconds / 60)}m"
    return f"{seconds / 3600:.1f}h"


class ProcessRow(Gtk.Box):
    def __init__(self, proc, client):
        super().__init__(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        self._proc = proc
        self._client = client
        self.set_margin_top(4)
        self.set_margin_bottom(4)
        self.set_margin_start(8)
        self.set_margin_end(8)

        info_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        info_box.set_hexpand(True)

        name_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        name_label = Gtk.Label(label=proc.name)
        name_label.set_xalign(0)
        name_label.add_css_class("heading")
        name_box.append(name_label)

        color_hex, color_label = PRIORITY_COLORS.get(proc.priority, ('#888888', 'Unknown'))
        pill = Gtk.Label(label=f" {color_label} ")
        pill.add_css_class("caption")
        pill.set_markup(f'<span foreground="{color_hex}"><b> {color_label} </b></span>')
        name_box.append(pill)

        info_box.append(name_box)

        detail = Gtk.Label(
            label=f"PID {proc.pid}  ·  {proc.ram_mb:.0f} MB  ·  idle {_format_idle(proc.idle_seconds)}  ·  score {proc.score:.0f}"
        )
        detail.set_xalign(0)
        detail.add_css_class("dim-label")
        detail.add_css_class("caption")
        info_box.append(detail)

        self.append(info_box)

        btn_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=4)

        whitelist_btn = Gtk.Button.new_from_icon_name("emblem-ok-symbolic")
        whitelist_btn.set_tooltip_text("Whitelist (Never Close)")
        whitelist_btn.connect("clicked", self._on_whitelist)
        btn_box.append(whitelist_btn)

        suspend_btn = Gtk.Button.new_from_icon_name("media-playback-pause-symbolic")
        suspend_btn.set_tooltip_text("Suspend now")
        suspend_btn.connect("clicked", self._on_suspend)
        btn_box.append(suspend_btn)

        close_btn = Gtk.Button.new_from_icon_name("window-close-symbolic")
        close_btn.set_tooltip_text("Close now")
        close_btn.add_css_class("destructive-action")
        close_btn.connect("clicked", self._on_close)
        btn_box.append(close_btn)

        self.append(btn_box)

    def _on_whitelist(self, btn):
        self._client.send_command({
            'type': 'command', 'action': 'whitelist', 'pid': self._proc.pid
        })

    def _on_suspend(self, btn):
        self._client.send_command({
            'type': 'command', 'action': 'suspend_now', 'pid': self._proc.pid
        })

    def _on_close(self, btn):
        self._client.send_command({
            'type': 'command', 'action': 'close_now', 'pid': self._proc.pid
        })


class ProcessesTab(Gtk.Box):
    def __init__(self, state, client):
        super().__init__(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        self._state = state
        self._client = client

        header_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        header_box.set_margin_top(12)
        header_box.set_margin_bottom(8)
        header_box.set_margin_start(12)
        header_box.set_margin_end(12)

        title = Gtk.Label(label="Running Processes")
        title.add_css_class("title-3")
        title.set_xalign(0)
        header_box.append(title)

        sort_btn = Gtk.ToggleButton(label="Sort by RAM")
        sort_btn.set_active(True)
        sort_btn.connect("toggled", self._on_sort_toggled)
        header_box.append(sort_btn)

        self.append(header_box)

        self._scroll = Gtk.ScrolledWindow()
        self._scroll.set_vexpand(True)
        self._scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)

        self._list_box = Gtk.ListBox()
        self._list_box.set_selection_mode(Gtk.SelectionMode.NONE)
        self._scroll.set_child(self._list_box)
        self.append(self._scroll)

        self._sort_by_ram = True

    def _on_sort_toggled(self, btn):
        self._sort_by_ram = btn.get_active()
        self.refresh()

    def refresh(self):
        while True:
            row = self._list_box.get_row_at_index(0)
            if row is None:
                break
            self._list_box.remove(row)

        procs = list(self._state.processes)
        if self._sort_by_ram:
            procs.sort(key=lambda p: p.ram_mb, reverse=True)
        else:
            procs.sort(key=lambda p: p.score, reverse=True)

        for proc in procs:
            row = Gtk.ListBoxRow()
            row.set_child(ProcessRow(proc, self._client))
            self._list_box.append(row)
