# Airlink OS

Airlink OS is a from-scratch x86_64 operating system: its own kernel, its own
boot code, drivers and network stack, plus a graphical desktop with a login
manager, terminal, file manager and settings. GRUB is used only as the boot
loader.

## Features

- Own kernel written in C/assembly (Multiboot2 ELF, x86_64).
- Firmware framebuffer video (UEFI GOP / VESA): works on NVIDIA, AMD and Intel
  GPUs (including RTX 40 series) because the firmware sets up the display.
- PS/2 keyboard and mouse driver with selectable keyboard layouts (English US/UK,
  German QWERTZ, French AZERTY, Spanish, Dvorak). A saved layout is used at
  sign-in and on the desktop.
- Intel HDA audio driver with volume / mute / test tone.
- Intel e1000 network driver plus an own ARP / IPv4 / TCP / ICMP / UDP / DHCP / DNS
  stack.
- In-memory ramfs (AIMG image delivered as a Multiboot2 module), plus a persistent disk filesystem.
- Graphical display manager with password login (default user `airlink`,
  password `airlink`; also `root` / `airlink`).
- macOS-style desktop session: translucent menu bar, Dock with active indicators,
  traffic-light window controls (close, minimize, zoom), centered titles.
- Desktop apps: Browser (http:// pages and local files, address bar, links with
  click or Tab+Enter, back/forward/reload, scrolling), Terminal, Files (sidebar places, new folder, new
  file, delete, text viewer), TextEdit (text editor with open/save), Calculator,
  Settings (Display, Sound, Network, Graphics, Users/password, Keyboard, About).
- Settings > Keyboard: pick a layout, or use Auto keyboard setup. Auto setup
  asks you to press 7 keys, finds your layout, selects it and saves it.
- Keyboard shortcuts: Ctrl+Alt+T/F/E/C/S/B open Terminal, Files, TextEdit,
  Calculator, Settings and Browser; Ctrl+Alt+W closes the active window; Ctrl+Alt+M
  minimizes it; Alt+F4 also closes the active window. At the sign-in screen,
  press F2 (or click the keyboard badge) to change the keyboard layout.
- Airlink Shell built-ins: ls, cd, pwd, cat, mkdir, touch, rm, cp, mv, head,
  tail, grep, wc, tree, find, stat, sleep, echo with > and >> redirection,
  plus system, network, audio and update commands.

Airlink OS is a **live** system: it runs entirely from the boot image / RAM and
needs no hard disk.

## Build

Build the from-scratch kernel ISO:

```bash
bash tools/build_iso.sh
```

The ready ISO is written to `out/airlinkos-1.2-x86_64.iso`.

Required tools: gcc, grub-mkrescue, python3.

## Install (to a USB drive)

Airlink OS ships as a bootable ISO. Use the user-friendly installer to flash it
to a USB drive:

```bash
# macOS / Unix
bash tools/install.sh

# Windows (Administrator PowerShell)
powershell -ExecutionPolicy Bypass -File tools/install.ps1
```

Or run the cross-platform Python installer directly:

```bash
python3 tools/install.py out/airlinkos-1.2-x86_64.iso
```

The installer lists detected drives, asks you to confirm the target, writes the
image with progress, and (optionally) verifies it. **All data on the chosen
drive is erased.**

Then boot the target PC from the USB drive.

## Run in QEMU (for testing)

```bash
qemu-system-x86_64 -m 512 -cdrom out/airlinkos-1.2-x86_64.iso \
  -vga std -usb -device usb-tablet -netdev user,id=n -device e1000,netdev=n \
  -audiodev pa,id=a -device intel-hda -device hda-duplex,audiodev=a
```

## Default credentials

- `airlink` / `airlink`
- `root` / `airlink`

## Updates

Inside Airlink OS, run `airlink update` in the terminal to check for updates.
Updates are published at https://github.com/airlinklabs/airlinkos/releases.

## Notes

- There is no native GPU driver; video output uses the firmware framebuffer.
- Airlink OS includes an ATA disk driver and a persistent filesystem: files you
create are saved to disk and survive reboots. It can still run as a live system
from USB / RAM.
- Network uses DHCP; if no lease appears, check the NIC (Intel e1000 supported).
- Project home: https://github.com/airlinklabs/airlinkos
## Remote shell (for testing)

Airlink OS runs a small remote shell on TCP port 2323. It executes the same
built-in shell commands as the terminal (no login, LAN only). Use it for
automated testing from the host:

    python3 tools/airlink_remote.py <vm-ip> "airlink update"
    python3 tools/airlink_remote.py <vm-ip>

## Updates

`airlink update` downloads the new kernel over HTTP and saves it to
`/boot/airlinkos.elf` on disk. The download URL is read from
`/etc/airlink/update.conf` (one HTTP URL per line), or falls back to the
built-in URL.
