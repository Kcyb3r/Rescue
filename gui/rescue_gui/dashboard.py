import gi
gi.require_version('Gtk', '4.0')
gi.require_version('Adw', '1')
from gi.repository import Gtk, Adw, Gdk, GLib
import math


def _risk_color(risk, pct):
    if risk == 'critical' or pct > 90:
        return '#e5534b'
    elif risk == 'warning' or pct > 85:
        return '#e5a54b'
    elif risk == 'elevated' or pct > 70:
        return '#d4a74b'
    return '#57b457'


def _risk_label(risk):
    return {'low': 'Stable', 'elevated': 'Elevated', 'warning': 'Warning', 'critical': 'Critical'}.get(risk, 'Stable')


def _risk_message(risk, eta_seconds, ram_pct):
    if risk == 'critical':
        if eta_seconds:
            return f"Memory critically high. System may freeze imminently."
        return "Memory critically high. Taking action now."
    if risk == 'warning':
        if eta_seconds:
            return f"Memory usage is high. Estimated {int(eta_seconds)}s until critical if this continues."
        return "Memory usage is high. Monitoring closely."
    if risk == 'elevated':
        return "Memory usage is elevated. Watching for further increases."
    return "System memory is within normal range."


class CircularGauge(Gtk.DrawingArea):
    def __init__(self, label="RAM", size=120):
        super().__init__()
        self._label = label
        self._value = 0.0
        self._subtitle = ""
        self.set_size_request(size, size)
        self.set_draw_func(self._draw)

    def set_value(self, v):
        self._value = max(0, min(100, v))
        self.queue_draw()

    def set_subtitle(self, text):
        self._subtitle = text
        self.queue_draw()

    def _draw(self, area, cr, width, height):
        cx, cy = width / 2, height / 2
        radius = min(width, height) / 2 - 8

        bg_r, bg_g, bg_b = 0.2, 0.2, 0.2
        cr.set_source_rgb(bg_r, bg_g, bg_b)
        cr.arc(cx, cy, radius, 0, 2 * math.pi)
        cr.set_line_width(10)
        cr.stroke()

        pct = self._value / 100.0
        if pct > 0.9:
            r, g, b = 0.90, 0.33, 0.29
        elif pct > 0.7:
            r, g, b = 0.90, 0.65, 0.29
        else:
            r, g, b = 0.34, 0.71, 0.34

        cr.set_source_rgb(r, g, b)
        cr.arc(cx, cy, radius, -math.pi / 2, -math.pi / 2 + 2 * math.pi * pct)
        cr.set_line_width(10)
        cr.set_line_cap(1)
        cr.stroke()

        cr.set_source_rgb(1.0, 1.0, 1.0)
        cr.select_font_face("sans-serif", 0, 0)
        cr.set_font_size(22)
        text = f"{self._value:.0f}%"
        ext = cr.text_extents(text)
        cr.move_to(cx - ext.width / 2, cy + ext.height / 3)
        cr.show_text(text)

        cr.set_font_size(11)
        ext2 = cr.text_extents(self._label)
        cr.move_to(cx - ext2.width / 2, cy + radius / 2 + 8)
        cr.show_text(self._label)

        if self._subtitle:
            cr.set_font_size(9)
            cr.set_source_rgb(0.7, 0.7, 0.7)
            ext3 = cr.text_extents(self._subtitle)
            cr.move_to(cx - ext3.width / 2, cy + radius / 2 + 22)
            cr.show_text(self._subtitle)


class DashboardTab(Gtk.Box):
    def __init__(self, state):
        super().__init__(orientation=Gtk.Orientation.VERTICAL, spacing=12)
        self._state = state
        self.set_margin_top(24)
        self.set_margin_bottom(24)
        self.set_margin_start(24)
        self.set_margin_end(24)

        self._disconnected_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        self._disconnected_box.set_halign(Gtk.Align.CENTER)
        self._disconnected_box.set_valign(Gtk.Align.CENTER)
        icon = Gtk.Image.new_from_icon_name("dialog-warning-symbolic")
        icon.set_pixel_size(64)
        self._disconnected_box.append(icon)
        lbl = Gtk.Label(label="Waiting for RESCUE daemon...")
        lbl.add_css_class("dim-label")
        self._disconnected_box.append(lbl)

        self._live_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=16)
        self._live_box.set_halign(Gtk.Align.CENTER)

        self._risk_badge = Gtk.Label()
        self._risk_badge.add_css_class("title-2")
        self._live_box.append(self._risk_badge)

        self._risk_msg = Gtk.Label()
        self._risk_msg.set_wrap(True)
        self._risk_msg.set_justify(Gtk.Justification.CENTER)
        self._risk_msg.add_css_class("body")
        self._live_box.append(self._risk_msg)

        gauges_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=32)
        gauges_box.set_halign(Gtk.Align.CENTER)

        self._ram_gauge = CircularGauge("RAM")
        self._swap_gauge = CircularGauge("Swap")
        self._cpu_gauge = CircularGauge("CPU")
        gauges_box.append(self._ram_gauge)
        gauges_box.append(self._swap_gauge)
        gauges_box.append(self._cpu_gauge)

        self._live_box.append(gauges_box)

        self.append(self._disconnected_box)
        self.append(self._live_box)

    def refresh(self):
        if not self._state.connected:
            self._disconnected_box.set_visible(True)
            self._live_box.set_visible(False)
            return

        self._disconnected_box.set_visible(False)
        self._live_box.set_visible(True)

        self._ram_gauge.set_value(self._state.ram_pct)
        self._ram_gauge.set_subtitle(f"{self._state.ram_used_gb:.1f} / {self._state.ram_total_gb:.1f} GB")
        self._swap_gauge.set_value(self._state.swap_pct)
        self._swap_gauge.set_subtitle(f"{self._state.swap_used_gb:.1f} / {self._state.swap_total_gb:.1f} GB")
        self._cpu_gauge.set_value(self._state.cpu_pct)

        color = _risk_color(self._state.risk, self._state.ram_pct)
        label = _risk_label(self._state.risk)
        if self._state.risk not in ('low', 'elevated') and self._state.eta_seconds:
            label += f" — ETA {int(self._state.eta_seconds)}s"
        self._risk_badge.set_markup(f'<span foreground="{color}"><b>{label}</b></span>')

        msg = _risk_message(self._state.risk, self._state.eta_seconds, self._state.ram_pct)
        self._risk_msg.set_text(msg)
