import time
from dataclasses import dataclass, field
from typing import Optional


@dataclass
class ProcessEntry:
    pid: int = 0
    name: str = ""
    ram_mb: float = 0.0
    priority: str = "middle"
    idle_seconds: float = 0.0
    score: float = 0.0


@dataclass
class EventEntry:
    ts: str = ""
    action: str = ""
    pid: int = 0
    name: str = ""
    reason: str = ""


class AppState:
    def __init__(self):
        self.connected = False
        self.ram_pct = 0.0
        self.swap_pct = 0.0
        self.cpu_pct = 0.0
        self.ram_used_gb = 0.0
        self.ram_total_gb = 0.0
        self.swap_used_gb = 0.0
        self.swap_total_gb = 0.0
        self.risk = "low"
        self.eta_seconds = None
        self.processes = []
        self.events = []
        self.thresholds = {
            'watch_pct': 90.0,
            'predict_pct': 97.0,
            'act_pct': 99.0,
        }
        self.always_ask = False

    def update_from_daemon(self, data):
        self.connected = True
        self.ram_pct = data.get('ram_pct', 0.0)
        self.swap_pct = data.get('swap_pct', 0.0)
        self.cpu_pct = data.get('cpu_pct', 0.0)
        self.ram_used_gb = data.get('ram_used_gb', 0.0)
        self.ram_total_gb = data.get('ram_total_gb', 0.0)
        self.swap_used_gb = data.get('swap_used_gb', 0.0)
        self.swap_total_gb = data.get('swap_total_gb', 0.0)
        self.risk = data.get('risk', 'low')
        self.eta_seconds = data.get('eta_seconds')

        self.processes = []
        for p in data.get('processes', []):
            self.processes.append(ProcessEntry(
                pid=p.get('pid', 0),
                name=p.get('name', ''),
                ram_mb=p.get('ram_mb', 0.0),
                priority=p.get('priority', 'middle'),
                idle_seconds=p.get('idle_seconds', 0),
                score=p.get('score', 0),
            ))

    def add_event(self, event):
        entry = EventEntry(
            ts=event.get('ts', ''),
            action=event.get('action', ''),
            pid=event.get('pid', 0),
            name=event.get('name', ''),
            reason=event.get('reason', ''),
        )
        self.events.insert(0, entry)
        if len(self.events) > 500:
            self.events = self.events[:500]
