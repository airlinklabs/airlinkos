#!/usr/bin/env python3
"""Airlink OS - user-friendly installer.

Flashes the Airlink OS ISO image to a USB drive so a PC can boot it.
This is a LIVE image: Airlink OS runs from RAM and needs no hard disk.

Usage:
    python3 tools/install.py [path/to/airlinkos-*.iso]

On Windows, run this script from an Administrator PowerShell/Command Prompt,
On Unix-like systems, run as root (sudo) when writing
to a real device.
"""
import argparse
import hashlib
import os
import platform
import shutil
import subprocess
import sys
import time

ISO_DEFAULT = os.path.join("out", "airlinkos-1.0-x86_64.iso")
CHUNK = 4 * 1024 * 1024  # 4 MiB


def fail(msg):
    print(f"\n[ERROR] {msg}", file=sys.stderr)
    sys.exit(1)


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def human_size(n):
    for unit in ("B", "KiB", "MiB", "GiB", "TiB"):
        if n < 1024:
            return f"{n:.1f} {unit}"
        n /= 1024
    return f"{n:.1f} PiB"


def find_iso(arg):
    if arg:
        p = arg
    else:
        # search a few likely locations
        candidates = [ISO_DEFAULT, "airlinkos-1.0-x86_64.iso",
                      os.path.join("out", "airlinkos-1.0-x86_64.iso")]
        p = None
        for c in candidates:
            if os.path.isfile(c):
                p = c
                break
        if p is None:
            # search cwd tree shallowly
            for root, _, files in os.walk("."):
                for fn in files:
                    if fn.endswith(".iso") and "airlink" in fn.lower():
                        p = os.path.join(root, fn)
                        break
                if p:
                    break
    if not p or not os.path.isfile(p):
        fail(f"ISO image not found. Build it first with tools/build_iso.sh, "
             f"or pass the path: python3 {sys.argv[0]} /path/to/airlinkos.iso")
    return os.path.abspath(p)


def run(cmd, capture=True):
    try:
        r = subprocess.run(cmd, capture_output=capture, text=True, check=False)
        return r
    except FileNotFoundError:
        return None


def list_devices_linux():
    # returns list of dicts: name, path, size, model, removable
    devs = []
    r = run(["lsblk", "-d", "-b", "-o", "NAME,SIZE,MODEL,TYPE,TRAN,RM", "-n", "-r"])
    if r is None or r.returncode != 0:
        return None
    for line in r.stdout.splitlines():
        parts = line.split()
        if len(parts) < 4:
            continue
        name = parts[0]
        size = int(parts[1]) if parts[1].isdigit() else 0
        # model may contain spaces; TRAN/RM are last two
        # format: NAME SIZE MODEL... TYPE TRAN RM  (MODEL variable)
        # We'll parse from the end: last=RM, prev=TRAN, prev=TYPE
        rm = parts[-1]
        tran = parts[-2]
        typ = parts[-3]
        model = " ".join(parts[2:-3]) if len(parts) > 5 else ""
        if typ != "disk":
            continue
        # skip the disk holding the root filesystem
        rootdisk = root_disk_linux()
        if rootdisk and name == rootdisk:
            continue
        devs.append({
            "name": name,
            "path": f"/dev/{name}",
            "size": size,
            "model": model or "(unknown)",
            "transport": tran,
            "removable": (rm == "1") or (tran == "usb"),
        })
    return devs


def root_disk_linux():
    r = run(["findmnt", "-n", "-o", "SOURCE", "/"])
    if r is None or r.returncode != 0:
        return None
    src = r.stdout.strip()
    # /dev/sda2 -> sda
    import re
    m = re.match(r"/dev/([a-z]+)", src)
    return m.group(1) if m else None


def list_devices_windows():
    # Use PowerShell to enumerate disks
    ps = ("Get-Disk | Select-Object Number,FriendlyName,Size,BusType,IsBoot,IsSystem | "
          "ConvertTo-Json -Compress")
    r = run(["powershell.exe", "-NoProfile", "-Command", ps])
    if r is None or r.returncode != 0:
        return None
    import json
    try:
        data = json.loads(r.stdout)
    except Exception:
        return None
    if isinstance(data, dict):
        data = [data]
    devs = []
    for d in data:
        if d.get("IsBoot") or d.get("IsSystem"):
            continue
        devs.append({
            "name": f"Disk {d.get('Number')}",
            "path": f"\\\\.\\PhysicalDrive{d.get('Number')}",
            "size": int(d.get("Size", 0)),
            "model": d.get("FriendlyName", "(unknown)"),
            "transport": d.get("BusType", ""),
            "removable": str(d.get("BusType", "")).lower() == "usb",
            "number": d.get("Number"),
        })
    return devs


def list_devices():
    system = platform.system()
    if system == "Linux":
        return list_devices_linux(), "linux"
    if system == "Windows":
        return list_devices_windows(), "windows"
    if system == "Darwin":
        # macOS: use diskutil
        r = run(["diskutil", "list", "-plist", "external"])
        # fall back to simple list
        r2 = run(["diskutil", "list"])
        return None, "macos"
    return None, system


def print_devices(devs):
    print("\nAvailable target drives:")
    print(f"  {'#':>3}  {'Device':<24} {'Size':>10}  {'Transport':<10} {'Model'}")
    for i, d in enumerate(devs, 1):
        mark = " (removable)" if d.get("removable") else ""
        print(f"  {i:>3}  {d['path'] if 'path' in d else d['name']:<24} "
              f"{human_size(d['size']):>10}  {d.get('transport',''):<10} {d['model']}{mark}")


def confirm_device(dev, iso_path):
    print("\n*** WARNING ***")
    print(f"You are about to ERASE ALL DATA on: {dev.get('path', dev['name'])}")
    print(f"  Model : {dev['model']}")
    print(f"  Size  : {human_size(dev['size'])}")
    print(f"ISO     : {iso_path}")
    print("This cannot be undone. Make absolutely sure this is the right drive.")
    ans = input("Type the device path to confirm (or 'no' to cancel): ").strip()
    if ans != dev.get("path", dev["name"]):
        fail("Confirmation did not match. Aborted; nothing was written.")
    ans2 = input("Type YES in capitals to proceed: ").strip()
    if ans2 != "YES":
        fail("Aborted by user. Nothing was written.")


def write_linux(dev_path, iso_path):
    # use dd with progress
    size = os.path.getsize(iso_path)
    print(f"\nWriting {human_size(size)} to {dev_path} ...")
    # prefer dd with status=progress
    cmd = ["dd", f"if={iso_path}", f"of={dev_path}", "bs=4M", "conv=fsync", "status=progress"]
    r = subprocess.run(cmd)
    if r.returncode != 0:
        fail("dd failed. Are you running as root (sudo)?")
    # sync
    subprocess.run(["sync"])
    print("Write complete.")


def write_windows(dev, iso_path):
    # Try WSL dd first
    wsl = shutil.which("wsl")
    if wsl:
        # map windows path to wsl path
        r = subprocess.run(["wsl", "wslpath", "-u", os.path.abspath(iso_path)],
                           capture_output=True, text=True)
        iso_wsl = r.stdout.strip() if r.returncode == 0 else None
        if iso_wsl:
            dev_linux = f"/dev/sd{chr(ord('a') + dev['number'])}" if False else None
            # WSL disk access: /dev/sdX may not map; use \\.\PhysicalDrive via dd for windows? 
            # Simpler: instruct user.
            pass
    # Fallback: raw Python write to \\.\PhysicalDriveN (requires admin)
    path = dev["path"]
    print(f"\nWriting to {path} (raw device). This requires Administrator rights.")
    size = os.path.getsize(iso_path)
    print(f"Size: {human_size(size)}")
    try:
        dst = open(path, "wb", buffering=0)
    except PermissionError:
        fail("Permission denied. Re-run this script as Administrator "
             "(right-click -> Run as administrator).")
    src = open(iso_path, "rb")
    written = 0
    t0 = time.time()
    last = t0
    while True:
        chunk = src.read(CHUNK)
        if not chunk:
            break
        dst.write(chunk)
        written += len(chunk)
        now = time.time()
        if now - last >= 0.5 or written == size:
            speed = written / (now - t0 + 1e-9) / (1024 * 1024)
            pct = written * 100 / size if size else 0
            sys.stdout.write(f"\r  {pct:5.1f}%  {human_size(written)} / {human_size(size)}  "
                             f"{speed:6.1f} MiB/s")
            sys.stdout.flush()
            last = now
    src.close()
    dst.flush()
    os.fsync(dst.fileno()) if hasattr(os, "fsync") else None
    dst.close()
    print("\nWrite complete.")


def write_macos(dev_path, iso_path):
    # convert? Just dd to rdisk for speed
    rdisk = dev_path.replace("/dev/disk", "/dev/rdisk")
    print(f"\nWriting to {rdisk} ...")
    cmd = ["dd", f"if={iso_path}", f"of={rdisk}", "bs=4m", "conv=sync"]
    r = subprocess.run(cmd)
    if r.returncode != 0:
        fail("dd failed. Did you run with sudo?")
    subprocess.run(["sync"])
    print("Write complete.")


def main():
    ap = argparse.ArgumentParser(description="Airlink OS USB installer")
    ap.add_argument("iso", nargs="?", help="path to the Airlink OS ISO image")
    ap.add_argument("--verify", action="store_true", help="verify by re-reading after write")
    args = ap.parse_args()

    iso_path = find_iso(args.iso)
    print("=" * 60)
    print("  Airlink OS - USB installer")
    print("=" * 60)
    print(f"ISO image : {iso_path}")
    iso_size = os.path.getsize(iso_path)
    print(f"ISO size  : {human_size(iso_size)}")
    print("Computing SHA-256 (this may take a moment)...")
    iso_sha = sha256_file(iso_path)
    print(f"SHA-256   : {iso_sha}")

    devs, kind = list_devices()
    if not devs:
        print("\nCould not enumerate disks automatically.")
        if kind == "macos":
            print("On macOS, run: diskutil list   then re-run with the device path.")
        dev_path = input("Enter the target device path manually (e.g. /dev/sdb or \\\\.\\PhysicalDrive1): ").strip()
        if not dev_path:
            fail("No device given.")
        devs = [{"name": dev_path, "path": dev_path, "size": 0, "model": "(manual)", "transport": "", "removable": True}]
    print_devices(devs)

    # prefer removable
    removable_idx = [i for i, d in enumerate(devs) if d.get("removable")]
    if removable_idx:
        default = removable_idx[0] + 1
        choice = input(f"\nSelect target drive number [{default}]: ").strip()
        if not choice:
            choice = str(default)
    else:
        print("\n[WARN] No removable (USB) drive detected. Selecting a fixed disk will ERASE it.")
        choice = input("Select target drive number: ").strip()
    if not choice.isdigit() or not (1 <= int(choice) <= len(devs)):
        fail("Invalid selection.")
    dev = devs[int(choice) - 1]

    confirm_device(dev, iso_path)

    system = platform.system()
    if system == "Linux":
        write_linux(dev["path"], iso_path)
    elif system == "Windows":
        write_windows(dev, iso_path)
    elif system == "Darwin":
        write_macos(dev["path"], iso_path)
    else:
        fail(f"Unsupported OS: {system}")

    if args.verify:
        print("\nVerifying (re-reading device)...")
        # read back iso_size bytes and hash
        path = dev["path"] if system != "Windows" else dev["path"]
        try:
            h = hashlib.sha256()
            read = 0
            with open(path, "rb") as f:
                while read < iso_size:
                    chunk = f.read(min(CHUNK, iso_size - read))
                    if not chunk:
                        break
                    h.update(chunk)
                    read += len(chunk)
            if read < iso_size:
                print("[WARN] Could not read back the full image; verification incomplete.")
            elif h.hexdigest() == iso_sha:
                print("Verification OK: device contents match the ISO.")
            else:
                print("[WARN] Verification mismatch. The write may be incomplete or the device reports a different size.")
        except Exception as e:
            print(f"[WARN] Could not verify: {e}")

    print("\nDone. Remove the USB drive and boot the target PC from it.")
    print("Airlink OS is a LIVE system: it runs entirely from the USB/RAM and needs no hard disk.")
    print("Default login: user 'airlink', password 'airlink' (also 'root' / 'airlink').")


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("\nAborted.")
        sys.exit(130)
    except Exception as e:
        fail(str(e))
