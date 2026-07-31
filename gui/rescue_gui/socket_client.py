import socket
import json
import threading
import os
import time
from gi.repository import GObject, GLib


SOCKET_PATH = "/tmp/rescue.sock"
INITIAL_RECONNECT_DELAY_S = 2
MAX_RECONNECT_DELAY_S = 16


class SocketClient(GObject.Object):
    __gsignals__ = {
        'connected':    (GObject.SignalFlags.RUN_FIRST, None, ()),
        'disconnected': (GObject.SignalFlags.RUN_FIRST, None, ()),
        'state-update': (GObject.SignalFlags.RUN_FIRST, None, (object,)),
        'event-received': (GObject.SignalFlags.RUN_FIRST, None, (object,)),
    }

    def __init__(self, state):
        super().__init__()
        self._state = state
        self._sock = None
        self._running = False
        self._thread = None
        self._lock = threading.Lock()
        self._registered = False
        self._reconnect_delay = INITIAL_RECONNECT_DELAY_S

    def start(self):
        self._running = True
        self._thread = threading.Thread(target=self._loop, daemon=True)
        self._thread.start()

    def stop(self):
        self._running = False
        with self._lock:
            if self._sock:
                try:
                    self._sock.close()
                except Exception:
                    pass
                self._sock = None

    def reconnect(self):
        self._reconnect_delay = INITIAL_RECONNECT_DELAY_S
        with self._lock:
            if self._sock:
                try:
                    self._sock.close()
                except Exception:
                    pass
                self._sock = None

    def send_command(self, cmd_dict):
        data = json.dumps(cmd_dict) + "\n"
        with self._lock:
            if self._sock:
                try:
                    self._sock.sendall(data.encode('utf-8'))
                    return True
                except (BrokenPipeError, OSError):
                    self._sock = None
        return False

    def _send_register(self):
        if self._registered:
            return
        self.send_command({
            'type': 'command',
            'action': 'register',
            'pid': os.getpid()
        })
        self._registered = True

    def _loop(self):
        while self._running:
            if not self._connect():
                self._emit_disconnected()
                time.sleep(self._reconnect_delay)
                self._reconnect_delay = min(self._reconnect_delay * 2,
                                            MAX_RECONNECT_DELAY_S)
                continue
            self._reconnect_delay = INITIAL_RECONNECT_DELAY_S
            self._send_register()
            self._emit_connected()
            self._read_loop()

    def _connect(self):
        try:
            sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            sock.settimeout(5.0)
            sock.connect(SOCKET_PATH)
            sock.settimeout(None)
            with self._lock:
                self._sock = sock
            return True
        except (ConnectionRefusedError, FileNotFoundError, OSError):
            return False

    def _read_loop(self):
        buf = b""
        while self._running:
            with self._lock:
                sock = self._sock
            if not sock:
                break
            try:
                data = sock.recv(4096)
                if not data:
                    break
                buf += data
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    line = line.strip()
                    if not line:
                        continue
                    try:
                        msg = json.loads(line.decode('utf-8'))
                        self._dispatch(msg)
                    except json.JSONDecodeError:
                        pass
            except (ConnectionResetError, BrokenPipeError, OSError):
                break

        with self._lock:
            self._sock = None
        self._registered = False
        self._emit_disconnected()

    def _dispatch(self, msg):
        msg_type = msg.get('type', '')
        if msg_type == 'state':
            self.emit('state-update', msg)
        elif msg_type == 'event':
            self.emit('event-received', msg)

    def _emit_connected(self):
        GLib.idle_add(self.emit, 'connected')

    def _emit_disconnected(self):
        GLib.idle_add(self.emit, 'disconnected')
