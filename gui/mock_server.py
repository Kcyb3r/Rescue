#!/usr/bin/env python3
"""
Mock RESCUE daemon for GUI development and testing.
Simulates a RAM spike scenario over the Unix socket.
"""
import socket
import json
import time
import os
import sys
import random
import threading
import signal


SOCKET_PATH = "/tmp/rescue.sock"


def generate_state(ram_base, t):
    ram = min(100, ram_base + t * 0.8 + random.uniform(-1, 1))
    swap = max(0, min(100, 5 + t * 0.3))
    cpu = max(5, min(100, 30 + t * 2 + random.uniform(-5, 5)))

    if ram > 97:
        risk = "critical"
        eta = max(0, int((100 - ram) / 2))
    elif ram > 90:
        risk = "watching"
        eta = int((97 - ram) / 1.5)
    else:
        risk = "low"
        eta = None

    processes = [
        {"pid": 1000, "name": "chrome", "ram_mb": int(ram * 50), "priority": "close_first", "idle_seconds": 340, "score": 82},
        {"pid": 2000, "name": "code", "ram_mb": int(ram * 30), "priority": "middle", "idle_seconds": 0, "score": 17},
        {"pid": 3000, "name": "firefox", "ram_mb": int(ram * 25), "priority": "close_first", "idle_seconds": 120, "score": 65},
        {"pid": 4000, "name": "spotify", "ram_mb": int(ram * 10), "priority": "close_first", "idle_seconds": 600, "score": 90},
        {"pid": 500, "name": "sshd", "ram_mb": 12, "priority": "never_close", "idle_seconds": 0, "score": 0},
    ]

    return {
        "type": "state",
        "ram_pct": round(ram, 1),
        "swap_pct": round(swap, 1),
        "cpu_pct": round(cpu, 1),
        "risk": risk,
        "eta_seconds": eta,
        "processes": processes,
    }


def generate_event(t, ram):
    if ram > 95 and random.random() < 0.3:
        return {
            "type": "event",
            "ts": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
            "action": random.choice(["suspend", "close"]),
            "pid": random.choice([1000, 3000, 4000]),
            "name": random.choice(["chrome", "firefox", "spotify"]),
            "reason": f"RAM predicted to reach 99% in 20s; process selected as lowest-priority inactive",
        }
    if ram > 92 and random.random() < 0.15:
        return {
            "type": "event",
            "ts": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
            "action": "leak_detected",
            "pid": 2000,
            "name": "code",
            "reason": "RSS grew 25% over 5 consecutive samples with no plateau",
        }
    return None


def handle_client(conn, addr):
    print(f"[mock] Client connected")
    try:
        for t in range(300):
            ram = 60 + t * 0.13
            state = generate_state(60, t)
            conn.sendall((json.dumps(state) + "\n").encode())

            event = generate_event(t, ram)
            if event:
                conn.sendall((json.dumps(event) + "\n").encode())

            try:
                data = conn.recv(4096)
                if data:
                    for line in data.decode().strip().split("\n"):
                        if line.strip():
                            cmd = json.loads(line)
                            print(f"[mock] Command: {cmd}")
            except socket.timeout:
                pass

            time.sleep(2)
    except (BrokenPipeError, ConnectionResetError, OSError):
        pass
    finally:
        conn.close()
        print(f"[mock] Client disconnected")


def main():
    if os.path.exists(SOCKET_PATH):
        os.unlink(SOCKET_PATH)

    server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    server.bind(SOCKET_PATH)
    server.listen(1)
    server.settimeout(1.0)
    os.chmod(SOCKET_PATH, 0o666)

    print(f"[mock] Listening on {SOCKET_PATH}")
    print(f"[mock] Run 'gui/run.py' in another terminal to test the GUI")
    print(f"[mock] Press Ctrl+C to stop")

    def handle_signal(sig, frame):
        print("\n[mock] Shutting down")
        server.close()
        if os.path.exists(SOCKET_PATH):
            os.unlink(SOCKET_PATH)
        sys.exit(0)

    signal.signal(signal.SIGINT, handle_signal)
    signal.signal(signal.SIGTERM, handle_signal)

    while True:
        try:
            conn, addr = server.accept()
            t = threading.Thread(target=handle_client, args=(conn, addr), daemon=True)
            t.start()
        except socket.timeout:
            continue
        except OSError:
            break


if __name__ == '__main__':
    main()
