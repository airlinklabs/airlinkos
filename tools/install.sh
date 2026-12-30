#!/bin/bash
# Airlink OS - user-friendly USB installer (wrapper).
# Flashes out/airlinkos-1.0-x86_64.iso to a USB drive.
set -e
cd "$(dirname "$0")/.."
if ! command -v python3 >/dev/null 2>&1; then
    echo "python3 is required." >&2
    exit 1
fi
exec python3 tools/install.py "$@"
