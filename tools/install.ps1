# Airlink OS - user-friendly USB installer (Windows wrapper).
# Run from an Administrator PowerShell.
$ErrorActionPreference = "Stop"
Set-Location (Join-Path $PSScriptRoot "..")
if (-not (Get-Command python -ErrorAction SilentlyContinue)) {
    Write-Host "Python 3 is required. Install it from https://www.python.org/downloads/" -ForegroundColor Red
    exit 1
}
python tools/install.py @args
