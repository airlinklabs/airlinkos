#!/usr/bin/env python3
"""Airlink OS - create /etc/airlink/users with salted SHA-256 password hashes."""
import hashlib, os, secrets, sys

ROOT = os.environ.get("AIRLINK_ROOT", os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
out = os.path.join(ROOT, "rootfs", "etc", "airlink", "users")
os.makedirs(os.path.dirname(out), exist_ok=True)

users = [
    # name, uid, gid, home, shell, password
    ("airlink", 1000, 1000, "/home/airlink", "/bin/sh", "airlink"),
    ("root", 0, 0, "/root", "/bin/sh", "airlink"),
]

lines = ["# Airlink OS user database", "# name:uid:gid:home:shell:salt:sha256(salt + \":\" + password)"]
for name, uid, gid, home, shell, pw in users:
    salt = secrets.token_hex(8)
    h = hashlib.sha256((salt + ":" + pw).encode()).hexdigest()
    lines.append(f"{name}:{uid}:{gid}:{home}:{shell}:{salt}:{h}")
with open(out, "w", newline="\n") as f:
    f.write("\n".join(lines) + "\n")
print("users written to", out)
