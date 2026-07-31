import gi
gi.require_version('Gtk', '4.0')
gi.require_version('Adw', '1')
from gi.repository import Gtk, Adw, GLib


class SettingsTab(Adw.PreferencesPage):
    def __init__(self, state, client):
        super().__init__()
        self._state = state
        self._client = client

        thresh_group = Adw.PreferencesGroup(title="Thresholds")
        self.add(thresh_group)

        self._watch_row = self._make_slider("Watch threshold", "RAM % to start monitoring closely", 70, 99, 90, self._on_watch_changed)
        thresh_group.add(self._watch_row)

        self._predict_row = self._make_slider("Predict threshold", "RAM % to trigger prediction engine", 80, 100, 97, self._on_predict_changed)
        thresh_group.add(self._predict_row)

        self._act_row = self._make_slider("Act threshold", "RAM % to take immediate action", 90, 100, 99, self._on_act_changed)
        thresh_group.add(self._act_row)

        safety_group = Adw.PreferencesGroup(title="Safety")
        self.add(safety_group)

        self._ask_switch = Adw.SwitchRow(title="Ask before closing anything")
        self._ask_switch.set_active(state.always_ask)
        self._ask_switch.connect("notify::active", self._on_ask_changed)
        safety_group.add(self._ask_switch)

        about_group = Adw.PreferencesGroup(title="About")
        self.add(about_group)

        status_row = Adw.ActionRow(title="Daemon connection")
        self._status_label = Gtk.Label(label="Disconnected")
        self._status_label.add_css_class("dim-label")
        status_row.add_suffix(self._status_label)
        about_group.add(status_row)

        ver_row = Adw.ActionRow(title="RESCUE version")
        ver_label = Gtk.Label(label="0.1.0")
        ver_label.add_css_class("dim-label")
        ver_row.add_suffix(ver_label)
        about_group.add(ver_row)

    def _make_slider(self, title, subtitle, min_val, max_val, default, callback):
        row = Adw.ActionRow(title=title, subtitle=subtitle)
        scale = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, min_val, max_val, 1)
        scale.set_value(default)
        scale.set_size_request(200, -1)
        scale.connect("value-changed", callback)
        row.add_suffix(scale)
        return row

    def _on_watch_changed(self, scale):
        val = scale.get_value()
        self._state.thresholds['watch_pct'] = val
        self._client.send_command({
            'type': 'command', 'action': 'set_threshold',
            'key': 'watch_pct', 'value': val
        })

    def _on_predict_changed(self, scale):
        val = scale.get_value()
        self._state.thresholds['predict_pct'] = val
        self._client.send_command({
            'type': 'command', 'action': 'set_threshold',
            'key': 'predict_pct', 'value': val
        })

    def _on_act_changed(self, scale):
        val = scale.get_value()
        self._state.thresholds['act_pct'] = val
        self._client.send_command({
            'type': 'command', 'action': 'set_threshold',
            'key': 'act_pct', 'value': val
        })

    def _on_ask_changed(self, switch, pspec):
        val = switch.get_active()
        self._state.always_ask = val
        self._client.send_command({
            'type': 'command', 'action': 'set_confirm_mode', 'value': val
        })
