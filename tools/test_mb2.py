#!/usr/bin/env python3
"""Airlink OS (from-scratch kernel) QEMU test: BIOS pc machine, PS/2 mouse/keyboard, VGA std, HDA, e1000."""
import json, os, socket, subprocess, sys, time
from PIL import Image

BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ISO = sys.argv[1] if len(sys.argv) > 1 else os.path.join(BASE, "out", "airlinkos-1.1-x86_64.iso")
OUT = sys.argv[2] if len(sys.argv) > 2 else os.path.join(BASE, "build", "shots2")
MODE = sys.argv[3] if len(sys.argv) > 3 else "boot"
os.makedirs(OUT, exist_ok=True)
SOCK = "/tmp/airlink-qmp.sock"
SERIAL = "/tmp/airlink-serial.log"
for p in (SOCK, SERIAL):
    if os.path.exists(p): os.unlink(p)

qemu = ["qemu-system-x86_64", "-m", "2048", "-machine", "pc", "-cdrom", ISO, "-boot", "d",
        "-vga", "std", "-device", "intel-hda", "-device", "hda-duplex",
        "-netdev", "user,id=n0", "-device", "e1000,netdev=n0",
        "-qmp", f"unix:{SOCK},server,nowait", "-serial", f"file:{SERIAL}",
        "-display", "none", "-no-reboot", "-d", "int", "-D", "/tmp/qint.log"]
proc = subprocess.Popen(qemu, stdout=open("/tmp/airlink-qemu.out", "w"), stderr=subprocess.STDOUT)
time.sleep(1.5)

class QMP:
    def __init__(self, path):
        last = None
        for _ in range(120):
            try:
                self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM); self.s.connect(path); break
            except Exception as e:
                last = e; time.sleep(0.25)
        else: raise last
        self.f = self.s.makefile("rwb"); self.f.readline(); self.cmd("qmp_capabilities")
    def cmd(self, execute, args=None):
        msg = {"execute": execute}
        if args is not None: msg["arguments"] = args
        self.f.write((json.dumps(msg) + "\n").encode()); self.f.flush()
        while True:
            line = self.f.readline()
            if not line: return None
            try: r = json.loads(line)
            except Exception: continue
            if "return" in r or "error" in r: return r

q = QMP(SOCK)
def hmp(cmd): return q.cmd("human-monitor-command", {"command-line": cmd})
def shot(name):
    path = "/tmp/airlink-shot.ppm"
    if os.path.exists(path): os.unlink(path)
    hmp(f"screendump {path}")
    for _ in range(40):
        if os.path.exists(path) and os.path.getsize(path) > 1000: break
        time.sleep(0.1)
    try:
        Image.open(path).save(os.path.join(OUT, name)); print("shot:", name, flush=True)
    except Exception as e: print("shot failed:", name, e, flush=True)
def key(k, wait=0.12):
    hmp(f"sendkey {k}"); time.sleep(wait)
def typ(text, wait=0.09):
    names = {" ": "spc", "-": "minus", "/": "slash", ".": "dot", "_": "shift-minus"}
    for ch in text:
        if ch in names: k = names[ch]
        elif ch.isupper(): k = "shift-" + ch.lower()
        else: k = ch
        key(k, wait)
def rel(dx, dy):
    ev = []
    if dx: ev.append({"type": "rel", "data": {"axis": "x", "value": dx}})
    if dy: ev.append({"type": "rel", "data": {"axis": "y", "value": dy}})
    if ev: q.cmd("input-send-event", {"events": ev})
def btn(down):
    q.cmd("input-send-event", {"events": [{"type": "btn", "data": {"down": down, "button": "left"}}]})
cur = [400, 300]
def move_to(x, y, step=4):
    while cur[0] != x or cur[1] != y:
        dx, dy = x - cur[0], y - cur[1]
        sx = max(-step, min(step, dx)); sy = max(-step, min(step, dy))
        rel(sx, sy); time.sleep(0.012)
        cur[0] += sx; cur[1] += sy
    time.sleep(0.12)
def click(x, y, double=False):
    move_to(x, y); btn(True); time.sleep(0.08); btn(False); time.sleep(0.15)
    if double:
        btn(True); time.sleep(0.08); btn(False); time.sleep(0.4)

def show_serial(tail=2500):
    try:
        data = open(SERIAL, "r", errors="replace").read()
        print("---- serial tail ----"); print(data[-tail:])
    except Exception as e: print("no serial", e)

try:
    print("booting...", flush=True)
    if MODE == "boot":
        for i in range(8):
            time.sleep(3)
            shot(f"boot-{i*3+3:02d}s.png")
        show_serial(4000)
    elif MODE == "net":
        time.sleep(13)
        typ("airlink", 0.13); key("ret", 0.3)
        time.sleep(10)
        show_serial(6000)
    elif MODE == "probe":
        time.sleep(13)
        typ("airlink", 0.13); key("ret", 0.3)
        time.sleep(5)
        shot("p1-desktop.png")
        rel(-4, -4); time.sleep(0.6); shot("p2-moved4.png")
        rel(-100, 0); time.sleep(0.6); shot("p3-moved100.png")
        rel(-232, -196); time.sleep(0.6); shot("p4-moved-icon.png")
        btn(True); time.sleep(0.25); shot("p5-down.png"); btn(False); time.sleep(0.6); shot("p6-up.png")
        btn(True); time.sleep(0.12); btn(False); time.sleep(1.5); shot("p7-opened.png")
        show_serial(2500)
    elif MODE == "full":
        time.sleep(13)
        shot("01-login.png")
        typ("airlink", 0.13); key("ret", 0.3)
        time.sleep(5)
        shot("02-desktop.png")
        # Terminal icon (first on the desktop, around x=64, y=100)
        click(64, 100)
        time.sleep(2.0)
        shot("03-terminal.png")
        for cmd in ["help", "uname -a", "ls /home/airlink", "cat /etc/os-release", "ip"]:
            typ(cmd, 0.04); key("ret", 0.25); time.sleep(0.35)
        shot("04-terminal-cmds.png")
        typ("ping 10.0.2.2", 0.04); key("ret", 0.2); time.sleep(3.5)
        typ("gpu", 0.04); key("ret", 0.2); time.sleep(0.4)
        typ("neofetch", 0.04); key("ret", 0.2); time.sleep(0.6)
        shot("05-terminal-ping.png")
        typ("audio", 0.04); key("ret", 0.2); time.sleep(0.4)
        typ("audio test", 0.04); key("ret", 0.2); time.sleep(1.6)
        shot("06-terminal-audio.png")
        # Settings icon (third icon, x=64, y=320)
        click(64, 320)
        time.sleep(1.5)
        shot("07-settings-display.png")
        show_serial(4000)
finally:
    if proc.poll() is None:
        proc.terminate()
        try: proc.wait(5)
        except Exception: proc.kill()
