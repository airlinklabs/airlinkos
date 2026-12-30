#!/usr/bin/env python3
"""Remote shell client for Airlink OS (TCP port 2323).

Usage:
  python3 tools/airlink_remote.py <vm-ip>                 # interactive
  python3 tools/airlink_remote.py <vm-ip> "airlink update" # one command
"""
import socket, sys, time

def connect(ip, port=2323, tries=5):
    for i in range(tries):
        try:
            return socket.create_connection((ip, port), 4)
        except OSError:
            time.sleep(1)
    raise SystemExit(f"cannot connect to {ip}:{port}")

def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    ip = sys.argv[1]
    s = connect(ip)
    s.settimeout(2)
    buf = b""
    while b"airlink> " not in buf:
        d = s.recv(4096)
        if not d: break
        buf += d
    if len(sys.argv) >= 3:
        s.sendall((sys.argv[2] + "\r\n").encode())
        buf = b""
        t0 = time.time()
        while b"airlink> " not in buf and time.time() - t0 < 120:
            try:
                d = s.recv(4096)
                if not d: break
                buf += d
            except socket.timeout:
                pass
        sys.stdout.write(buf.decode(errors="replace"))
        s.close()
        return
    print("Connected. Type commands, Ctrl+C to quit.")
    try:
        while True:
            line = input("airlink> ")
            s.sendall((line + "\r\n").encode())
            buf = b""
            while b"airlink> " not in buf:
                d = s.recv(4096)
                if not d: return
                buf += d
            out = buf.decode(errors="replace")
            sys.stdout.write(out.replace("airlink> ", "") + "airlink> ")
            sys.stdout.flush()
    except (KeyboardInterrupt, EOFError):
        pass
    finally:
        s.close()

if __name__ == "__main__":
    main()
