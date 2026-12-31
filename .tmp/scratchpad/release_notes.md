Airlink OS 1.2 "Nova" live ISO for x86_64.

## Highlights
- Selectable keyboard layouts: English (US), English (UK), German (QWERTZ), French (AZERTY), Spanish and Dvorak. The choice is saved to /etc/airlink/keyboard.conf and restored at boot.
- Settings > Keyboard tab: shows the current layout, lets you pick a layout from a list (click or Up/Down keys), and includes Auto keyboard setup. Auto setup asks you to press 7 keys, finds the best layout, selects it and saves it.
- Sign-in screen shows a keyboard badge. Press F2 or click the badge to change layout before sign-in.
- Latin-1 characters such as ü, ö, ä, ß and ñ work through UTF-8 input.
- Browser: clickable blue underlined links, relative URL resolution, Tab / Shift+Tab link focus, Enter to open a focused link, Esc to clear focus, and a richer start page with local file links.
- Terminal: Tab completion fix (no more `%.*s` format bug) and updated ISO path.
- Version updated to 1.2 across kernel, desktop, boot menu and ISO filename.

## Install
Flash airlinkos-1.2-x86_64.iso to a USB drive with tools/install.sh or tools/install.ps1. All data on the target drive is erased.

## Default credentials
- airlink / airlink
- root / airlink

SHA-256 of ISO: 34367f736306cf057f9d1e00c80f386ebc0db772d3c69786818e768330632783
