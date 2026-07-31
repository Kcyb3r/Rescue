import gi
gi.require_version('Gtk', '4.0')
gi.require_version('Adw', '1')
from gi.repository import Gtk, Adw, Gio, GLib

from .socket_client import SocketClient
from .state import AppState
from .dashboard import DashboardTab
from .processes import ProcessesTab
from .history import HistoryTab
from .settings import SettingsTab


class RescueWindow(Adw.ApplicationWindow):
    def __init__(self, **kwargs):
        super().__init__(**kwargs)
        self.set_title("RESCUE")
        self.set_default_size(800, 600)

        self.state = AppState()
        self.socket_client = SocketClient(self.state)
        self.socket_client.connect('connected', self._on_connected)
        self.socket_client.connect('disconnected', self._on_disconnected)
        self.socket_client.connect('state-update', self._on_state_update)
        self.socket_client.connect('event-received', self._on_event_received)

        self._build_ui()
        self._update_disconnected_state()
        self.socket_client.start()

    def _build_ui(self):
        toolbar_view = Adw.ToolbarView()

        header = Adw.HeaderBar()
        toolbar_view.add_top_bar(header)

        switcher = Adw.ViewSwitcher()
        switcher.set_policy(Adw.ViewSwitcherPolicy.WIDE)
        switcher.set_stack(None)

        toolbar_view.add_top_bar(switcher)

        stack = Adw.ViewStack()
        switcher.set_stack(stack)

        self.dashboard = DashboardTab(self.state)
        self.processes = ProcessesTab(self.state, self.socket_client)
        self.history = HistoryTab(self.state)
        self.settings = SettingsTab(self.state, self.socket_client)

        stack.add_titled_with_icon(self.dashboard, None, "Dashboard", "weather-clear-symbolic")
        stack.add_titled_with_icon(self.processes, None, "Processes", "system-monitor-symbolic")
        stack.add_titled_with_icon(self.history, None, "History", "document-open-recent-symbolic")
        stack.add_titled_with_icon(self.settings, None, "Settings", "emblem-system-symbolic")

        self._stack = stack
        self._switcher = switcher

        self._disconnected_banner = Adw.Banner()
        self._disconnected_banner.set_title("RESCUE service isn't running")
        self._disconnected_banner.set_button_label("Start service")
        self._disconnected_banner.connect("button-clicked", self._on_start_service)
        self._disconnected_banner.set_revealed(True)

        main_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        main_box.append(self._disconnected_banner)
        main_box.append(stack)

        toolbar_view.set_content(main_box)
        self.set_content(toolbar_view)

    def _on_connected(self, client):
        GLib.idle_add(self._update_connected_state)

    def _on_disconnected(self, client):
        GLib.idle_add(self._update_disconnected_state)

    def _on_state_update(self, client, data):
        GLib.idle_add(self._apply_state, data)

    def _on_event_received(self, client, event):
        GLib.idle_add(self._apply_event, event)

    def _update_connected_state(self):
        self._disconnected_banner.set_revealed(False)

    def _update_disconnected_state(self):
        self._disconnected_banner.set_revealed(True)

    def _apply_state(self, data):
        self.state.update_from_daemon(data)
        self.dashboard.refresh()
        self.processes.refresh()

    def _apply_event(self, event):
        self.state.add_event(event)
        self.history.refresh()

    def _on_start_service(self, banner):
        import subprocess, os
        script_dir = os.path.dirname(os.path.abspath(__file__))
        project_root = os.path.normpath(os.path.join(script_dir, '..', '..'))
        daemon = os.path.join(project_root, 'rescue')
        if not os.path.isfile(daemon):
            daemon = os.path.join(script_dir, '..', '..', 'rescue')
            daemon = os.path.normpath(daemon)
        if os.path.isfile(daemon):
            subprocess.Popen([os.path.abspath(daemon)], start_new_session=True)
        else:
            subprocess.Popen(['rescue'], start_new_session=True)
        GLib.timeout_add(3000, self._reconnect_after_start)

    def _reconnect_after_start(self):
        self.socket_client.reconnect()
        return False
