#!/usr/bin/env python3
"""Airlink OS - automated QEMU test: boots the ISO, logs in, opens apps, takes screenshots.
Run inside WSL:  python3 tools/qmp_test.py <iso> <outdir> [bios|uefi]"""
import json, os, socket, subprocess, sys, time
from PIL import Image

ISO = sys.argv[1]
OUT = sys.argv[2]
MODE = sys.argv[3] if len(sys.argv) > 3 else "bios"
os.makedirs(OUT, exist_ok=True)
SOCK = "/tmp/airlink-qmp.sock"
SERIAL = "/tmp/airlink-serial.log"
for p in (SOCK, SERIAL):
    if os.path.exists(p): os.unlink(p)

qemu = ["qemu-system-x86_64", "-m", "3072", "-smp", "2", "-machine", "q35",
        "-cdrom", ISO, "-boot", "d", "-vga", "std", "-device", "qemu-xhci,id=xhci", "-device", "usb-tablet,bus=xhci.0",
        "-device", "intel-hda", "-device", "hda-duplex",
        "-netdev", "user,id=n0", "-device", "e1000e,netdev=n0",
        "-qmp", f"unix:{SOCK},server,nowait", "-serial", f"file:{SERIAL}",
        "-display", "none", "-no-reboot"]
if MODE == "uefi":
    qemu += ["-drive", "if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd",
             "-drive", "if=pflash,format=raw,file=/tmp/airlink-ovmf-vars.fd"]
    subprocess.run(["cp", "/usr/share/OVMF/OVMF_VARS_4M.fd", "/tmp/airlink-ovmf-vars.fd"], check=True)
    qemu = [a for a in qemu]

proc = subprocess.Popen(qemu, stdout=open("/tmp/airlink-qemu.out", "w"), stderr=subprocess.STDOUT)
time.sleep(1.5)

class QMP:
    def __init__(self, path):
        last = None
        for _ in range(80):
            try:
                self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                self.s.connect(path)
                break
            except Exception as e:
                last = e
                time.sleep(0.25)
        else:
            raise last
        self.f = self.s.makefile("rwb")
        self.f.readline()  # greeting
        self.cmd("qmp_capabilities")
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

def hmp(cmd):
    return q.cmd("human-monitor-command", {"command-line": cmd})

def shot(name):
    path = f"/tmp/airlink-shot.ppm"
    if os.path.exists(path): os.unlink(path)
    hmp(f"screendump {path}")
    for _ in range(30):
        if os.path.exists(path) and os.path.getsize(path) > 1000: break
        time.sleep(0.1)
    try:
        Image.open(path).save(os.path.join(OUT, name))
        print("shot:", name, flush=True)
    except Exception as e:
        print("shot failed:", name, e, flush=True)

def key(k, wait=0.12):
    hmp(f"sendkey {k}")
    time.sleep(wait)

def typ(text, wait=0.10):
    names = {" ": "spc", "-": "minus", "/": "slash", ".": "dot", "_": "shift-minus", "$": "shift-4", "|": "shift-backslash"}
    for ch in text:
        if ch in names: k = names[ch]
        elif ch.isupper(): k = "shift-" + ch.lower()
        else: k = ch
        key(k, wait)

def mouse_abs(x, y, click=True):
    # usb-tablet absolute range 0..32767 across the guest screen
    sw, sh = 1024, 768
    ax, ay = int(x * 32767 / sw), int(y * 32767 / sh)
    ev = [{"type": "abs", "data": {"axis": "x", "value": ax}},
          {"type": "abs", "data": {"axis": "y", "value": ay}}]
    q.cmd("input-send-event", {"events": ev})
    time.sleep(0.15)
    if click:
        for down in (True, False):
            q.cmd("input-send-event", {"events": [{"type": "btn", "data": {"down": down, "button": "left"}}]})
            time.sleep(0.12)
    time.sleep(0.3)

def wait_until(t): time.sleep(t)

try:
    print("booting...", flush=True)
    wait_until(24)
    shot("01-login.png")
    typ("airlink", 0.11)
    key("ret", 0.2)
    wait_until(4)
    shot("02-desktop.png")

    # desktop icon: Terminal (first icon, x=26..102, y=58..154)
    mouse_abs(64, 100)
    wait_until(1.2)
    typ("help", 0.08); key("ret"); wait_until(0.4)
    typ("ip", 0.08); key("ret"); wait_until(0.4)
    typ("audio", 0.08); key("ret"); wait_until(0.4)
    typ("gpu", 0.08); key("ret"); wait_until(0.4)
    typ("neofetch", 0.08); key("ret"); wait_until(0.8)
    shot("03-terminal.png")

    # desktop icon: Settings (third icon, y = 58+220 .. 154+220)
    mouse_abs(64, 326)
    wait_until(1.2)
    shot("04-settings-display.png")

    # Settings window geometry (second window): x=76, y=118, w=820, h=520, title 42
    wx, wy = 76, 118
    # Sound tab (i=1)
    mouse_abs(wx + 1 + 10 + 70, wy + 42 + 14 + 46 + 19)
    wait_until(1.0)
    shot("05-sound.png")
    # Play test sound button: content origin cx=273, cy=180 -> button at (389..521, 366..402)
    mouse_abs(455, 384)
    wait_until(1.5)
    # Network tab (i=2)
    mouse_abs(wx + 1 + 10 + 70, wy + 42 + 14 + 2 * 46 + 19)
    wait_until(1.0)
    shot("06-network.png")
    # Graphics tab (i=3)
    mouse_abs(wx + 1 + 10 + 70, wy + 42 + 14 + 3 * 46 + 19)
    wait_until(1.0)
    shot("07-graphics.png")
    # About tab (i=4)
    mouse_abs(wx + 1 + 10 + 70, wy + 42 + 14 + 4 * 46 + 19)
    wait_until(1.0)
    shot("08-about.png")
    # Close settings (X button: wx+w-26, wy+21)
    mouse_abs(wx + 820 - 26, wy + 21)
    wait_until(0.8)

    # back in terminal: ping gateway + files
    typ("ping 10.0.2.2", 0.06); key("ret"); wait_until(3.5)
    typ("ls /home/airlink", 0.05); key("ret"); wait_until(0.5)
    shot("09-terminal-ping.png")

    # power menu in panel (top-right power button at SW-8-15 = 1001, y=20)
    mouse_abs(1001, 20)
    wait_until(0.8)
    shot("10-powermenu.png")
    # click "Power off" (menu: mx = 1024-196-10 = 818, my = 46; item 2 at y = 46+6+80 .. +38)
    mouse_abs(900, 46 + 6 + 2 * 40 + 19)
    wait_until(3)
    rc = proc.poll()
    print("qemu exited after power off:", rc, flush=True)
    if rc is None:
        shot("11-after-poweroff.png")
finally:
    if proc.poll() is None:
        proc.terminate()
        try: proc.wait(5)
        except Exception: proc.kill()
print("serial tail:")
try:
    data = open(SERIAL, "r", errors="replace").read()
    print(data[-1500:])
except Exception as e:
    print("no serial log", e)
