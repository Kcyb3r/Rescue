#!/bin/bash
# Socket fuzz test: send garbage, partial sends, reconnect storms
set -e

cleanup() {
    kill $DAEMON_PID 2>/dev/null || true
    wait $DAEMON_PID 2>/dev/null || true
    rm -f /tmp/rescue.sock /tmp/rescue.log
}

echo "=== test_socket_fuzz ==="
FAILED=0

if ./rescue --status 2>/dev/null | grep -q "RESCUE: running"; then
    echo "  SKIP: a RESCUE daemon is already running (singleton lock held)"
    echo "=== Socket fuzz test skipped ==="
    exit 0
fi

./rescue -l /tmp/rescue.log 2>/dev/null &
DAEMON_PID=$!
sleep 1
if ! kill -0 $DAEMON_PID 2>/dev/null; then
    echo "  FAIL: daemon failed to start (singleton lock conflict?)"
    exit 1
fi

# Test 1: garbage data
echo "--- Test: garbage data ---"
python3 -c "
import socket, time
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.connect('/tmp/rescue.sock')
s.send(b'<script>alert(1)</script>\n')
s.send(b'{\"type\":\"command\",\"action\":\"unknown\"}\n')
s.send(b'{\"type\":\"command\",\"action\":\"register\",\"pid\":-1}\n')
s.send(b'{\"type\":\"command\",\"action\":\"register\",\"pid\":999999999}\n')
s.send(b'\x00\x01\x02\xff\n')
s.send(b'{\"type\":\"command\",\"action\":\"register\",\"pid\":123}\n')
time.sleep(1)
s.close()
" 2>/dev/null
# Check daemon still alive
kill -0 $DAEMON_PID 2>/dev/null && echo "  PASS: daemon survived garbage data" || { echo "  FAIL: daemon crashed"; FAILED=1; }

# Test 2: partial sends (message split across multiple writes)
echo "--- Test: partial sends ---"
python3 -c "
import socket, time
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.connect('/tmp/rescue.sock')
s.send(b'{\"type\":\"comman')
time.sleep(0.1)
s.send(b'd\",\"action\":\"register\",\"pid\":456}\n')
time.sleep(0.5)
# Verify we can still receive state
data = s.recv(4096)
s.close()
" 2>/dev/null
kill -0 $DAEMON_PID 2>/dev/null && echo "  PASS: daemon survived partial sends" || { echo "  FAIL: daemon crashed"; FAILED=1; }

# Test 3: reconnect storm
echo "--- Test: reconnect storm ---"
for i in $(seq 1 20); do
    python3 -c "
import socket
try:
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(2)
    s.connect('/tmp/rescue.sock')
    s.close()
except: pass
" 2>/dev/null
done
kill -0 $DAEMON_PID 2>/dev/null && echo "  PASS: daemon survived reconnects" || { echo "  FAIL: daemon crashed"; FAILED=1; }

# Test 4: oversize payload
echo "--- Test: oversize payload ---"
python3 -c "
import socket
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.connect('/tmp/rescue.sock')
s.send(b'x' * 100000 + b'\n')
import time
time.sleep(1)
s.close()
" 2>/dev/null
kill -0 $DAEMON_PID 2>/dev/null && echo "  PASS: daemon survived oversize payload" || { echo "  FAIL: daemon crashed"; FAILED=1; }

cleanup

if [ $FAILED -eq 0 ]; then
    echo "=== All socket fuzz tests passed ==="
else
    echo "=== Some socket fuzz tests FAILED ==="
    exit 1
fi
