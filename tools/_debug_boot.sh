#!/bin/bash
# quick verbose boot test with direct kernel boot
R=/mnt/c/Users/Noah/Documents/Airlinkos
rm -f /tmp/dbg.log /tmp/dbg-qmp.sock
qemu-system-x86_64 -m 3072 -smp 2 -machine q35 -vga std \
  -kernel "$R/build/vmlinuz" -initrd "$R/build/initrd.img" \
  -append "console=ttyS0 loglevel=7 vt.global_cursor_default=0" \
  -serial file:/tmp/dbg.log -display none -no-reboot \
  -qmp unix:/tmp/dbg-qmp.sock,server,nowait \
  -device qemu-xhci,id=xhci -device usb-tablet,bus=xhci.0 \
  -device intel-hda -device hda-duplex \
  -netdev user,id=n0 -device e1000e,netdev=n0 &
QPID=$!
sleep 22
python3 - <<'EOF'
import socket, json, time
from PIL import Image
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
for _ in range(40):
    try:
        s.connect("/tmp/dbg-qmp.sock"); break
    except Exception: time.sleep(0.25)
f = s.makefile("rwb")
f.readline()
def cmd(e, a=None):
    m = {"execute": e}
    if a: m["arguments"] = a
    f.write((json.dumps(m) + "\n").encode()); f.flush()
    while True:
        l = f.readline()
        if not l: return None
        r = json.loads(l)
        if "return" in r or "error" in r: return r
cmd("qmp_capabilities")
cmd("human-monitor-command", {"command-line": "screendump /tmp/dbg.ppm"})
time.sleep(1)
try:
    im = Image.open("/tmp/dbg.ppm"); im.save("/mnt/c/Users/Noah/Documents/Airlinkos/build/shots/debug.png")
    ex = im.convert("RGB").getextrema(); print("screenshot extrema:", ex)
except Exception as e: print("screendump failed", e)
EOF
kill $QPID 2>/dev/null
sleep 1
echo "=== fb / drm / init lines ==="
grep -i -E "fb0|drm|simpledrm|bochs|Console|fbcon|init:|airlink|panic|error|failed" /tmp/dbg.log | head -40
echo "=== tail ==="
tail -12 /tmp/dbg.log
