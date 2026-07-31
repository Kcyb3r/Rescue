# RESCUE

**Real-time Engine for System Crash and Usage Elimination**

RESCUE is a lightweight, predictive memory management daemon for Linux. Instead of reacting after the system is already freezing, RESCUE monitors memory trends in real-time and intervenes *before* a crash occurs.

## The Problem

Modern systems freeze or crash when:
- RAM hits critical thresholds
- Too many memory-intensive apps run simultaneously
- A memory leak slowly consumes available memory
- The OS begins excessive swapping/paging

Linux's OOM killer is **reactive** — it acts only after the system is already struggling, and often kills the wrong process (e.g., sshd instead of a runaway leak).

## The Solution

RESCUE replaces reactive handling with **predictive, priority-aware** intervention:

1. **Monitor** — polls `/proc` every 2 seconds for RAM, swap, CPU, per-process memory, and PSI (Pressure Stall Information)
2. **Predict** — uses moving average + linear regression to forecast RAM usage 20 seconds ahead
3. **Decide** — scores every running process using configurable weights (memory footprint, user activity, priority tier, idle time)
4. **Act** — escalates through levels: notify → suspend (SIGSTOP) → close (SIGTERM/SIGKILL)

## Architecture

```
┌────────────────────┐
│  Resource Monitor   │  polls RAM, swap, CPU, per-process memory
│  (every 2s)         │  via /proc + PSI
└─────────┬───────────┘
          │ metrics stream (event bus)
          ▼
┌────────────────────┐
│  Prediction Engine  │  moving average + linear regression
│                     │  over fixed-size ring buffers
└─────────┬───────────┘
          │ risk score + ETA-to-critical
          ▼
┌────────────────────┐
│  Decision Engine    │  configurable scoring formula
│                     │  priority tiers + whitelist/blacklist
└─────────┬───────────┘
          │ chosen action + target process
          ▼
┌────────────────────┐
│  Action Manager     │  notify → suspend → close
│                     │  escalating based on pressure
└────────────────────┘
```

## Build & Run

```bash
# Build
make

# Run with default config (foreground)
./rescue

# Run as a background daemon
./rescue -d

# Run with custom config
./rescue -c /path/to/rescue.toml

# Run tests
make test
```

## CLI Options

```
Usage: rescue [-c config.toml] [-l logpath] [-d] [-v] [-q] [--version] [-h]
  -c <path>                Config file (default: rescue.toml)
  -l <path>                Log file (default: ~/.local/share/rescue/rescue.log)
  -d, --daemon             Daemonize (fork to background)
  -v, --verbose            Increase verbosity
  -q, --quiet              Decrease verbosity
  --status                 Print whether the daemon is running
  --install-autostart      Install XDG autostart entry (login autostart)
  --remove-autostart       Remove the XDG autostart entry
  --install-service        Install a systemd user unit (rescue.service)
  --remove-service         Remove the systemd user unit
  --version                Print version
  -h, --help               This help
```

**Single-instance enforcement** — only one daemon may run at a time. A flock
lock at `$XDG_RUNTIME_DIR/rescue.lock` is acquired before daemonizing; a second
instance exits immediately with rc=1. The lock is released on shutdown (clean or
otherwise, since the kernel drops flock when the fd closes).

**Autostart** — use `--install-autostart` to start RESCUE at login via an XDG
`.desktop` entry, or `--install-service` to manage it as a systemd user unit
(`systemctl --user enable --now rescue`). Both have matching `--remove-*` flags.

**Runtime files** (in `$XDG_RUNTIME_DIR`, else `/tmp`):
- `rescue.lock` — singleton flock file
- `rescue.pid` — daemon PID (written in `-d` mode)

## Demo: Watch RESCUE Catch a Memory Leak

Terminal 1 — start RESCUE:
```bash
./rescue
```

Terminal 2 — spawn a synthetic memory hog:
```bash
gcc -O0 -o leak_stress scripts/leak_stress.c
./leak_stress
```

RESCUE will:
1. Detect rising RAM usage
2. Predict when it will hit critical
3. Notify you about the offending process
4. Suspend it if the trend continues
5. Close it if RAM exceeds 99%

## Configuration

Edit `rescue.toml` — all thresholds, weights, and process lists are configurable:

```toml
[thresholds]
ram_warn_pct       = 90.0    # Start monitoring closely
ram_critical_pct   = 97.0    # Predictive trigger
ram_danger_pct     = 99.0    # Immediate action
prediction_horizon_s = 20    # How far ahead to predict

[weights]
ram_footprint = 0.35          # How much memory matters
user_active   = 0.25          # Foreground apps protected
priority_tier = 0.25          # Config-listed apps protected
idle_time     = 0.15          # Long-idle apps targeted first

[priority]
never_close = ["sshd", "Xorg", "rescue", "systemd"]
close_first = ["chrome", "firefox", "spotify"]
```

## Process Scoring

Each process is scored 0–100 (higher = more likely to be closed):

```
score = (w1 × ram_normalized)
      + (w2 × (1 - is_foreground))
      + (w3 × priority_tier)
      + (w4 × idle_time_normalized)
```

## Leak Detection

RESCUE maintains a rolling 60-sample history per process. When RSS shows sustained growth (>20% over 5+ samples with no plateau), it surfaces a separate "possible memory leak" notification.

## Safety

- **SIGSTOP before SIGKILL** — processes are paused, not killed, by default
- **Protected processes** — never-close tier requires user confirmation
- **Configurable** — whitelist/blacklist, thresholds, weights all in TOML
- **Zero overhead** — fixed-size pre-allocated buffers, no dynamic allocation in the hot path
- **No telemetry** — local-first, privacy by design

## Tech Stack

- **C11** — single static binary, no VM/GC/runtime
- **Linux /proc** — direct kernel interface, zero dependency
- **PSI** — modern pressure stall information
- **epoll + timerfd** — proper event loop, no busy-waiting
- **tomlc99** — vendored TOML parser for config

## Files

```
rescue/
├── src/
│   ├── main.c          Entry point + event loop
│   ├── main.h          Shared types and constants
│   ├── util.c/h        Ring buffers, event queue
│   ├── monitor.c/h     /proc resource monitoring
│   ├── predictor.c/h   Moving average + linear regression
│   ├── decision.c/h    Process scoring + action selection
│   ├── action.c/h      Notify/suspend/close execution
│   ├── config.c/h      TOML config loader
│   ├── process.c/h     Per-process /proc parsing
│   ├── log.c/h         Async append-only audit log
│   └── socket_server.c/h  UNIX socket IPC for the GUI
├── vendor/tomlc99/     Vendored TOML parser
├── tests/              Unit tests (predictor, decision, event bus, leak detect, socket fuzz)
├── scripts/            Demo scripts
├── docs/               Flowcharts and documentation
├── gui/                GTK4 GUI (Python) — dashboard, history, processes, settings
├── rescue.toml         Default configuration
└── Makefile
```

## Non-Functional Requirements

- **< 1% CPU** — the monitor must never become the resource hog it's trying to prevent
- **< 5 MB RAM** — all state in pre-allocated fixed-size buffers
- **No disk I/O on hot path** — only the append-only log writes to disk
- **No dynamic allocation in the monitoring loop** — O(1) ring buffer writes

## Academic Framing

> **"An Intelligent Predictive Memory Management System for Preventing System Hang Using Real-Time Resource Monitoring and Adaptive Application Control"**
> — RESCUE (IMPAMS): Real-time Engine for System Crash and Usage Elimination / Intelligent Predictive Memory Management System

**Suggested evaluation:**
- (a) Baseline OS memory management
- (b) Rule-based prediction + intervention
- (c) ML-based prediction

**Metrics:** prevented hangs, average responsiveness during pressure, recovery time, false-positive intervention rate.
